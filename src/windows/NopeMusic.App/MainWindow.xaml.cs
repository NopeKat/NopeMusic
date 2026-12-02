using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using Microsoft.UI;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Windowing;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media;
using Microsoft.UI.Xaml.Media.Imaging;
using NopeMusic.App.Models;
using NopeMusic.App.Native;
using NopeMusic.App.Services;
using Windows.ApplicationModel.DataTransfer;
using Windows.Graphics;
using Windows.Storage;
using Windows.Storage.Pickers;

namespace NopeMusic.App;

public sealed partial class MainWindow : Window
{
    private const int PlayingState = 1;
    private const string ExpectedAbi = "0.0.0.0";

    private readonly App _app;
    private readonly SettingsService _settings;
    private readonly LibraryService? _library;
    private readonly PlayerService? _player;
    private readonly FolderMonitorService _monitor;
    private readonly LocalizationService _localization = LocalizationService.Instance;

    private IReadOnlyList<TrackItem> _visibleTracks = Array.Empty<TrackItem>();
    private readonly ObservableCollection<AlbumItem> _albums = new();
    private readonly ObservableCollection<ArtistItem> _artists = new();

    private readonly List<AudioOutputDevice> _outputDevices = new();
    private List<TrackItem> _allTracks = new();
    private List<AlbumItem> _allAlbums = new();
    private List<ArtistItem> _allArtists = new();

    private readonly DispatcherQueueTimer _timer;
    private readonly DispatcherQueueTimer _searchTimer;
    private readonly DispatcherQueueTimer _saveTimer;
    private readonly DispatcherQueueTimer _refreshTimer;
    private int _lastUiState = -1;

    private IReadOnlyList<TrackItem> _albumDetailTracks = Array.Empty<TrackItem>();
    private IReadOnlyList<TrackItem> _artistDetailTracks = Array.Empty<TrackItem>();
    private string _searchText = string.Empty;
    private int _smartMode;
    private TrackItem? _currentTrack;
    private LyricsDocument _lyrics = LyricsDocument.Empty;
    private int _lyricIndex = -1;
    private readonly QueueState _queue = new();
    private int _sortMode;
    // XAML loads Slider values before the constructor body runs, so the first
    // scope is opened at the top of the constructor.
    private readonly UiSuppressor _uiSuppress = new();
    private bool _scanning;
    private bool _scanVisible;
    private bool _pendingRescan;
    private TrackItem? _playingTrack;
    private long _scanTotal;
    private bool _ready;
    private bool _prepared;
    private bool _geometryApplied;
    // Guards overlapping reloads: only the newest one may apply its results.
    private int _loadGeneration;

