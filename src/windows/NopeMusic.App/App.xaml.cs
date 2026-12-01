using System;
using System.Diagnostics;
using System.IO.Pipes;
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

        _mutex = new Mutex(true, @"Local\NopeMusic.SingleInstance", out var created);
        if (!created)
        {
            SignalExistingInstance();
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
    }

    public void SaveSessionState() => Main?.SaveRuntimeState();

    private static void SignalExistingInstance()
    {
        for (var attempt = 0; attempt < 10; ++attempt)
        {
            try
            {
                using var client = new NamedPipeClientStream(
                    ".", ActivationPipe, PipeDirection.Out);
                client.Connect(300);
                client.WriteByte(1);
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
                    var buffer = new byte[1];
                    await server.ReadExactlyAsync(buffer, token);
                    _dispatcher?.TryEnqueue(ShowMainWindow);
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
