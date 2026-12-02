using System;
using System.IO;

namespace NopeMusic.App.Models;

/// <summary>
/// Predicates behind the library filters. Kept free of UI types so the same
/// rules can be asserted by <c>tools/shell-tests</c> without a window.
/// </summary>
internal static class TrackFilters
{
    public static bool Contains(string value, string term) =>
        !string.IsNullOrEmpty(value) &&
        value.Contains(term, StringComparison.OrdinalIgnoreCase);

    // Codec names are not stored on the row, but the extension is enough for
    // the lossless bucket: mp3/ogg/aac/m4a are the lossy containers here.
    public static bool IsLossless(string path)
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

    public static bool IsHighResolution(int bitsPerSample, int sampleRate) =>
        bitsPerSample >= 24 || sampleRate >= 96000;
}
