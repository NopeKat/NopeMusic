using System;
using System.Threading;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using NopeMusic.App.Services;

namespace NopeMusic.App;

public partial class App : Application
{
    private Mutex? _mutex;

    public App()
    {
        InitializeComponent();
    }

    public SettingsService Settings { get; private set; } = null!;

    public LibraryService? Library { get; private set; }

    public PlayerService? Player { get; private set; }

    public SmtcService? Smtc { get; private set; }

    public TrayIconService? Tray { get; private set; }

    public MainWindow? Main { get; private set; }

    public MiniPlayerWindow? Mini { get; private set; }

    public bool Exiting { get; private set; }

    public string? StartupError { get; private set; }

    protected override void OnLaunched(LaunchActivatedEventArgs args)
    {
        _mutex = new Mutex(true, @"Local\NopeMusic.SingleInstance", out var created);
        if (!created)
        {
            Exit();
            return;
        }

        Settings = SettingsService.Load();
        LocalizationService.Instance.SetLanguage(Settings.Current.Language, notify: false);

        var dispatcher = DispatcherQueue.GetForCurrentThread();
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
        Exit();
    }
}
