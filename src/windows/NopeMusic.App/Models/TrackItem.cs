using System;
using System.ComponentModel;
using System.Runtime.CompilerServices;
using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Media.Imaging;

namespace NopeMusic.App.Models;

public sealed class TrackItem : INotifyPropertyChanged, ITrackRow
{
    private bool _isPlaying;

    public ulong Id { get; init; }
    public string Title { get; init; } = string.Empty;
    public string Artist { get; init; } = string.Empty;
    public string Album { get; init; } = string.Empty;
    public string Path { get; init; } = string.Empty;
    public string CoverFile { get; init; } = string.Empty;
    public long DurationMs { get; init; }
    public int TrackNo { get; init; }
    public int DiscNo { get; init; }
    public int SampleRate { get; init; }
    public int BitsPerSample { get; init; }
    /// <summary>Bumped when a play starts; the smart lists read it back.</summary>
    public long PlayCount { get; set; }
    public long LastPlayedAt { get; init; }
    public long AddedAt { get; init; }

    public event PropertyChangedEventHandler? PropertyChanged;

    /// <summary>Drives the now playing marker in the list.</summary>
    public bool IsPlaying
    {
        get => _isPlaying;
        set
        {
            if (_isPlaying == value)
            {
                return;
            }
            _isPlaying = value;
            Raise();
            Raise(nameof(PlayingVisibility));
        }
    }

    public Visibility PlayingVisibility =>
        _isPlaying ? Visibility.Visible : Visibility.Collapsed;

    public BitmapImage? CoverSource => CoverImageCache.Get(CoverFile, thumbnail: true);

    public string DisplayTitle =>
        string.IsNullOrWhiteSpace(Title) ? System.IO.Path.GetFileName(Path) : Title;

    public string DisplaySubtitle
    {
        get
        {
            if (!string.IsNullOrWhiteSpace(Artist) && !string.IsNullOrWhiteSpace(Album))
            {
                return $"{Artist} · {Album}";
            }
            return string.IsNullOrWhiteSpace(Artist) ? Album : Artist;
        }
    }

    /// <summary>Disc and track number for album listings; empty when unknown.</summary>
    public string TrackNumberText
    {
        get
        {
            if (TrackNo <= 0)
            {
                return string.Empty;
            }
            return DiscNo > 0 ? $"{DiscNo}.{TrackNo:00}" : TrackNo.ToString();
        }
    }

    public string DurationText
    {
        get
        {
            if (DurationMs <= 0)
            {
                return string.Empty;
            }
            var span = TimeSpan.FromMilliseconds(DurationMs);
            return span.TotalHours >= 1
                ? span.ToString(@"h\:mm\:ss")
                : span.ToString(@"m\:ss");
        }
    }

    private void Raise([CallerMemberName] string? name = null) =>
        PropertyChanged?.Invoke(this, new PropertyChangedEventArgs(name));
}
