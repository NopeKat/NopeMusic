using System;
using System.IO;

namespace NopeMusic.App.Models;

public sealed class TrackItem
{
    public ulong Id { get; init; }
    public string Title { get; init; } = string.Empty;
    public string Artist { get; init; } = string.Empty;
    public string Album { get; init; } = string.Empty;
    public string Path { get; init; } = string.Empty;
    public string CoverFile { get; init; } = string.Empty;
    public long DurationMs { get; init; }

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
}
