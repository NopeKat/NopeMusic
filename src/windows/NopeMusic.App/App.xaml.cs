using System;
using System.Diagnostics;
using System.IO;
using System.IO.Pipes;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using NopeMusic.App.Services;

namespace NopeMusic.App;

public partial class App : Application
{
    private const string ActivationPipe = "NopeMusic.Activate";
    private static readonly DateTime ProcessStart = ReadProcessStart();

    private Mutex? _mutex;
    private DispatcherQueue? _dispatcher;
    private CancellationTokenSource? _pipeCancellation;

    public App()
    {
        InitializeComponent();
        UnhandledException += (_, args) =>
            Log?.Error("unhandled: " + args.Exception);
        AppDomain.CurrentDomain.UnhandledException += (_, args) =>
            Log?.Error("domain unhandled: " + args.ExceptionObject);
    }

    public LogService? Log { get; private set; }

    public SettingsService Settings { get; private set; } = null!;

    public LibraryService? Library { get; private set; }

    public PlayerService? Player { get; private set; }

    public SmtcService? Smtc { get; private set; }

    public TrayIconService? Tray { get; private set; }

    public MainWindow? Main { get; private set; }

    public MiniPlayerWindow? Mini { get; private set; }

    public bool Exiting { get; private set; }

    public string? StartupError { get; private set; }

    // Milliseconds since the process was created. Logged around the startup
    // phases so the performance baseline has an in-process number instead of
    // only what UI Automation can observe from the outside.
    public static long StartupElapsedMs =>
        (long)(DateTime.Now - ProcessStart).TotalMilliseconds;

    private static DateTime ReadProcessStart()
    {
        try
        {
            return Process.GetCurrentProcess().StartTime;
        }
        catch
        {
            return DateTime.Now;
        }
    }

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        var dispatcher = DispatcherQueue.GetForCurrentThread();
        _dispatcher = dispatcher;
        var startupFile = FindStartupFile();

        _mutex = new Mutex(true, @"Local\NopeMusic.SingleInstance", out var created);
        if (!created)
        {
            SignalExistingInstance(startupFile);
            Exit();
            return;
        }
        StartActivationServer();

        Log = new LogService();
        Log.Info("app started");
        Settings = SettingsService.Load();
        LocalizationService.Instance.SetLanguage(Settings.Current.Language, notify: false);
        try
        {
            Library = new LibraryService();
            Player = new PlayerService(dispatcher);
            Player.SetVolume(Settings.Current.Volume);
            Player.SetMuted(Settings.Current.Muted);
            Player.SetRepeatMode(Settings.Current.RepeatMode);
        }
        catch (Exception exception)
        {
            StartupError = exception.Message;
            Log.Error("startup failed: " + exception);
        }

        Main = new MainWindow(this);
        ApplyWindowIcon(Main.AppWindow);
        Main.Activate();
        if (Player is not null)
        {
            try
            {
                Smtc = new SmtcService(
                    WinRT.Interop.WindowNative.GetWindowHandle(Main), Player,
                    dispatcher);
                Smtc.SetState(0);
            }
            catch
            {
                Smtc = null;
            }
        }

        try
        {
            Tray = new TrayIconService(
                WinRT.Interop.WindowNative.GetWindowHandle(Main), this);
            Tray.Install();
        }
        catch
        {
            Tray = null;
        }

