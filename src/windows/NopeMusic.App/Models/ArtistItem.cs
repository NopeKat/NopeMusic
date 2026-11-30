using NopeMusic.App.Services;

namespace NopeMusic.App.Models;

public sealed class ArtistItem
{
    public ulong Id { get; init; }
    public string Name { get; init; } = string.Empty;
    public ulong TrackCount { get; init; }

    public string DisplayName =>
        string.IsNullOrWhiteSpace(Name)
            ? LocalizationService.Instance.T("unknown_artist")
            : Name;

    public string CountText =>
        LocalizationService.Instance.T("track_count", TrackCount);
}
