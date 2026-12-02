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

public sealed partial class MainWindow
{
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

    private void OnMiniClicked(object sender, RoutedEventArgs e) => _app.ToggleMiniPlayer();

    private void QueueSave()
    {
        _saveTimer.Stop();
        _saveTimer.Start();
    }

}