        _ = Main.StartupAsync();
        if (!string.IsNullOrEmpty(startupFile))
        {
            Main.PlayExternalFile(startupFile);
        }
    }

    public void SaveSessionState() => Main?.SaveRuntimeState();

    private static string? FindStartupFile()
    {
        var arguments = Environment.GetCommandLineArgs();
        for (var index = 1; index < arguments.Length; ++index)
        {
            if (!string.IsNullOrWhiteSpace(arguments[index]) &&
                File.Exists(arguments[index]))
            {
                return Path.GetFullPath(arguments[index]);
            }
        }
        return null;
    }

    private static void SignalExistingInstance(string? path)
    {
        var payload = string.IsNullOrEmpty(path)
            ? Array.Empty<byte>()
            : Encoding.UTF8.GetBytes(path);
        for (var attempt = 0; attempt < 10; ++attempt)
        {
            try
            {
                using var client = new NamedPipeClientStream(
                    ".", ActivationPipe, PipeDirection.Out);
                client.Connect(300);
                client.WriteByte(1);
                client.Write(BitConverter.GetBytes(payload.Length));
                if (payload.Length > 0)
                {
                    client.Write(payload);
                }
                return;
            }
            catch
            {
                Thread.Sleep(150);
            }
        }
    }

    private void StartActivationServer()
    {
        _pipeCancellation = new CancellationTokenSource();
        var token = _pipeCancellation.Token;

        _ = Task.Run(async () =>
        {
            while (!token.IsCancellationRequested)
            {
                try
                {
                    using var server = new NamedPipeServerStream(
                        ActivationPipe, PipeDirection.In, 1,
                        PipeTransmissionMode.Byte, PipeOptions.Asynchronous);
                    await server.WaitForConnectionAsync(token);
                    var header = new byte[5];
                    await server.ReadExactlyAsync(header, token);
                    var length = BitConverter.ToInt32(header, 1);
                    string? path = null;
                    if (length > 0 && length <= 32768)
                    {
                        var payload = new byte[length];
                        await server.ReadExactlyAsync(payload, token);
                        path = Encoding.UTF8.GetString(payload);
                    }
                    _dispatcher?.TryEnqueue(() =>
                    {
                        ShowMainWindow();
                        if (!string.IsNullOrEmpty(path))
                        {
                            Main?.PlayExternalFile(path);
                        }
                    });
                }
                catch (OperationCanceledException)
                {
                    break;
                }
                catch
                {
                    try
                    {
                        await Task.Delay(200, token);
                    }
                    catch (OperationCanceledException)
                    {
                        break;
                    }
                }
            }
        }, token);
    }

    // An unpackaged WinUI window starts with the generic executable icon. The
    // shipped .ico carries 14/16/20/24/32/48/64/128/256 entries so the caption,
    // the taskbar and the tray each pick their native size instead of scaling.
    private void ApplyWindowIcon(Microsoft.UI.Windowing.AppWindow window)
    {
        try
        {
            var path = Path.Combine(AppContext.BaseDirectory, "Assets",
                                    "NopeMusic.ico");
            if (File.Exists(path))
            {
                window.SetIcon(path);
            }
        }
        catch (Exception exception)
        {
            Log?.Error("window icon failed: " + exception.Message);
        }
    }

    public void ShowMainWindow()
    {
        if (Main is null)
        {
            return;
        }
        Main.AppWindow.Show();
        Main.Activate();
    }

    public void TogglePlayPause()
    {
        if (Player is null)
        {
            return;
        }
        if (Player.State == 1)
        {
            Player.Pause();
        }
        else
        {
            Player.Play();
        }
    }

    public void NextTrack() => Player?.Next();

    public void ToggleMiniPlayer()
    {
        if (Player is null)
        {
            return;
        }
        if (Mini is null)
        {
            Mini = new MiniPlayerWindow(this);
            ApplyWindowIcon(Mini.AppWindow);
        }
        Mini.Activate();
    }

    internal void NotifyMiniClosed(MiniPlayerWindow window)
    {
        if (ReferenceEquals(Mini, window))
        {
            Mini = null;
        }
    }

    public void ExitApplication()
    {
        if (Exiting)
        {
            return;
        }
        Exiting = true;
        Log?.Info("app exiting");
        _pipeCancellation?.Cancel();
        _pipeCancellation = null;

        Mini?.Close();
        Mini = null;
        Main?.PrepareForExit();
        Main?.SaveRuntimeState();

        Tray?.Dispose();
        Tray = null;
        Smtc?.Dispose();
        Smtc = null;
        Player?.Dispose();
        Player = null;
        Library?.Dispose();
        Library = null;

        Main?.Close();
        Main = null;

        Log?.Dispose();
        Log = null;
        Exit();
    }
}