    public MainWindow(App app)
    {
        var initialScope = _uiSuppress.Begin();
        InitializeComponent();
        _app = app;
        _settings = app.Settings;
        _library = app.Library;
        _player = app.Player;
        Title = "NopeMusic";
        // The TitleBar control draws the caption, but the window itself still
        // has to give up its own title bar; without this the control is pushed
        // below a second, system-drawn caption.
        ExtendsContentIntoTitleBar = true;
        // Registering the control as the title bar is what tells the window
        // which parts drag and which parts stay clickable; the settings button
        // lives in its right header and needs the passthrough region.
        SetTitleBar(TitleBar);
        // Move before the window is shown so a geometry saved on another
        // display never flashes on the primary first.
        ApplySavedGeometry();
        RootGrid.SizeChanged += (_, args) =>
            ApplyWidthTier(args.NewSize.Width);

        TrackList.ItemsSource = _visibleTracks;
        AlbumGrid.ItemsSource = _albums;
        ArtistList.ItemsSource = _artists;

        _monitor = new FolderMonitorService(DispatcherQueue);
        _monitor.Changed += OnFolderChanged;
        if (_library is not null)
        {
            _library.ScanProgress += OnScanProgress;
        }

        _timer = DispatcherQueue.CreateTimer();
        _timer.Interval = TimeSpan.FromMilliseconds(250);
        _timer.Tick += OnTimerTick;
        _timer.Start();

        _searchTimer = DispatcherQueue.CreateTimer();
        _searchTimer.Interval = TimeSpan.FromMilliseconds(120);
        _searchTimer.IsRepeating = false;
        _searchTimer.Tick += (_, _) =>
        {
            _searchTimer.Stop();
            RefreshVisibleTracks();
        };

        _saveTimer = DispatcherQueue.CreateTimer();
        _saveTimer.Interval = TimeSpan.FromMilliseconds(800);
        _saveTimer.IsRepeating = false;
        _saveTimer.Tick += (_, _) =>
        {
            _saveTimer.Stop();
            _settings.Save(_settings.Current);
        };

        _refreshTimer = DispatcherQueue.CreateTimer();
        _refreshTimer.Interval = TimeSpan.FromMinutes(5);
        _refreshTimer.IsRepeating = true;
        _refreshTimer.Tick += OnRefreshTick;
        _refreshTimer.Start();

        if (_player is not null)
        {
            _player.TrackChanged += OnTrackChanged;
            _player.QueueFinished += OnQueueFinished;
            _player.DeviceLost += OnDeviceLost;
            _player.DeviceReopened += OnDeviceReopened;
            _player.Failed += OnPlayerFailed;
        }

        ApplyLanguage();
        ApplyTheme();
        ApplyPlayerSettings();

        // The strip below the toolbar only exists when there is something in
        // it; watching the text keeps the many existing assignments in sync.
        StatusText.RegisterPropertyChangedCallback(
            TextBlock.TextProperty, (_, _) => UpdateInfoBar());
        UpdateInfoBar();

        if (NativeMethods.AbiVersionString() != ExpectedAbi)
        {
            StatusText.Text = _localization.T(
                "status_abi_mismatch", NativeMethods.AbiVersionString(),
                ExpectedAbi);
            ScanButton.IsEnabled = false;
        }
        else if (_app.StartupError is not null)
        {
            StatusText.Text = _localization.T("status_init_failed", _app.StartupError);
            _app.Log?.Error("shell: " + _app.StartupError);
            ScanButton.IsEnabled = false;
        }
        else
        {
            _ready = true;
        }

        initialScope.Dispose();
        Activated += OnFirstActivated;
        AppWindow.Closing += OnAppWindowClosing;
        Closed += OnClosed;
    }

    public TrackItem? CurrentTrack => _currentTrack;

    /// <summary>Runs a batch of control writes with the change handlers
    /// suppressed; the scope is released even when the batch throws.</summary>
    private void RunSuppressed(Action action)
    {
        using (_uiSuppress.Begin())
        {
            action();
        }
    }

    public TrackItem? FindTrack(string path) =>
        _allTracks.FirstOrDefault(track =>
            string.Equals(track.Path, path, StringComparison.OrdinalIgnoreCase));

    public async Task StartupAsync()
    {
        if (!_ready)
        {
            return;
        }
        try
        {
            await LoadViewsAsync();
            ApplyScanExcludes();
            var roots = ExistingScanRoots();
            if (roots.Count > 0)
            {
                _monitor.SetRoots(roots);
                foreach (var root in roots)
                {
                    await ScanRootAsync(root, silent: true);
                }
            }
            else
            {
                // Nothing to report once the library is up: an idle window
                // collapses the strip instead of sitting on a "Ready" line.
                StatusText.Text = _allTracks.Count == 0
                    ? _localization.T("status_empty")
                    : string.Empty;
            }
            RestoreQueue();
        }
        catch (Exception exception)
        {
            StatusText.Text = _localization.T("status_init_failed", exception.Message);
        }
    }

