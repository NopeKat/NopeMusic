using System;
using System.IO;
using Microsoft.UI.Dispatching;
using NopeMusic.App.Models;
using Windows.Media;
using Windows.Media.Playback;
using Windows.Storage;
using Windows.Storage.Streams;

namespace NopeMusic.App.Services;

public sealed class SmtcService : IDisposable
{
    private readonly PlayerService _player;
    private readonly DispatcherQueue _dispatcher;
    private readonly SystemMediaTransportControls _smtc;

    public SmtcService(IntPtr windowHandle, PlayerService player,
                       DispatcherQueue dispatcher)
    {
        _player = player;
        _dispatcher = dispatcher;
        _smtc = SystemMediaTransportControlsInterop.GetForWindow(windowHandle);
        _smtc.IsEnabled = true;
        _smtc.IsPlayEnabled = true;
        _smtc.IsPauseEnabled = true;
        _smtc.IsStopEnabled = true;
        _smtc.IsNextEnabled = true;
        _smtc.IsPreviousEnabled = true;
        _smtc.DisplayUpdater.Type = MediaPlaybackType.Music;
        _smtc.ButtonPressed += OnButtonPressed;
        _smtc.PlaybackPositionChangeRequested += OnPositionRequested;
    }

    public void UpdateTrack(TrackItem track)
    {
        var properties = _smtc.DisplayUpdater.MusicProperties;
        properties.Title = track.DisplayTitle;
        properties.Artist = track.Artist;
        properties.AlbumTitle = track.Album;
        _smtc.DisplayUpdater.Thumbnail = null;
        _smtc.DisplayUpdater.Update();
        _ = LoadThumbnailAsync(track.CoverFile);
    }

    public void SetState(int state)
    {
        _smtc.PlaybackStatus = state switch
        {
            1 => MediaPlaybackStatus.Playing,
            2 => MediaPlaybackStatus.Paused,
            _ => MediaPlaybackStatus.Stopped
        };
    }

    public void UpdateTimeline(long positionMs, long durationMs)
    {
        if (durationMs <= 0)
        {
            return;
        }
        _smtc.UpdateTimelineProperties(new SystemMediaTransportControlsTimelineProperties
        {
            StartTime = TimeSpan.Zero,
            EndTime = TimeSpan.FromMilliseconds(durationMs),
            Position = TimeSpan.FromMilliseconds(
                Math.Clamp(positionMs, 0, durationMs))
        });
    }

    private async System.Threading.Tasks.Task LoadThumbnailAsync(string coverFile)
    {
        if (string.IsNullOrEmpty(coverFile) || !File.Exists(coverFile))
        {
            return;
        }
        try
        {
            var file = await StorageFile.GetFileFromPathAsync(coverFile);
            _dispatcher.TryEnqueue(() =>
            {
                try
                {
                    _smtc.DisplayUpdater.Thumbnail =
                        RandomAccessStreamReference.CreateFromFile(file);
                    _smtc.DisplayUpdater.Update();
                }
                catch
                {
                    // Thumbnail is optional; keep the metadata without it.
                }
            });
        }
        catch
        {
            // Ignore unreadable cover files.
        }
    }

    private void OnButtonPressed(SystemMediaTransportControls sender,
                                 SystemMediaTransportControlsButtonPressedEventArgs args)
    {
        switch (args.Button)
        {
            case SystemMediaTransportControlsButton.Play:
                _player.Play();
                break;
            case SystemMediaTransportControlsButton.Pause:
                _player.Pause();
                break;
            case SystemMediaTransportControlsButton.Stop:
                _player.Stop();
                break;
            case SystemMediaTransportControlsButton.Next:
                _player.Next();
                break;
            case SystemMediaTransportControlsButton.Previous:
                _player.Previous();
                break;
        }
    }

    private void OnPositionRequested(
        SystemMediaTransportControls sender,
        PlaybackPositionChangeRequestedEventArgs args)
    {
        _player.Seek((long)args.RequestedPlaybackPosition.TotalMilliseconds);
    }

    public void Dispose()
    {
        _smtc.ButtonPressed -= OnButtonPressed;
        _smtc.PlaybackPositionChangeRequested -= OnPositionRequested;
        _smtc.IsEnabled = false;
    }
}
