using System;
using System.Collections.Generic;
using System.Collections.ObjectModel;
using System.IO;
using System.Threading.Tasks;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Controls.Primitives;
using Microsoft.UI.Xaml.Input;
using Microsoft.UI.Xaml.Media.Imaging;
using NopeMusic.App.Models;
using NopeMusic.App.Native;
using NopeMusic.App.Services;
using Windows.Storage.Pickers;

namespace NopeMusic.App;

public sealed partial class MainWindow : Window
{
    private const int PlayingState = 1;

    private readonly ObservableCollection<TrackItem> _visibleTracks = new();
    private readonly Dictionary<string, TrackItem> _trackByPath =
        new(StringComparer.OrdinalIgnoreCase);

    private LibraryService? _library;
    private PlayerService? _player;
    private SmtcService? _smtc;
    private DispatcherQueueTimer? _timer;
    private TrackItem? _current;
    private bool _ready;
    private bool _updatingSlider;

    public MainWindow()
    {
        InitializeComponent();
        Title = "NopeMusic";
        TrackList.ItemsSource = _visibleTracks;
        Activated += OnFirstActivated;
        Closed += OnClosed;
    }

    private void OnFirstActivated(object sender, WindowActivatedEventArgs args)
    {
        Activated -= OnFirstActivated;
        TryInitialize();
    }

    private void TryInitialize()
    {
        try
        {
            if (NativeMethods.AbiVersion() != 4)
            {
                StatusText.Text = $"核心 ABI 不匹配：{NativeMethods.AbiVersion()}，需要 4";
                ScanButton.IsEnabled = false;
                return;
            }

            _library = new LibraryService();
            _player = new PlayerService(DispatcherQueue);
            _player.TrackChanged += OnTrackChanged;
            _player.QueueFinished += OnQueueFinished;
            _player.DeviceLost += () => StatusText.Text = "音频设备已断开，正在尝试恢复…";
            _player.DeviceReopened += () => StatusText.Text = "音频设备已恢复";
            _player.Failed += message => StatusText.Text = "播放失败：" + message;

            var handle = WinRT.Interop.WindowNative.GetWindowHandle(this);
            _smtc = new SmtcService(handle, _player, DispatcherQueue);
            _smtc.SetState(0);

            _timer = DispatcherQueue.CreateTimer();
            _timer.Interval = TimeSpan.FromMilliseconds(250);
            _timer.Tick += OnTimerTick;
            _timer.Start();

            _ready = true;
            _ = LoadTracksAsync();
        }
        catch (Exception exception)
        {
            StatusText.Text = "初始化失败：" + exception.Message;
            ScanButton.IsEnabled = false;
        }
    }

    private async Task LoadTracksAsync()
    {
        if (_library is null)
        {
            return;
        }

        StatusText.Text = "正在读取媒体库…";
        var library = _library;
        var tracks = await Task.Run(() => library.LoadAll());

        _visibleTracks.Clear();
        _trackByPath.Clear();
        foreach (var track in tracks)
        {
            _visibleTracks.Add(track);
            if (!string.IsNullOrEmpty(track.Path))
            {
                _trackByPath[track.Path] = track;
            }
        }

        CountText.Text = $"{tracks.Count} 首";
        StatusText.Text = tracks.Count == 0
            ? "还没有曲目，先选择一个文件夹扫描"
            : "就绪";
    }

    private async void OnScanClicked(object sender, RoutedEventArgs e)
    {
        if (!_ready || _library is null)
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

        ScanButton.IsEnabled = false;
        StatusText.Text = "正在扫描…";
        try
        {
            var result = await _library.ScanAsync(folder.Path);
            StatusText.Text =
                $"扫描完成：新增 {result.Added}，更新 {result.Updated}，跳过 {result.Skipped}，缺失 {result.Missing}";
            await LoadTracksAsync();
        }
        catch (Exception exception)
        {
            StatusText.Text = "扫描失败：" + exception.Message;
        }
        finally
        {
            ScanButton.IsEnabled = true;
        }
    }

    private void OnTrackDoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        if (!_ready || _player is null || _visibleTracks.Count == 0)
        {
            return;
        }
        var index = TrackList.SelectedIndex;
        if (index < 0)
        {
            return;
        }

        var paths = new List<string>(_visibleTracks.Count);
        foreach (var track in _visibleTracks)
        {
            if (!string.IsNullOrEmpty(track.Path))
            {
                paths.Add(track.Path);
            }
        }
        if (paths.Count == 0)
        {
            return;
        }

        try
        {
            _player.PlayQueue(paths, index);
            PlayPauseButton.Content = new FontIcon { Glyph = "\uE769" };
        }
        catch (Exception exception)
        {
            StatusText.Text = exception.Message;
        }
    }

    private void OnTrackChanged(string path)
    {
        if (_trackByPath.TryGetValue(path, out var track))
        {
            _current = track;
            CurrentTitle.Text = track.DisplayTitle;
            CurrentArtist.Text = track.DisplaySubtitle;
            CoverImage.Source = LoadCover(track.CoverFile);
            _smtc?.UpdateTrack(track);
        }
        else
        {
            _current = null;
            CurrentTitle.Text = Path.GetFileName(path);
            CurrentArtist.Text = string.Empty;
            CoverImage.Source = null;
        }
    }

    private static BitmapImage? LoadCover(string coverFile)
    {
        if (string.IsNullOrEmpty(coverFile) || !File.Exists(coverFile))
        {
            return null;
        }
        try
        {
            return new BitmapImage(new Uri(coverFile));
        }
        catch
        {
            return null;
        }
    }

    private void OnQueueFinished()
    {
        _current = null;
        PlayPauseButton.Content = new FontIcon { Glyph = "\uE768" };
        _smtc?.SetState(0);
        PositionSlider.Value = 0;
        PositionText.Text = "0:00";
    }

    private void OnTimerTick(DispatcherQueueTimer sender, object args)
    {
        if (!_ready || _player is null)
        {
            return;
        }

        var state = _player.State;
        PlayPauseButton.Content = new FontIcon
        {
            Glyph = state == PlayingState ? "\uE769" : "\uE768"
        };
        _smtc?.SetState(state);

        var (position, duration) = _player.Progress();
        if (duration <= 0)
        {
            return;
        }

        PositionSlider.Maximum = duration;
        _updatingSlider = true;
        PositionSlider.Value = Math.Clamp(position, 0, duration);
        _updatingSlider = false;
        PositionText.Text = FormatTime(position);
        DurationText.Text = FormatTime(duration);
        _smtc?.UpdateTimeline(position, duration);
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

    private void OnStopClicked(object sender, RoutedEventArgs e) => _player?.Stop();

    private void OnNextClicked(object sender, RoutedEventArgs e) => _player?.Next();

    private void OnPreviousClicked(object sender, RoutedEventArgs e) => _player?.Previous();

    private void OnPositionChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_updatingSlider || _player is null)
        {
            return;
        }
        _player.Seek((long)e.NewValue);
    }

    private void OnVolumeChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        _player?.SetVolume((int)e.NewValue);
    }

    private void OnModeChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_player is null || ModeCombo.SelectedIndex < 0)
        {
            return;
        }
        _player.SetRepeatMode(ModeCombo.SelectedIndex);
    }

    private void OnClosed(object sender, WindowEventArgs args)
    {
        _timer?.Stop();
        _smtc?.Dispose();
        _player?.Dispose();
        _library?.Dispose();
    }
}