    private void ApplySavedGeometry(bool force = false)
    {
        var saved = _settings.Current.Window;
        if (!saved.Valid)
        {
            return;
        }
        if (_geometryApplied && !force)
        {
            return;
        }
        _geometryApplied = true;

        // The saved rectangle is in physical pixels and so is this window handle;
        // only the display lookup below is in DIPs, so values are converted there
        // and back, never handed over half converted.
        var hwnd = Microsoft.UI.Win32Interop.GetWindowFromWindowId(AppWindow.Id);
        var scale = WindowInterop.GetDpiForWindow(hwnd) / 96.0;

        // The saved point picks the display. Asking for the window's current
        // display instead would clamp a position saved on another monitor back
        // onto whichever display the window happened to be created on. A fresh
        // DIP point is handed over so the lookup is not skewed by the scaling.
        // Nearest happily returns a display that is no longer attached, so a
        // rectangle saved on a disconnected monitor lands where the user cannot
        // see it. Ask without a fallback: a hit means the point still belongs
        // to an active display, a null answer means fall back to the primary.
        var anchor = new PointInt32((int)(saved.X / scale),
                                    (int)(saved.Y / scale));
        var display = DisplayArea.GetFromPoint(anchor, DisplayAreaFallback.None)
                      ?? DisplayArea.Primary;

        var work = display.WorkArea;
        var left = (int)Math.Round(work.X * scale);
        var top = (int)Math.Round(work.Y * scale);
        var workWidth = (int)Math.Round(work.Width * scale);
        var workHeight = (int)Math.Round(work.Height * scale);
        var width = Math.Clamp(saved.Width, 600, workWidth);
        var height = Math.Clamp(saved.Height, 400, workHeight);
        var x = Math.Clamp(saved.X, left, left + workWidth - width);
        var y = Math.Clamp(saved.Y, top, top + workHeight - height);
        WindowInterop.SetWindowPos(
            hwnd, IntPtr.Zero, x, y, width, height,
            WindowInterop.NoZOrder | WindowInterop.NoActivate);
    }

    private void OnFirstActivated(object sender, WindowActivatedEventArgs args)
    {
        Activated -= OnFirstActivated;
        // Normally already applied before the window is shown; the shell settles
        // its own geometry right around activation, so re-apply once the
        // activation pass is done. Same display either way, no visible move.
        DispatcherQueue.TryEnqueue(
            DispatcherQueuePriority.Low, () => ApplySavedGeometry(force: true));
    }

    private void OnAppWindowClosing(AppWindow sender, AppWindowClosingEventArgs args)
    {
        SaveRuntimeState();
        if (!_app.Exiting)
        {
            args.Cancel = true;
            sender.Hide();
        }
    }

    private void OnClosed(object sender, WindowEventArgs args) => PrepareForExit();

    public void SaveRuntimeState()
    {
        _settings.Current.Volume = (int)VolumeSlider.Value;
        _settings.Current.RepeatMode = Math.Clamp(ModeCombo.SelectedIndex, 0, 3);
        ScheduleQueueSave();

        if (AppWindow.Presenter is OverlappedPresenter presenter &&
            presenter.State != OverlappedPresenterState.Maximized)
        {
            var position = AppWindow.Position;
            var size = AppWindow.Size;
            if (size.Width >= 600 && size.Height >= 400)
            {
                _settings.Current.Window = new WindowGeometry
                {
                    X = position.X,
                    Y = position.Y,
                    Width = size.Width,
                    Height = size.Height,
                    Valid = true
                };
            }
        }
        _settings.Save(_settings.Current);
    }

    public void PrepareForExit()
    {
        if (_prepared)
        {
            return;
        }
        _prepared = true;
        _timer.Stop();
        _searchTimer.Stop();
        _saveTimer.Stop();
        _refreshTimer.Stop();
        _monitor.Dispose();

        if (_player is not null)
        {
            _player.TrackChanged -= OnTrackChanged;
            _player.QueueFinished -= OnQueueFinished;
            _player.DeviceLost -= OnDeviceLost;
            _player.DeviceReopened -= OnDeviceReopened;
            _player.Failed -= OnPlayerFailed;
        }
        if (_library is not null)
        {
            _library.ScanProgress -= OnScanProgress;
        }
    }

}