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
    private readonly List<string> _queuePaths = new();
    private int _queueIndex = -1;
    private int _sortMode;
    // Stays true until the constructor has finished wiring fields; XAML loads
    // Slider values before the constructor body runs.
    private bool _suppressUi = true;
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

        _suppressUi = false;
        Activated += OnFirstActivated;
        AppWindow.Closing += OnAppWindowClosing;
        Closed += OnClosed;
    }

    public TrackItem? CurrentTrack => _currentTrack;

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

    private void ApplyPlayerSettings()
    {
        _suppressUi = true;
        VolumeSlider.Value = _settings.Current.Volume;
        var gains = _settings.Current.Equalizer;
        Eq60Slider.Value = gains.ElementAtOrDefault(0);
        Eq250Slider.Value = gains.ElementAtOrDefault(1);
        Eq1kSlider.Value = gains.ElementAtOrDefault(2);
        Eq4kSlider.Value = gains.ElementAtOrDefault(3);
        Eq12kSlider.Value = gains.ElementAtOrDefault(4);
        _suppressUi = false;

        _player?.SetVolume(_settings.Current.Volume);
        _player?.SetMuted(_settings.Current.Muted);
        _player?.SetRepeatMode(_settings.Current.RepeatMode);
        _player?.SetOutputDevice(_settings.Current.OutputDevice);
        _player?.SetEqualizer(EqualizerGains());
        UpdateMuteButton();
    }

    // The first row always means "follow the system default"; the rest mirror
    // the active render endpoints in the order the core returns them.
    private void RebuildOutputDevices()
    {
        var previousSuppress = _suppressUi;
        _suppressUi = true;
        _outputDevices.Clear();
        OutputDeviceCombo.Items.Clear();
        OutputDeviceCombo.Items.Add(new ComboBoxItem
        {
            Content = _localization.T("output_device_default")
        });
        foreach (var device in PlayerService.EnumerateOutputDevices())
        {
            _outputDevices.Add(device);
            OutputDeviceCombo.Items.Add(new ComboBoxItem
            {
                Content = device.IsDefault
                    ? _localization.T("output_device_flag", device.Name)
                    : device.Name
            });
        }

        var selected = 0;
        var saved = _settings.Current.OutputDevice;
        if (!string.IsNullOrEmpty(saved))
        {
            var index = _outputDevices.FindIndex(device =>
                string.Equals(device.Id, saved, StringComparison.Ordinal));
            if (index >= 0)
            {
                selected = index + 1;
            }
        }
        OutputDeviceCombo.SelectedIndex = selected;
        _suppressUi = previousSuppress;
    }

    private void OnOutputDeviceChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressUi)
        {
            return;
        }
        var index = OutputDeviceCombo.SelectedIndex;
        var id = index >= 1 && index - 1 < _outputDevices.Count
            ? _outputDevices[index - 1].Id
            : string.Empty;
        _settings.Current.OutputDevice = id;
        _player?.SetOutputDevice(id);
        QueueSave();
    }

    private float[] EqualizerGains() => new[]
    {
        (float)Eq60Slider.Value,
        (float)Eq250Slider.Value,
        (float)Eq1kSlider.Value,
        (float)Eq4kSlider.Value,
        (float)Eq12kSlider.Value
    };

    private void OnEqualizerChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_suppressUi || _player is null)
        {
            return;
        }
        var gains = EqualizerGains();
        _settings.Current.Equalizer = gains.ToList();
        _player.SetEqualizer(gains);
        _saveTimer.Stop();
        _saveTimer.Start();
    }

    private void OnEqualizerResetClicked(object sender, RoutedEventArgs e)
    {
        _suppressUi = true;
        Eq60Slider.Value = 0;
        Eq250Slider.Value = 0;
        Eq1kSlider.Value = 0;
        Eq4kSlider.Value = 0;
        Eq12kSlider.Value = 0;
        _suppressUi = false;
        OnEqualizerChanged(sender, null!);
    }

    private void ApplyTheme()
    {
        RootGrid.RequestedTheme = _settings.Current.Theme switch
        {
            "light" => ElementTheme.Light,
            "dark" => ElementTheme.Dark,
            _ => ElementTheme.Default
        };
    }

    private static TextBlock TabHeader(string text) => new()
    {
        Text = text,
        Style = (Style)Application.Current.Resources["BodyStrongTextBlockStyle"]
    };

    private void SetName(DependencyObject element, string key) =>
        AutomationProperties.SetName(element, _localization.T(key));

    // Three width tiers instead of visual states: the shell root is a Grid, not
    // a Control, and AdaptiveTrigger did not fire on it, so the layout responds
    // to the measured width directly. Both thresholds are in effective pixels.
    private const double WideWidth = 1000;
    private const double MediumWidth = 720;

    private void ApplyWidthTier(double width)
    {
        if (width <= 0)
        {
            return;
        }
        var wide = width >= WideWidth;
        var narrow = width < MediumWidth;

        ModeCombo.Visibility = wide ? Visibility.Visible : Visibility.Collapsed;
        VolumeSlider.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
        ScanButtonText.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
        CountText.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
        SortCombo.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
        PlayerCover.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
    }

    private void UpdateMuteButton()
    {
        var muted = _settings.Current.Muted;
        MuteIcon.Glyph = muted ? "\uE74F" : "\uE767";
        var name = _localization.T(muted ? "unmute" : "mute");
        ToolTipService.SetToolTip(MuteButton, name);
        AutomationProperties.SetName(MuteButton, name);
    }

    private void OnMuteClicked(object sender, RoutedEventArgs e)
    {
        _settings.Current.Muted = !_settings.Current.Muted;
        _player?.SetMuted(_settings.Current.Muted);
        UpdateMuteButton();
        QueueSave();
    }

    // Status and scan state share one strip; it collapses so an idle window
    // keeps no empty band under the toolbar.
    private void UpdateInfoBar()
    {
        var busy = _scanVisible || !string.IsNullOrEmpty(StatusText.Text);
        InfoBar.Visibility = busy
            ? Visibility.Visible
            : Visibility.Collapsed;
    }

    private void ApplyLanguage()
    {
        var previousSuppress = _suppressUi;
        _suppressUi = true;

        // The caption is drawn by the strip over the TitleBar control, and it
        // never changes, so nothing to re-apply here.
        ScanButtonText.Text = _localization.T("scan");
        SearchBox.PlaceholderText = _localization.T("search_placeholder");
        // Pivot renders a bare string with its own oversized header style; a
        // TextBlock keeps the tabs at body size instead of page title size.
        TracksPage.Header = TabHeader(_localization.T("tracks"));
        AlbumsPage.Header = TabHeader(_localization.T("albums"));
        ArtistsPage.Header = TabHeader(_localization.T("artists"));
        LyricsPage.Header = TabHeader(_localization.T("lyrics"));
        CancelScanText.Text = _localization.T("cancel_scan");
        PlaySelectedMenuItem.Text = _localization.T("play_selected");
        PlayNextMenuItem.Text = _localization.T("play_next");
        AddToQueueMenuItem.Text = _localization.T("add_to_queue");
        LookupMetadataMenuItem.Text = _localization.T("lookup_metadata");
        RevealMenuItem.Text = _localization.T("reveal_in_explorer");
        CopyPathMenuItem.Text = _localization.T("copy_path");
        PropertiesMenuItem.Text = _localization.T("properties");
        RemoveMenuItem.Text = _localization.T("remove_from_library");
        ThemeLabel.Text = _localization.T("theme");
        LanguageLabel.Text = _localization.T("language");
        OutputDeviceLabel.Text = _localization.T("output_device");
        EqualizerLabel.Text = _localization.T("equalizer");
        EqualizerResetButton.Content = _localization.T("equalizer_reset");
        AppInfo.Text =
            $"{NativeMethods.VersionString()} · ABI {NativeMethods.AbiVersionString()}";

        ToolTipService.SetToolTip(SettingsButton, _localization.T("settings"));
        ToolTipService.SetToolTip(MiniButton, _localization.T("mini_player"));
        ToolTipService.SetToolTip(PlayPauseButton, _localization.T("play_pause"));
        ToolTipService.SetToolTip(PreviousButton, _localization.T("previous_track"));
        ToolTipService.SetToolTip(NextButton, _localization.T("next_track"));
        ToolTipService.SetToolTip(VolumeSlider, _localization.T("volume"));
        ToolTipService.SetToolTip(ModeCombo, _localization.T("play_mode"));
        UpdateMuteButton();
        UpdateNextTrack();

        // Icon buttons carry no text of their own, so the accessible name has
        // to be set explicitly or a screen reader only says "button".
        SetName(ScanButton, "scan");
        SetName(SearchBox, "search");
        SetName(SettingsButton, "settings");
        SetName(MiniButton, "mini_player");
        SetName(PlayPauseButton, "play_pause");
        SetName(PreviousButton, "previous_track");
        SetName(NextButton, "next_track");
        SetName(VolumeSlider, "volume");
        SetName(ModeCombo, "play_mode");
        SetName(OutputDeviceCombo, "output_device");
        SetName(PositionSlider, "seek");
        SetName(CancelScanButton, "cancel_scan");
        SetName(TrackList, "tracks");
        SetName(AlbumGrid, "albums");
        SetName(ArtistList, "artists");

        AlbumBackButton.Content = _localization.T("back");
        AlbumPlayAllButton.Content = _localization.T("play_all");
        AlbumEnqueueButton.Content = _localization.T("add_all_to_queue");
        ArtistBackButton.Content = _localization.T("back");
        ArtistPlayAllButton.Content = _localization.T("play_all");
        ArtistEnqueueButton.Content = _localization.T("add_all_to_queue");

        RebuildCombo(ThemeCombo, new[]
        {
            _localization.T("theme_system"),
            _localization.T("theme_light"),
            _localization.T("theme_dark")
        }, ThemeIndex(_settings.Current.Theme));

        RebuildCombo(LanguageCombo, new[]
        {
            _localization.T("lang_zh"),
            _localization.T("lang_en")
        }, _settings.Current.Language == "en" ? 1 : 0);

        RebuildCombo(ModeCombo, new[]
        {
            _localization.T("mode_sequential"),
            _localization.T("mode_one"),
            _localization.T("mode_all"),
            _localization.T("mode_shuffle")
        }, _settings.Current.RepeatMode);

        RebuildCombo(SmartCombo, new[]
        {
            _localization.T("smart_all"),
            _localization.T("smart_recent"),
            _localization.T("smart_never"),
            _localization.T("smart_highres"),
            _localization.T("smart_lossless")
        }, _smartMode);
        SetName(SmartCombo, "smart_list");

        RebuildCombo(SortCombo, new[]
        {
            _localization.T("sort_title"),
            _localization.T("sort_artist"),
            _localization.T("sort_album"),
            _localization.T("sort_duration")
        }, _sortMode);
        SetName(SortCombo, "sort");

        RebuildOutputDevices();

        ScanRootsLabel.Text = _localization.T("scan_roots");
        AddScanRootButton.Content = _localization.T("scan_add_root");
        ScanExcludesLabel.Text = _localization.T("scan_excludes");
        ScanExcludesBox.PlaceholderText = _localization.T("scan_excludes_hint");
        ScanExcludesBox.Text = string.Join(Environment.NewLine,
                                           _settings.Current.ScanExcludes);
        RebuildScanRootsPanel();

        _suppressUi = previousSuppress;

        if (_currentTrack is null)
        {
            CurrentTitle.Text = _localization.T("not_playing");
        }
        RebuildCollectionViews();
        _app.Mini?.ApplyLanguage();
    }

    private static int ThemeIndex(string theme) => theme switch
    {
        "light" => 1,
        "dark" => 2,
        _ => 0
    };

    private void RebuildCombo(ComboBox combo, string[] items, int selected)
    {
        combo.Items.Clear();
        foreach (var item in items)
        {
            combo.Items.Add(new ComboBoxItem { Content = item });
        }
        combo.SelectedIndex = Math.Clamp(selected, 0, items.Length - 1);
    }

    private async Task LoadViewsAsync()
    {
        if (_library is null)
        {
            return;
        }

        var generation = ++_loadGeneration;
        StatusText.Text = _localization.T("status_loading");
        var library = _library;

        // Tracks first: the list is what makes the shell usable, so filling it
        // must not wait for the album and artist aggregates.
        var tracksPhase = Stopwatch.StartNew();
        var tracks = await Task.Run(library.LoadAll);
        if (generation != _loadGeneration)
        {
            return;
        }

        _allTracks = tracks;
        if (_currentTrack is not null)
        {
            _currentTrack = FindTrack(_currentTrack.Path);
        }
        RefreshVisibleTracks();
        CountText.Text = _localization.T("track_count", _allTracks.Count);
        tracksPhase.Stop();
        _app.Log?.Info(
            $"shell: startup tracks ready tracks={_allTracks.Count} " +
            $"ms={App.StartupElapsedMs} phase_ms={tracksPhase.ElapsedMilliseconds}");

        // Albums and artists only feed their own views. Loading them after the
        // list is on screen keeps a large library off the first usable frame.
        var viewsPhase = Stopwatch.StartNew();
        var aggregates = await Task.Run(() => (
            Albums: library.LoadAlbums(),
            Artists: library.LoadArtists()));
        if (generation != _loadGeneration)
        {
            return;
        }

        _allAlbums = aggregates.Albums;
        _allArtists = aggregates.Artists;
        RebuildAggregateViews();
        viewsPhase.Stop();
        _app.Log?.Info(
            $"shell: startup views ready albums={_allAlbums.Count} " +
            $"artists={_allArtists.Count} ms={App.StartupElapsedMs} " +
            $"phase_ms={viewsPhase.ElapsedMilliseconds}");
    }

    private void RebuildAggregateViews()
    {
        _albums.Clear();
        foreach (var album in _allAlbums)
        {
            _albums.Add(album);
        }
        _artists.Clear();
        foreach (var artist in _allArtists)
        {
            _artists.Add(artist);
        }
    }

    private void RebuildCollectionViews()
    {
        RebuildAggregateViews();
        RefreshVisibleTracks();
    }

    private void RefreshVisibleTracks()
    {
        IEnumerable<TrackItem> query = _allTracks;

        if (!string.IsNullOrWhiteSpace(_searchText))
        {
            var term = _searchText.Trim();
            query = query.Where(track =>
                Contains(track.Title, term) ||
                Contains(track.Artist, term) ||
                Contains(track.Album, term));
        }

        // Smart lists are cheap because everything they need is already on the
        // track rows: no extra query, no second load pass.
        switch (_smartMode)
        {
            case 1:
                query = query.OrderByDescending(track => track.AddedAt)
                             .ThenByDescending(track => track.Id)
                             .Take(200);
                break;
            case 2:
                query = query.Where(track => track.PlayCount == 0);
                break;
            case 3:
                query = query.Where(track =>
                    track.BitsPerSample >= 24 || track.SampleRate >= 96000);
                break;
            case 4:
                query = query.Where(track => IsLossless(track.Path));
                break;
        }

        if (_smartMode != 1)
        {
            query = ApplySort(query);
        }
        var selectedPath = (TrackList.SelectedItem as TrackItem)?.Path;

        // Swap the whole source in one assignment instead of adding rows one by
        // one: a 1万 track library spends about 0.1 s in CollectionChanged
        // notifications alone, and the list is rebuilt on every filter change
        // anyway. The capacity hint also avoids the growth copies.
        var visible = new List<TrackItem>(_allTracks.Count);
        foreach (var track in query)
        {
            visible.Add(track);
        }
        _visibleTracks = visible;
        TrackList.ItemsSource = visible;

        if (selectedPath is not null)
        {
            var selected = visible.FirstOrDefault(track =>
                string.Equals(track.Path, selectedPath, StringComparison.OrdinalIgnoreCase));
            if (selected is not null)
            {
                TrackList.SelectedItem = selected;
            }
        }
    }

    private static bool Contains(string value, string term) =>
        !string.IsNullOrEmpty(value) &&
        value.Contains(term, StringComparison.OrdinalIgnoreCase);

    // Codec names are not stored on the row, but the extension is enough for
    // the lossless bucket: mp3/ogg/aac/m4a are the lossy containers here.
    private static bool IsLossless(string path)
    {
        if (string.IsNullOrEmpty(path))
        {
            return false;
        }
        var extension = Path.GetExtension(path);
        return extension.Equals(".flac", StringComparison.OrdinalIgnoreCase) ||
               extension.Equals(".wav", StringComparison.OrdinalIgnoreCase) ||
               extension.Equals(".aiff", StringComparison.OrdinalIgnoreCase) ||
               extension.Equals(".ape", StringComparison.OrdinalIgnoreCase);
    }

    private void OnSmartModeChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressUi)
        {
            return;
        }
        _smartMode = Math.Max(0, SmartCombo.SelectedIndex);
        RefreshVisibleTracks();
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
        var display = DisplayArea.GetFromPoint(
            new PointInt32((int)(saved.X / scale), (int)(saved.Y / scale)),
            DisplayAreaFallback.Nearest);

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

    private async void OnScanClicked(object sender, RoutedEventArgs e)
    {
        if (!_ready)
        {
            return;
        }

        var picker = new FolderPicker();
        picker.FileTypeFilter.Add("*");
        WinRT.Interop.InitializeWithWindow.Initialize(
            picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
        var folder = await picker.PickSingleFolderAsync();
        if (folder is null)
        {
            return;
        }
        AddScanRoot(folder.Path);
        await ScanRootAsync(folder.Path, silent: false);
    }

    // Roots that still exist on disk; a removed or unavailable folder stays in
    // the settings list but never blocks startup.
    private List<string> ExistingScanRoots() =>
        _settings.Current.ScanRoots
            .Where(root => !string.IsNullOrEmpty(root) && Directory.Exists(root))
            .ToList();

    private void AddScanRoot(string path)
    {
        if (string.IsNullOrWhiteSpace(path))
        {
            return;
        }
        var roots = _settings.Current.ScanRoots;
        if (roots.Any(root => string.Equals(root, path,
                                            StringComparison.OrdinalIgnoreCase)))
        {
            return;
        }
        roots.Add(path);
        _settings.Current.LastScanRoot = path;
        _settings.Save(_settings.Current);
        RebuildScanRootsPanel();
        _monitor.SetRoots(ExistingScanRoots());
    }

    private void RemoveScanRoot(string path)
    {
        _settings.Current.ScanRoots.RemoveAll(root =>
            string.Equals(root, path, StringComparison.OrdinalIgnoreCase));
        _settings.Current.LastScanRoot = string.Empty;
        _settings.Save(_settings.Current);
        RebuildScanRootsPanel();
        _monitor.SetRoots(ExistingScanRoots());
    }

    private void ApplyScanExcludes()
    {
        if (_library is null)
        {
            return;
        }
        try
        {
            _library.SetScanExcludes(_settings.Current.ScanExcludes);
        }
        catch (Exception exception)
        {
            _app.Log?.Error("shell: set scan excludes failed: " + exception.Message);
        }
    }

    // One row per configured root: the path on the left, a remove button on the
    // right. The list is small by design, so the rows are built directly rather
    // than through a bound template.
    private void RebuildScanRootsPanel()
    {
        ScanRootsPanel.Children.Clear();
        if (_settings.Current.ScanRoots.Count == 0)
        {
            ScanRootsPanel.Children.Add(new TextBlock
            {
                Text = _localization.T("scan_none"),
                Style = (Style)Application.Current.Resources[
                    "CaptionTextBlockStyle"]
            });
            return;
        }

        foreach (var root in _settings.Current.ScanRoots)
        {
            var row = new Grid { ColumnSpacing = 8 };
            row.ColumnDefinitions.Add(new ColumnDefinition
            {
                Width = new GridLength(1, GridUnitType.Star)
            });
            row.ColumnDefinitions.Add(new ColumnDefinition
            {
                Width = GridLength.Auto
            });

            var label = new TextBlock
            {
                Text = root,
                Style = (Style)Application.Current.Resources[
                    "CaptionTextBlockStyle"],
                TextTrimming = TextTrimming.CharacterEllipsis,
                VerticalAlignment = VerticalAlignment.Center
            };
            var remove = new Button
            {
                Content = _localization.T("remove"),
                Padding = new Thickness(8, 2, 8, 2)
            };
            var captured = root;
            remove.Click += (_, _) => RemoveScanRoot(captured);
            Grid.SetColumn(remove, 1);

            row.Children.Add(label);
            row.Children.Add(remove);
            ScanRootsPanel.Children.Add(row);
        }
    }

    private async void OnAddScanRootClicked(object sender, RoutedEventArgs e)
    {
        var picker = new FolderPicker();
        picker.FileTypeFilter.Add("*");
        WinRT.Interop.InitializeWithWindow.Initialize(
            picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
        var folder = await picker.PickSingleFolderAsync();
        if (folder is null)
        {
            return;
        }
        AddScanRoot(folder.Path);
    }

    // Rewrites the exclusion list on every edit; the core only reads it when a
    // scan starts, so no rescan is triggered here.
    private void OnScanExcludesChanged(object sender, TextChangedEventArgs e)
    {
        if (_suppressUi)
        {
            return;
        }
        var patterns = ScanExcludesBox.Text
            .Split(new[] { "\r\n", "\n" }, StringSplitOptions.RemoveEmptyEntries)
            .Select(line => line.Trim())
            .Where(line => line.Length > 0)
            .ToList();
        if (patterns.SequenceEqual(_settings.Current.ScanExcludes))
        {
            return;
        }
        _settings.Current.ScanExcludes = patterns;
        ApplyScanExcludes();
        QueueSave();
    }

    private void OnScanMenuOpening(object sender, object e)
    {
        ScanMenu.Items.Clear();
        var add = new MenuFlyoutItem
        {
            Text = _localization.T("scan_add_folder")
        };
        add.Click += OnScanClicked;
        ScanMenu.Items.Add(add);

        var roots = ExistingScanRoots();
        if (roots.Count == 0)
        {
            return;
        }
        var all = new MenuFlyoutItem
        {
            Text = _localization.T("scan_rescan_all", roots.Count)
        };
        all.Click += async (_, _) => await ScanAllAsync(silent: false);
        ScanMenu.Items.Add(all);
        ScanMenu.Items.Add(new MenuFlyoutSeparator());
        foreach (var root in roots)
        {
            var item = new MenuFlyoutItem
            {
                Text = _localization.T("scan_rescan_root", root)
            };
            var captured = root;
            item.Click += async (_, _) => await ScanRootAsync(captured, silent: false);
            ScanMenu.Items.Add(item);
        }
    }

    private async Task<ScanResult?> ScanRootAsync(string root, bool silent)
    {
        if (_library is null)
        {
            return null;
        }
        if (_scanning)
        {
            _pendingRescan = true;
            return null;
        }

        _scanning = true;
        _scanVisible = !silent;
        _monitor.Pause();
        if (!silent)
        {
            ScanButton.IsEnabled = false;
            StatusText.Text = _localization.T("status_scanning");
            _scanTotal = await CountAudioFilesAsync(root);
            ScanProgress.IsIndeterminate = _scanTotal <= 0;
            ScanProgress.Maximum = Math.Max(1, _scanTotal);
            ScanProgress.Value = 0;
            ScanProgress.Visibility = Visibility.Visible;
            CancelScanButton.Visibility = Visibility.Visible;
            UpdateInfoBar();
        }

        try
        {
            var result = await _library.ScanAsync(root);
            _settings.Current.LastScanRoot = root;
            _settings.Save(_settings.Current);
            _monitor.SetRoots(ExistingScanRoots());
            await LoadViewsAsync();
            StatusText.Text = _localization.T(
                "status_scan_done", result.Added, result.Updated,
                result.Skipped, result.Missing);
            _app.Log?.Info(
                $"shell: scan done root={root} added={result.Added} updated={result.Updated} skipped={result.Skipped} missing={result.Missing}");
            return result;
        }
        catch (OperationCanceledException)
        {
            StatusText.Text = _localization.T("status_scan_cancelled");
            _app.Log?.Info("shell: scan cancelled by user");
            return null;
        }
        catch (Exception exception)
        {
            StatusText.Text = _localization.T("status_scan_failed", exception.Message);
            _app.Log?.Error("shell: scan failed: " + exception);
            return null;
        }
        finally
        {
            _scanning = false;
            _scanVisible = false;
            ScanButton.IsEnabled = true;
            ScanProgress.Visibility = Visibility.Collapsed;
            ScanProgress.IsIndeterminate = false;
            CancelScanButton.Visibility = Visibility.Collapsed;
            UpdateInfoBar();
            _monitor.Resume();
            if (_pendingRescan)
            {
                _pendingRescan = false;
                await ScanRootAsync(root, silent: true);
            }
        }
    }

    // Every configured root, scanned in order; the strip reports one total
    // instead of flashing a status per folder.
    private async Task ScanAllAsync(bool silent)
    {
        var roots = ExistingScanRoots();
        if (roots.Count == 0)
        {
            return;
        }
        var totals = new ScanResult();
        var scanned = 0;
        foreach (var root in roots)
        {
            var result = await ScanRootAsync(root, silent: true);
            if (result is null)
            {
                continue;
            }
            totals.Added += result.Value.Added;
            totals.Updated += result.Value.Updated;
            totals.Skipped += result.Value.Skipped;
            totals.Missing += result.Value.Missing;
            ++scanned;
        }
        if (scanned > 1 || silent)
        {
            StatusText.Text = _localization.T(
                "status_scan_done", totals.Added, totals.Updated,
                totals.Skipped, totals.Missing);
        }
        _app.Log?.Info(
            $"shell: scan all done roots={scanned} added={totals.Added} updated={totals.Updated} skipped={totals.Skipped} missing={totals.Missing}");
    }

    // The core reports how many files it has looked at, not how many there
    // are, so the shell counts the audio files first to show real progress.
    private static Task<int> CountAudioFilesAsync(string root) => Task.Run(() =>
    {
        var extensions = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
        {
            ".mp3", ".flac", ".m4a", ".wav", ".ogg"
        };
        try
        {
            var count = 0;
            foreach (var path in Directory.EnumerateFiles(
                         root, "*", SearchOption.AllDirectories))
            {
                if (extensions.Contains(Path.GetExtension(path)))
                {
                    ++count;
                }
            }
            return count;
        }
        catch
        {
            return 0;
        }
    });

    private void OnScanProgress(ulong scanned, string currentPath)
    {
        if (!_scanVisible)
        {
            return;
        }
        DispatcherQueue.TryEnqueue(() =>
        {
            if (_scanVisible)
            {
                ScanProgress.Value = Math.Min(scanned, (ulong)ScanProgress.Maximum);
                StatusText.Text = _scanTotal > 0
                    ? _localization.T("status_scanning_progress", scanned, _scanTotal)
                    : _localization.T("status_scanning_count", scanned);
            }
        });
    }

    private void OnCancelScanClicked(object sender, RoutedEventArgs e)
    {
        _library?.CancelScan();
        _app.Log?.Info("shell: cancel scan requested");
    }

    private void OnRefreshTick(DispatcherQueueTimer sender, object args)
    {
        if (_scanning || _scanVisible)
        {
            return;
        }
        if (ExistingScanRoots().Count == 0)
        {
            return;
        }
        _app.Log?.Info("shell: periodic library refresh");
        _ = ScanAllAsync(silent: true);
    }

    private void OnFolderChanged()
    {
        if (_scanning)
        {
            _pendingRescan = true;
            return;
        }
        if (ExistingScanRoots().Count > 0)
        {
            _ = ScanAllAsync(silent: true);
        }
    }

    private void OnSortChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressUi)
        {
            return;
        }
        _sortMode = Math.Clamp(SortCombo.SelectedIndex, 0, 3);
        RefreshVisibleTracks();
    }

    private IOrderedEnumerable<TrackItem> ApplySort(IEnumerable<TrackItem> query) =>
        _sortMode switch
        {
            1 => query.OrderBy(track => track.Artist,
                               StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.Album,
                              StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.DisplayTitle,
                              StringComparer.CurrentCultureIgnoreCase),
            2 => query.OrderBy(track => track.Album,
                               StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.Artist,
                              StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.DisplayTitle,
                              StringComparer.CurrentCultureIgnoreCase),
            3 => query.OrderBy(track => track.DurationMs)
                      .ThenBy(track => track.DisplayTitle,
                              StringComparer.CurrentCultureIgnoreCase),
            _ => query.OrderBy(track => track.DisplayTitle,
                               StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.Artist,
                              StringComparer.CurrentCultureIgnoreCase)
        };

    private void OnSearchTextChanged(AutoSuggestBox sender,
                                     AutoSuggestBoxTextChangedEventArgs args)
    {
        if (_suppressUi)
        {
            return;
        }
        _searchText = SearchBox.Text;
        if (string.IsNullOrEmpty(_searchText))
        {
            _searchTimer.Stop();
            RefreshVisibleTracks();
            return;
        }
        _searchTimer.Stop();
        _searchTimer.Start();
    }

    // ---- Album and artist details ---------------------------------------

    // The detail replaces the grid instead of filtering the tracks page: the
    // album order (disc, then track number) is the point of the view.
    private void OnAlbumItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is not AlbumItem album)
        {
            return;
        }

        var tracks = _allTracks
            .Where(track =>
                string.Equals(track.Album, album.Name,
                              StringComparison.OrdinalIgnoreCase) &&
                string.Equals(track.Artist, album.AlbumArtist,
                              StringComparison.OrdinalIgnoreCase))
            .OrderBy(track => track.DiscNo)
            .ThenBy(track => track.TrackNo)
            .ThenBy(track => track.DisplayTitle,
                    StringComparer.CurrentCultureIgnoreCase)
            .ToList();
        _albumDetailTracks = tracks;

        AlbumDetailTitle.Text = album.Name;
        AlbumDetailSubtitle.Text = string.IsNullOrWhiteSpace(album.AlbumArtist)
            ? _localization.T("unknown_artist")
            : album.AlbumArtist;
        AlbumDetailCount.Text = album.Year > 0
            ? _localization.T("album_summary", tracks.Count, album.Year)
            : _localization.T("track_count", tracks.Count);
        AlbumDetailCover.Source = CoverImageCache.Get(album.CoverFile);
        AlbumTrackList.ItemsSource = tracks;
        AlbumPlayAllButton.IsEnabled = tracks.Count > 0;
        AlbumEnqueueButton.IsEnabled = tracks.Count > 0;

        AlbumGrid.Visibility = Visibility.Collapsed;
        AlbumDetailPanel.Visibility = Visibility.Visible;
    }

    private void OnAlbumBackClicked(object sender, RoutedEventArgs e)
    {
        AlbumDetailPanel.Visibility = Visibility.Collapsed;
        AlbumGrid.Visibility = Visibility.Visible;
        _albumDetailTracks = Array.Empty<TrackItem>();
    }

    private void OnArtistItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is not ArtistItem artist)
        {
            return;
        }

        var tracks = _allTracks
            .Where(track => string.Equals(track.Artist, artist.Name,
                                          StringComparison.OrdinalIgnoreCase))
            .OrderBy(track => track.Album,
                     StringComparer.CurrentCultureIgnoreCase)
            .ThenBy(track => track.DiscNo)
            .ThenBy(track => track.TrackNo)
            .ToList();
        _artistDetailTracks = tracks;
        var albums = tracks
            .Select(track => track.Album)
            .Distinct(StringComparer.CurrentCultureIgnoreCase)
            .Count();

        ArtistDetailTitle.Text = artist.Name;
        ArtistDetailCount.Text = _localization.T("artist_summary", tracks.Count,
                                                 albums);
        ArtistTrackList.ItemsSource = tracks;
        ArtistPlayAllButton.IsEnabled = tracks.Count > 0;
        ArtistEnqueueButton.IsEnabled = tracks.Count > 0;

        ArtistList.Visibility = Visibility.Collapsed;
        ArtistDetailPanel.Visibility = Visibility.Visible;
    }

    private void OnArtistBackClicked(object sender, RoutedEventArgs e)
    {
        ArtistDetailPanel.Visibility = Visibility.Collapsed;
        ArtistList.Visibility = Visibility.Visible;
        _artistDetailTracks = Array.Empty<TrackItem>();
    }

    private void OnAlbumPlayAllClicked(object sender, RoutedEventArgs e) =>
        PlayTracks(_albumDetailTracks);

    private void OnAlbumEnqueueClicked(object sender, RoutedEventArgs e) =>
        EnqueueTracks(_albumDetailTracks, playNext: false);

    private void OnArtistPlayAllClicked(object sender, RoutedEventArgs e) =>
        PlayTracks(_artistDetailTracks);

    private void OnArtistEnqueueClicked(object sender, RoutedEventArgs e) =>
        EnqueueTracks(_artistDetailTracks, playNext: false);

    private void OnDetailTrackDoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        if (sender is not ListView list || list.SelectedItem is not TrackItem track)
        {
            return;
        }
        if (list.ItemsSource is not IEnumerable<TrackItem> source)
        {
            return;
        }
        var tracks = source.ToList();
        var index = tracks.IndexOf(track);
        if (index >= 0)
        {
            PlayTracksFrom(tracks, index);
        }
    }

    // Enter plays the selection and Delete removes it, matching the main list,
    // so the detail view does not need its own context menu.
    private void OnDetailTrackListKeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (sender is not ListView list)
        {
            return;
        }
        if (e.Key == Windows.System.VirtualKey.Enter)
        {
            e.Handled = true;
            if (list.SelectedItem is TrackItem track &&
                list.ItemsSource is IEnumerable<TrackItem> source)
            {
                var tracks = source.ToList();
                var index = tracks.IndexOf(track);
                if (index >= 0)
                {
                    PlayTracksFrom(tracks, index);
                }
            }
        }
        else if (e.Key == Windows.System.VirtualKey.Delete)
        {
            e.Handled = true;
            var removed = new List<TrackItem>();
            foreach (var item in list.SelectedItems)
            {
                if (item is TrackItem track)
                {
                    removed.Add(track);
                }
            }
            if (removed.Count == 0 && list.SelectedItem is TrackItem single)
            {
                removed.Add(single);
            }
            RemoveTracks(removed);
        }
    }

    private void OnTrackDoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        if (_player is null || TrackList.SelectedItem is not TrackItem track)
        {
            return;
        }

        var selected = SelectedTracks();
        if (selected.Count > 1)
        {
            PlayTracks(selected);
            return;
        }

        var paths = _visibleTracks
            .Where(item => !string.IsNullOrEmpty(item.Path))
            .Select(item => item.Path)
            .ToList();
        if (paths.Count == 0)
        {
            return;
        }
        var start = paths.IndexOf(track.Path);
        try
        {
            var startIndex = start < 0 ? 0 : start;
            _player.PlayQueue(paths, startIndex);
            SetQueueState(paths, startIndex);
        }
        catch (Exception exception)
        {
            StatusText.Text = _localization.T("status_play_failed", exception.Message);
            _app.Log?.Error("shell: play failed: " + exception.Message);
        }
    }

    private List<TrackItem> SelectedTracks()
    {
        var selected = new List<TrackItem>();
        foreach (var item in TrackList.SelectedItems)
        {
            if (item is TrackItem track)
            {
                selected.Add(track);
            }
        }
        if (selected.Count == 0 && TrackList.SelectedItem is TrackItem single)
        {
            selected.Add(single);
        }
        return selected;
    }

    public void PlayExternalFile(string path)
    {
        if (_player is null || string.IsNullOrWhiteSpace(path))
        {
            return;
        }
        try
        {
            _app.Log?.Info("shell: play external file " + path);
            _player.PlayQueue(new[] { path }, 0);
            _queuePaths.Clear();
            _queuePaths.Add(path);
            _queueIndex = 0;
            UpdateNextTrack();
            ScheduleQueueSave();
        }
        catch (Exception exception)
        {
            StatusText.Text = _localization.T("status_play_failed", exception.Message);
            _app.Log?.Error("shell: external play failed: " + exception.Message);
        }
    }

    private void OnPlayNextClicked(object sender, RoutedEventArgs e) =>
        EnqueueSelected(playNext: true);

    private void OnAddToQueueClicked(object sender, RoutedEventArgs e) =>
        EnqueueSelected(playNext: false);

    private async void OnLookupMetadataClicked(object sender, RoutedEventArgs e)
    {
        if (_library is null)
        {
            return;
        }
        var track = SelectedTracks().FirstOrDefault();
        if (track is null)
        {
            return;
        }

        try
        {
            StatusText.Text = _localization.T("lookup_metadata");
            var candidates = await MetadataLookupService.SearchAsync(track);
            if (candidates.Count == 0)
            {
                StatusText.Text = _localization.T("metadata_no_match");
                return;
            }
            var best = candidates
                .OrderByDescending(candidate => candidate.Score)
                .First();
            var panel = new StackPanel { Spacing = 6 };
            panel.Children.Add(new TextBlock
            {
                Text = best.Title,
                Style = (Style)Application.Current.Resources[
                    "BodyStrongTextBlockStyle"],
                TextWrapping = TextWrapping.Wrap
            });
            panel.Children.Add(new TextBlock
            {
                Text = string.Join(" · ", new[]
                {
                    best.Artist,
                    best.Album,
                    best.Year > 0 ? best.Year.ToString() : string.Empty
                }.Where(value => !string.IsNullOrWhiteSpace(value))),
                TextWrapping = TextWrapping.Wrap
            });
            panel.Children.Add(new TextBlock
            {
                Text = _localization.T("metadata_source"),
                Style = (Style)Application.Current.Resources[
                    "CaptionTextBlockStyle"]
            });

            var dialog = new ContentDialog
            {
                XamlRoot = RootGrid.XamlRoot,
                Title = _localization.T("metadata_lookup_title"),
                Content = panel,
                PrimaryButtonText = _localization.T("metadata_apply"),
                CloseButtonText = _localization.T("metadata_cancel"),
                DefaultButton = ContentDialogButton.Primary
            };
            if (await dialog.ShowAsync() != ContentDialogResult.Primary)
            {
                return;
            }

            _library.UpdateTrackMetadata(track.Id, best.Title, best.Artist,
                                         best.Album, best.Year);
            ReplaceTrackMetadata(track, best);
            RefreshVisibleTracks();
            await LoadViewsAsync();
            StatusText.Text = _localization.T("metadata_applied", best.Title);
        }
        catch (Exception exception)
        {
            StatusText.Text = _localization.T("metadata_lookup_failed",
                                              exception.Message);
            _app.Log?.Error("shell: metadata lookup failed: " + exception.Message);
        }
    }

    private void ReplaceTrackMetadata(TrackItem track, MetadataCandidate candidate)
    {
        var index = _allTracks.IndexOf(track);
        if (index < 0)
        {
            return;
        }
        var updated = new TrackItem
        {
            Id = track.Id,
            Title = candidate.Title,
            Artist = candidate.Artist,
            Album = candidate.Album,
            Path = track.Path,
            CoverFile = track.CoverFile,
            DurationMs = track.DurationMs,
            TrackNo = track.TrackNo,
            DiscNo = track.DiscNo,
            SampleRate = track.SampleRate,
            BitsPerSample = track.BitsPerSample,
            PlayCount = track.PlayCount,
            LastPlayedAt = track.LastPlayedAt,
            AddedAt = track.AddedAt
        };
        _allTracks[index] = updated;
        if (ReferenceEquals(_currentTrack, track))
        {
            _currentTrack = updated;
            CurrentTitle.Text = updated.DisplayTitle;
            CurrentArtist.Text = updated.DisplaySubtitle;
        }
    }

    private void EnqueueSelected(bool playNext) =>
        EnqueueTracks(SelectedTracks(), playNext);

    // Shared by the context menu and the album/artist header buttons: appends
    // the tracks, or starts playing when nothing is queued yet.
    private void EnqueueTracks(IReadOnlyList<TrackItem> tracks, bool playNext)
    {
        if (_player is null)
        {
            return;
        }
        var paths = tracks
            .Where(track => !string.IsNullOrEmpty(track.Path))
            .Select(track => track.Path)
            .ToList();
        if (paths.Count == 0)
        {
            return;
        }
        if (!_player.HasQueue)
        {
            PlayTracks(tracks);
            return;
        }

        try
        {
            if (playNext)
            {
                _player.InsertNext(paths);
                var insert = Math.Clamp(_queueIndex + 1, 0, _queuePaths.Count);
                _queuePaths.InsertRange(insert, paths);
            }
            else
            {
                _player.AppendQueue(paths);
                _queuePaths.AddRange(paths);
            }
            UpdateNextTrack();
            ScheduleQueueSave();
            StatusText.Text = _localization.T(
                playNext ? "status_play_next" : "status_queued", paths.Count);
        }
        catch (Exception exception)
        {
            StatusText.Text = _localization.T("status_play_failed", exception.Message);
            _app.Log?.Error("shell: queue update failed: " + exception.Message);
        }
    }

    private void SetQueueState(IReadOnlyList<string> paths, int startIndex)
    {
        if (paths.Count == 0)
        {
            return;
        }
        if (startIndex < 0 || startIndex >= paths.Count)
        {
            startIndex = 0;
        }
        _queuePaths.Clear();
        for (var i = 0; i < paths.Count; i++)
        {
            _queuePaths.Add(paths[(startIndex + i) % paths.Count]);
        }
        _queueIndex = 0;
        UpdateNextTrack();
        ScheduleQueueSave();
    }

    private void UpdateNextTrack()
    {
        var next = _queueIndex >= 0 && _queueIndex + 1 < _queuePaths.Count
            ? _queuePaths[_queueIndex + 1]
            : null;
        NextTrackText.Text = string.IsNullOrEmpty(next)
            ? string.Empty
            : _localization.T("next_track_label", Path.GetFileName(next));
    }

    private void ScheduleQueueSave()
    {
        if (_queuePaths.Count == 0)
        {
            _settings.Current.Queue = new List<string>();
            _settings.Current.QueuePositionMs = 0;
        }
        else
        {
            var start = Math.Clamp(_queueIndex < 0 ? 0 : _queueIndex, 0,
                                   _queuePaths.Count - 1);
            var ordered = _queuePaths.Skip(start)
                .Concat(_queuePaths.Take(start))
                .ToList();
            _settings.Current.Queue = ordered;
            _settings.Current.QueuePositionMs = _player?.Progress().PositionMs ?? 0;
        }
        _saveTimer.Stop();
        _saveTimer.Start();
    }

    private void RestoreQueue()
    {
        if (_player is null || _player.HasQueue || _player.State != 0 ||
            _queuePaths.Count > 0)
        {
            return;
        }
        var paths = _settings.Current.Queue
            .Where(path => !string.IsNullOrEmpty(path) && File.Exists(path))
            .ToList();
        if (paths.Count == 0)
        {
            return;
        }
        try
        {
            _player.LoadQueue(paths, 0);
            _queuePaths.Clear();
            _queuePaths.AddRange(paths);
            _queueIndex = 0;
            UpdateNextTrack();
            _app.Log?.Info($"shell: restored queue count={paths.Count}");
        }
        catch (Exception exception)
        {
            _app.Log?.Error("shell: restore queue failed: " + exception.Message);
        }
    }

    private void PlayTracks(IReadOnlyList<TrackItem> tracks) =>
        PlayTracksFrom(tracks, 0);

    // startIndex lets a detail list start at the double-clicked row while the
    // whole album (or artist) stays in the queue.
    private void PlayTracksFrom(IReadOnlyList<TrackItem> tracks, int startIndex)
    {
        if (_player is null)
        {
            return;
        }
        var paths = tracks
            .Where(track => !string.IsNullOrEmpty(track.Path))
            .Select(track => track.Path)
            .ToList();
        if (paths.Count == 0)
        {
            return;
        }
        try
        {
            _player.PlayQueue(paths, startIndex);
            SetQueueState(paths, startIndex);
        }
        catch (Exception exception)
        {
            StatusText.Text = _localization.T("status_play_failed", exception.Message);
            _app.Log?.Error("shell: play failed: " + exception.Message);
        }
    }

    private void OnPlaySelectedClicked(object sender, RoutedEventArgs e) =>
        PlayTracks(SelectedTracks());

    private void OnRevealSelectedClicked(object sender, RoutedEventArgs e)
    {
        var track = SelectedTracks().FirstOrDefault();
        if (track is null || string.IsNullOrEmpty(track.Path))
        {
            return;
        }
        try
        {
            Process.Start(new ProcessStartInfo("explorer.exe",
                                               $"/select,\"{track.Path}\"")
            {
                UseShellExecute = true
            });
        }
        catch (Exception exception)
        {
            _app.Log?.Error("shell: reveal failed: " + exception.Message);
        }
    }

    // Multiple selection copies one path per line so the result can be pasted
    // straight into a terminal or a playlist file.
    private void OnCopyPathClicked(object sender, RoutedEventArgs e)
    {
        var paths = SelectedTracks()
            .Select(track => track.Path)
            .Where(path => !string.IsNullOrEmpty(path))
            .ToList();
        if (paths.Count == 0)
        {
            return;
        }
        var package = new DataPackage();
        package.SetText(string.Join(Environment.NewLine, paths));
        Clipboard.SetContent(package);
        StatusText.Text = _localization.T("status_copied", paths.Count);
    }

    private async void OnPropertiesClicked(object sender, RoutedEventArgs e)
    {
        var track = SelectedTracks().FirstOrDefault();
        if (track is null || string.IsNullOrEmpty(track.Path))
        {
            return;
        }
        var details = _library?.ReadStreamInfo(track.Path);
        if (details is null)
        {
            StatusText.Text = _localization.T("info_unavailable");
            return;
        }

        var grid = new Grid
        {
            ColumnSpacing = 16,
            RowSpacing = 6,
            MinWidth = 320
        };
        grid.ColumnDefinitions.Add(new ColumnDefinition
        {
            Width = GridLength.Auto
        });
        grid.ColumnDefinitions.Add(new ColumnDefinition
        {
            Width = new GridLength(1, GridUnitType.Star)
        });
        foreach (var (label, value) in StreamRows(track, details))
        {
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            var row = grid.RowDefinitions.Count - 1;
            var header = new TextBlock
            {
                Text = label,
                Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"],
                Foreground = (Brush)Application.Current.Resources[
                    "TextFillColorSecondaryBrush"]
            };
            Grid.SetRow(header, row);
            grid.Children.Add(header);
            var body = new TextBlock
            {
                Text = value,
                TextWrapping = TextWrapping.Wrap
            };
            Grid.SetRow(body, row);
            Grid.SetColumn(body, 1);
            grid.Children.Add(body);
        }

        var dialog = new ContentDialog
        {
            XamlRoot = RootGrid.XamlRoot,
            Title = _localization.T("properties_title"),
            Content = grid,
            CloseButtonText = _localization.T("close"),
            DefaultButton = ContentDialogButton.Close
        };
        await dialog.ShowAsync();
    }

    private IEnumerable<(string Label, string Value)> StreamRows(
        TrackItem track, TrackStreamDetails details)
    {
        var unknown = _localization.T("info_unknown");
        if (!string.IsNullOrWhiteSpace(details.Container))
        {
            yield return (_localization.T("info_container"), details.Container);
        }
        if (!string.IsNullOrWhiteSpace(details.Codec))
        {
            yield return (_localization.T("info_codec"),
                          details.Codec.ToUpperInvariant());
        }
        if (details.SampleRate > 0)
        {
            var kilo = details.SampleRate / 1000.0;
            yield return (_localization.T("info_sample_rate"),
                          $"{kilo:0.#} kHz");
        }
        if (details.ChannelCount > 0)
        {
            var channels = details.ChannelCount switch
            {
                1 => _localization.T("channels_mono"),
                2 => _localization.T("channels_stereo"),
                var count => _localization.T("channels_count", count)
            };
            yield return (_localization.T("info_channels"), channels);
        }
        if (details.BitsPerSample > 0)
        {
            yield return (_localization.T("info_bit_depth"),
                          $"{details.BitsPerSample} bit");
        }
        if (details.BitRate > 0)
        {
            yield return (_localization.T("info_bit_rate"),
                          $"{details.BitRate / 1000} kbps");
        }
        var duration = details.DurationMs > 0 ? details.DurationMs : track.DurationMs;
        yield return (_localization.T("info_duration"),
                      duration > 0 ? FormatTime(duration) : unknown);
        yield return (_localization.T("info_file_size"),
                      details.FileSize > 0 ? FormatSize(details.FileSize) : unknown);
        yield return (_localization.T("info_path"), track.Path);
    }

    private static string FormatSize(long bytes)
    {
        string[] units = { "B", "KB", "MB", "GB" };
        var size = (double)bytes;
        var unit = 0;
        while (size >= 1024 && unit < units.Length - 1)
        {
            size /= 1024;
            ++unit;
        }
        return unit == 0 ? $"{bytes} B" : $"{size:0.0} {units[unit]}";
    }

    private void OnRemoveSelectedClicked(object sender, RoutedEventArgs e) =>
        RemoveTracks(SelectedTracks());

    private void OnTrackListKeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (e.Key == Windows.System.VirtualKey.Enter)
        {
            e.Handled = true;
            PlayTracks(SelectedTracks());
        }
        else if (e.Key == Windows.System.VirtualKey.Delete)
        {
            e.Handled = true;
            RemoveTracks(SelectedTracks());
        }
    }

    private void RemoveTracks(IReadOnlyList<TrackItem> tracks)
    {
        if (_library is null || tracks.Count == 0)
        {
            return;
        }
        var removed = 0;
        foreach (var track in tracks)
        {
            try
            {
                _library.RemoveTrack(track.Id);
                ++removed;
            }
            catch (Exception exception)
            {
                StatusText.Text = _localization.T("status_remove_failed",
                                                  exception.Message);
                _app.Log?.Error("shell: remove failed: " + exception.Message);
                break;
            }
        }
        if (removed > 0)
        {
            StatusText.Text = _localization.T("status_removed", removed);
            _ = LoadViewsAsync();
        }
    }

    private void OnTrackChanged(string path)
    {
        _currentTrack = FindTrack(path);
        if (_currentTrack is not null)
        {
            // One play per start, before the smart list is next recomputed.
            _library?.MarkPlayed(_currentTrack.Id);
            ++_currentTrack.PlayCount;
        }
        _queueIndex = _queuePaths.FindIndex(item =>
            string.Equals(item, path, StringComparison.OrdinalIgnoreCase));
        if (_queueIndex < 0)
        {
            _queuePaths.Clear();
            _queuePaths.Add(path);
            _queueIndex = 0;
        }
        LoadLyrics(path);
        UpdateNextTrack();
        ScheduleQueueSave();
        UpdatePlayingMarker(_currentTrack);
        if (_currentTrack is null)
        {
            CurrentTitle.Text = Path.GetFileName(path);
            CurrentArtist.Text = string.Empty;
            CoverImage.Source = null;
            return;
        }

        CurrentTitle.Text = _currentTrack.DisplayTitle;
        CurrentArtist.Text = _currentTrack.DisplaySubtitle;
        CoverImage.Source = CoverImageCache.Get(_currentTrack.CoverFile);
        _app.Smtc?.UpdateTrack(_currentTrack);
    }

    private void LoadLyrics(string path)
    {
        _lyrics = LyricsService.Load(path);
        _app.Log?.Info($"shell: lyrics lines={_lyrics.Lines.Count} synced={_lyrics.IsSynced}");
        _lyricIndex = -1;
        LyricsList.ItemsSource = _lyrics.Lines;
        LyricsList.Visibility = _lyrics.HasLyrics
            ? Visibility.Visible
            : Visibility.Collapsed;
        LyricsEmptyText.Text = _localization.T("lyrics_empty");
        LyricsEmptyText.Visibility = _lyrics.HasLyrics
            ? Visibility.Collapsed
            : Visibility.Visible;
        UpdateLyrics(0);
    }

    private void UpdateLyrics(long positionMs)
    {
        if (!_lyrics.IsSynced)
        {
            return;
        }
        var index = _lyrics.IndexAt(positionMs);
        if (index == _lyricIndex)
        {
            return;
        }
        _lyricIndex = index;
        if (index < 0)
        {
            LyricsList.SelectedIndex = -1;
            return;
        }
        LyricsList.SelectedIndex = index;
        LyricsList.ScrollIntoView(_lyrics.Lines[index]);
    }

    // Marks the playing row and brings it into view without touching the
    // selection, so a user picking other rows is not fought mid-playback.
    private void UpdatePlayingMarker(TrackItem? track)
    {
        if (ReferenceEquals(_playingTrack, track))
        {
            return;
        }
        if (_playingTrack is not null)
        {
            _playingTrack.IsPlaying = false;
        }
        _playingTrack = track;
        if (track is null)
        {
            return;
        }
        track.IsPlaying = true;
        if (_visibleTracks.Contains(track))
        {
            TrackList.ScrollIntoView(track);
        }
    }

    private void OnQueueFinished()
    {
        _currentTrack = null;
        UpdatePlayingMarker(null);
        PlayPauseButton.Content = new FontIcon { Glyph = "\uE768" };
        _app.Smtc?.SetState(0);
        PositionSlider.Value = 0;
        PositionText.Text = "0:00";
        CurrentTitle.Text = _localization.T("not_playing");
        CurrentArtist.Text = string.Empty;
        CoverImage.Source = null;
        LoadLyrics(string.Empty);
        UpdateNextTrack();
        ScheduleQueueSave();
    }

    private void OnDeviceLost() =>
        StatusText.Text = _localization.T("status_device_lost");

    private void OnDeviceReopened() =>
        StatusText.Text = _localization.T("status_device_reopened");

    private void OnPlayerFailed(string message)
    {
        StatusText.Text = _localization.T("status_play_failed", message);
        _app.Log?.Error("player: " + message);
    }

    private void OnTimerTick(DispatcherQueueTimer sender, object args)
    {
        if (_player is null)
        {
            return;
        }

        var state = _player.State;
        if (state != _lastUiState)
        {
            _lastUiState = state;
            PlayPauseButton.Content = new FontIcon
            {
                Glyph = state == PlayingState ? "\uE769" : "\uE768"
            };
            _app.Smtc?.SetState(state);
        }

        // Paused streams do not advance; skip the progress and SMTC timeline
        // work instead of rebuilding it four times per second.
        if (state != PlayingState)
        {
            return;
        }

        var (position, duration) = _player.Progress();
        if (duration <= 0)
        {
            return;
        }
        PositionSlider.Maximum = duration;
        var previousSuppress = _suppressUi;
        _suppressUi = true;
        PositionSlider.Value = Math.Clamp(position, 0, duration);
        _suppressUi = previousSuppress;
        PositionText.Text = FormatTime(position);
        DurationText.Text = FormatTime(duration);
        UpdateLyrics(position);
        _app.Smtc?.UpdateTimeline(position, duration);
    }

    private static string FormatTime(long milliseconds)
    {
        var span = TimeSpan.FromMilliseconds(Math.Max(0, milliseconds));
        return span.TotalHours >= 1
            ? span.ToString(@"h\:mm\:ss")
            : span.ToString(@"m\:ss");
    }

    private void OnPlayPauseClicked(object sender, RoutedEventArgs e)
    {
        if (_player is null)
        {
            return;
        }
        if (_player.State == PlayingState)
        {
            _player.Pause();
        }
        else
        {
            _player.Play();
        }
    }

    private void OnNextClicked(object sender, RoutedEventArgs e) => _player?.Next();

    private void OnPreviousClicked(object sender, RoutedEventArgs e) => _player?.Previous();

    private void OnPositionChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_suppressUi || _player is null)
        {
            return;
        }
        _player.Seek((long)e.NewValue);
    }

    private void OnVolumeChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_suppressUi)
        {
            return;
        }
        _player?.SetVolume((int)e.NewValue);
        _settings.Current.Volume = (int)e.NewValue;
        QueueSave();
    }

    private void OnModeChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressUi || ModeCombo.SelectedIndex < 0)
        {
            return;
        }
        _settings.Current.RepeatMode = ModeCombo.SelectedIndex;
        _player?.SetRepeatMode(ModeCombo.SelectedIndex);
        QueueSave();
    }

    private void OnThemeChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressUi || ThemeCombo.SelectedIndex < 0)
        {
            return;
        }
        _settings.Current.Theme = ThemeCombo.SelectedIndex switch
        {
            1 => "light",
            2 => "dark",
            _ => "system"
        };
        ApplyTheme();
        QueueSave();
    }

    private void OnLanguageChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressUi || LanguageCombo.SelectedIndex < 0)
        {
            return;
        }
        _settings.Current.Language = LanguageCombo.SelectedIndex == 1 ? "en" : "zh";
        _localization.SetLanguage(_settings.Current.Language);
        ApplyLanguage();
        QueueSave();
    }

    private void OnMiniClicked(object sender, RoutedEventArgs e) => _app.ToggleMiniPlayer();

    private void QueueSave()
    {
        _saveTimer.Stop();
        _saveTimer.Start();
    }

    private bool IsTextBoxFocused() =>
        FocusManager.GetFocusedElement(RootGrid.XamlRoot) is TextBox;

    private void OnPlayPauseShortcut(KeyboardAccelerator sender,
                                     KeyboardAcceleratorInvokedEventArgs args)
    {
        args.Handled = true;
        _app.TogglePlayPause();
    }

    private void OnPreviousShortcut(KeyboardAccelerator sender,
                                    KeyboardAcceleratorInvokedEventArgs args)
    {
        if (IsTextBoxFocused())
        {
            args.Handled = false;
            return;
        }
        args.Handled = true;
        _player?.Previous();
    }

    private void OnNextShortcut(KeyboardAccelerator sender,
                                KeyboardAcceleratorInvokedEventArgs args)
    {
        if (IsTextBoxFocused())
        {
            args.Handled = false;
            return;
        }
        args.Handled = true;
        _player?.Next();
    }

    private void OnVolumeUpShortcut(KeyboardAccelerator sender,
                                    KeyboardAcceleratorInvokedEventArgs args)
    {
        if (IsTextBoxFocused())
        {
            args.Handled = false;
            return;
        }
        args.Handled = true;
        VolumeSlider.Value = Math.Min(100, VolumeSlider.Value + 5);
    }

    private void OnVolumeDownShortcut(KeyboardAccelerator sender,
                                      KeyboardAcceleratorInvokedEventArgs args)
    {
        if (IsTextBoxFocused())
        {
            args.Handled = false;
            return;
        }
        args.Handled = true;
        VolumeSlider.Value = Math.Max(0, VolumeSlider.Value - 5);
    }

    private void OnFocusSearchShortcut(KeyboardAccelerator sender,
                                       KeyboardAcceleratorInvokedEventArgs args)
    {
        args.Handled = true;
        MainPivot.SelectedIndex = 0;
        SearchBox.Focus(FocusState.Programmatic);
    }

    private void OnMiniShortcut(KeyboardAccelerator sender,
                                KeyboardAcceleratorInvokedEventArgs args)
    {
        args.Handled = true;
        _app.ToggleMiniPlayer();
    }

    private void OnDragOver(object sender, DragEventArgs e)
    {
        if (e.DataView.Contains(StandardDataFormats.StorageItems))
        {
            e.AcceptedOperation = DataPackageOperation.Copy;
        }
    }

    private async void OnDrop(object sender, DragEventArgs e)
    {
        if (!e.DataView.Contains(StandardDataFormats.StorageItems))
        {
            return;
        }

        var deferral = e.GetDeferral();
        try
        {
            var items = await e.DataView.GetStorageItemsAsync();
            var folders = new List<string>();
            var files = new List<string>();
            foreach (var item in items)
            {
                var path = item.Path;
                if (string.IsNullOrEmpty(path))
                {
                    continue;
                }
                if (item is StorageFolder)
                {
                    folders.Add(path);
                }
                else if (item is StorageFile)
                {
                    files.Add(path);
                }
            }

            if (files.Count > 0 && _player is not null)
            {
                files.Sort(StringComparer.OrdinalIgnoreCase);
                if (_player.HasQueue)
                {
                    _player.AppendQueue(files);
                    _queuePaths.AddRange(files);
                    UpdateNextTrack();
                    ScheduleQueueSave();
                    StatusText.Text = _localization.T("status_queued", files.Count);
                }
                else
                {
                    _player.PlayQueue(files, 0);
                    SetQueueState(files, 0);
                }
            }
            foreach (var folder in folders)
            {
                await ScanRootAsync(folder, silent: false);
            }
        }
        finally
        {
            deferral.Complete();
        }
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
