using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using NopeMusic.App.Native;

namespace NopeMusic.App.Services;

public sealed class LyricLine
{
    public TimeSpan Time { get; init; } = TimeSpan.MinValue;
    public string Text { get; init; } = string.Empty;

    public bool IsSynced => Time >= TimeSpan.Zero;
}

public sealed class LyricsDocument
{
    public static LyricsDocument Empty { get; } = new();

    public IReadOnlyList<LyricLine> Lines { get; init; } = Array.Empty<LyricLine>();
    public bool HasLyrics => Lines.Count > 0;
    public bool IsSynced => Lines.Any(line => line.IsSynced);

    public int IndexAt(long positionMs)
    {
        if (Lines.Count == 0 || !IsSynced)
        {
            return -1;
        }
        var position = TimeSpan.FromMilliseconds(Math.Max(0, positionMs));
        var low = 0;
        var high = Lines.Count - 1;
        var result = -1;
        while (low <= high)
        {
            var middle = (low + high) / 2;
            if (Lines[middle].Time <= position)
            {
                result = middle;
                low = middle + 1;
            }
            else
            {
                high = middle - 1;
            }
        }
        return result;
    }
}

public static class LyricsService
{
    private static readonly Regex TimestampPattern = new(
        @"\[(\d{1,3}):(\d{1,2})(?:[.:](\d{1,3}))?\]",
        RegexOptions.Compiled);

    public static LyricsDocument Load(string audioPath)
    {
        if (string.IsNullOrWhiteSpace(audioPath))
        {
            return LyricsDocument.Empty;
        }

        var sidecar = Path.ChangeExtension(audioPath, ".lrc");
        if (File.Exists(sidecar))
        {
            try
            {
                var parsed = Parse(File.ReadAllText(sidecar, Encoding.UTF8));
                if (parsed.HasLyrics)
                {
                    return parsed;
                }
            }
            catch
            {
                // Fall through to embedded lyrics.
            }
        }

        var embedded = ReadEmbedded(audioPath);
        return string.IsNullOrWhiteSpace(embedded)
            ? LyricsDocument.Empty
            : Parse(embedded);
    }

    private static string ReadEmbedded(string audioPath)
    {
        try
        {
            var capacity = 64 * 1024u;
            var buffer = new byte[capacity];
            var status = NativeMethods.TrackLyrics(audioPath, buffer, capacity,
                                                   out var length);
            if (status != 0)
            {
                return string.Empty;
            }
            if (length >= capacity)
            {
                capacity = length + 1;
                buffer = new byte[capacity];
                status = NativeMethods.TrackLyrics(audioPath, buffer, capacity,
                                                   out length);
                if (status != 0)
                {
                    return string.Empty;
                }
            }
            var count = (int)Math.Min(length, capacity - 1);
            return Encoding.UTF8.GetString(buffer, 0, count).TrimEnd('\0');
        }
        catch
        {
            return string.Empty;
        }
    }

    private static LyricsDocument Parse(string text)
    {
        if (string.IsNullOrWhiteSpace(text))
        {
            return LyricsDocument.Empty;
        }

        var lines = new List<LyricLine>();
        foreach (var raw in text.Replace("\r\n", "\n").Replace('\r', '\n')
                     .Split('\n'))
        {
            var matches = TimestampPattern.Matches(raw);
            if (matches.Count == 0)
            {
                var plain = raw.Trim();
                if (plain.Length > 0)
                {
                    lines.Add(new LyricLine { Text = plain });
                }
                continue;
            }

            var body = raw[(matches[^1].Index + matches[^1].Length)..].Trim();
            if (body.Length == 0)
            {
                continue;
            }
            foreach (Match match in matches)
            {
                var minutes = int.Parse(match.Groups[1].Value);
                var seconds = int.Parse(match.Groups[2].Value);
                var fraction = match.Groups[3].Success
                    ? match.Groups[3].Value.PadRight(3, '0')[..3]
                    : "000";
                var time = TimeSpan.FromMinutes(minutes) +
                           TimeSpan.FromSeconds(seconds) +
                           TimeSpan.FromMilliseconds(int.Parse(fraction));
                lines.Add(new LyricLine { Time = time, Text = body });
            }
        }

        if (lines.Count == 0)
        {
            return LyricsDocument.Empty;
        }

        if (lines.Any(line => line.IsSynced))
        {
            lines = lines
                .Where(line => line.IsSynced)
                .OrderBy(line => line.Time)
                .ToList();
        }
        return new LyricsDocument { Lines = lines };
    }
}
