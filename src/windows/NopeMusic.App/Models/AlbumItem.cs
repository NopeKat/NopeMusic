using Microsoft.UI.Xaml.Media.Imaging;
using NopeMusic.App.Services;

namespace NopeMusic.App.Models;

public sealed class AlbumItem
{
    public ulong Id { get; init; }
    public string Name { get; init; } = string.Empty;
    public string AlbumArtist { get; init; } = string.Empty;
    public string CoverFile { get; init; } = string.Empty;
    public ulong TrackCount { get; init; }
    public long Year { get; init; }

    public BitmapImage? CoverSource => CoverImageCache.Get(CoverFile, thumbnail: true);

    public string DisplayArtist =>
        string.IsNullOrWhiteSpace(AlbumArtist)
            ? LocalizationService.Instance.T("unknown_artist")
            : AlbumArtist;

    public string CountText =>
        LocalizationService.Instance.T("track_count", TrackCount);
}
