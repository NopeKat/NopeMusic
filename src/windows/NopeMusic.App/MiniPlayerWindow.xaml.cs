using System;
using Microsoft.UI.Dispatching;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Automation;
using Microsoft.UI.Xaml.Controls;
using Microsoft.UI.Xaml.Media.Imaging;
using NopeMusic.App.Models;
using NopeMusic.App.Services;
using Windows.Graphics;

namespace NopeMusic.App;

public sealed partial class MiniPlayerWindow : Window
{
    private const int PlayingState = 1;

    private readonly App _app;
    private readonly PlayerService _player;
    private readonly DispatcherQueueTimer _timer;
    private TrackItem? _current;
    private int _lastUiState = -1;

    public MiniPlayerWindow(App app)
    {
        InitializeComponent();
        _app = app;
        _player = app.Player!;
        Title = "NopeMusic";
        AppWindow.Resize(new SizeInt32(400, 180));

        _player.TrackChanged += OnTrackChanged;
        _player.QueueFinished += OnQueueFinished;
        LocalizationService.Instance.LanguageChanged += ApplyLanguage;

        _timer = DispatcherQueue.CreateTimer();
        _timer.Interval = TimeSpan.FromMilliseconds(500);
        _timer.Tick += OnTick;
        _timer.Start();

        Closed += OnClosed;
        ApplyLanguage();
        UpdateTrack(_app.Main?.CurrentTrack);
    }

    private void OnTrackChanged(string path)
    {
        UpdateTrack(_app.Main?.FindTrack(path));
    }

    private void OnQueueFinished()
    {
        UpdateTrack(null);
        PlayPauseButton.Content = new FontIcon { Glyph = "\uE768" };
        PositionText.Text = string.Empty;
    }

    private void UpdateTrack(TrackItem? track)
    {
        _current = track;
        if (track is null)
        {
            TitleText.Text = LocalizationService.Instance.T("not_playing");
            ArtistText.Text = string.Empty;
            CoverImage.Source = null;
            PositionText.Text = string.Empty;
            return;
        }

        TitleText.Text = track.DisplayTitle;
        ArtistText.Text = track.DisplaySubtitle;
        CoverImage.Source = CoverImageCache.Get(track.CoverFile);
    }

    private void OnTick(DispatcherQueueTimer sender, object args)
    {
        var state = _player.State;
        if (state != _lastUiState)
        {
            _lastUiState = state;
            PlayPauseButton.Content = new FontIcon
            {
                Glyph = state == PlayingState ? "\uE769" : "\uE768"
            };
        }

        if (state != PlayingState)
        {
            return;
        }

        var (position, duration) = _player.Progress();
        if (duration <= 0)
        {
            PositionText.Text = string.Empty;
            return;
        }
        PositionText.Text = $"{Format(position)} / {Format(duration)}";
    }

    private static string Format(long milliseconds)
    {
        var span = TimeSpan.FromMilliseconds(Math.Max(0, milliseconds));
        return span.TotalHours >= 1
            ? span.ToString(@"h\:mm\:ss")
            : span.ToString(@"m\:ss");
    }

    public void ApplyLanguage()
    {
        var localization = LocalizationService.Instance;
        ToolTipService.SetToolTip(PreviousButton, localization.T("previous_track"));
        ToolTipService.SetToolTip(PlayPauseButton, localization.T("play_pause"));
        ToolTipService.SetToolTip(NextButton, localization.T("next_track"));
        ToolTipService.SetToolTip(ShowMainButton, localization.T("show_main"));
        AutomationProperties.SetName(PreviousButton, localization.T("previous_track"));
        AutomationProperties.SetName(PlayPauseButton, localization.T("play_pause"));
        AutomationProperties.SetName(NextButton, localization.T("next_track"));
        AutomationProperties.SetName(ShowMainButton, localization.T("show_main"));
        if (_current is null)
        {
            TitleText.Text = localization.T("not_playing");
            ArtistText.Text = string.Empty;
        }
    }

    private void OnPreviousClicked(object sender, RoutedEventArgs e) => _player.Previous();

    private void OnPlayPauseClicked(object sender, RoutedEventArgs e)
    {
        if (_player.State == PlayingState)
        {
            _player.Pause();
        }
        else
        {
            _player.Play();
        }
    }

    private void OnNextClicked(object sender, RoutedEventArgs e) => _player.Next();

    private void OnShowMainClicked(object sender, RoutedEventArgs e) => _app.ShowMainWindow();

    private void OnClosed(object sender, WindowEventArgs args)
    {
        _timer.Stop();
        _player.TrackChanged -= OnTrackChanged;
        _player.QueueFinished -= OnQueueFinished;
        LocalizationService.Instance.LanguageChanged -= ApplyLanguage;
        _app.NotifyMiniClosed(this);
    }
}
