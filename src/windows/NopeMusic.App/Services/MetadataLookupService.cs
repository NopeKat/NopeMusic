using System;
using System.Collections.Generic;
using System.Net.Http;
using System.Text.Json;
using System.Threading;
using System.Threading.Tasks;
using NopeMusic.App.Models;

namespace NopeMusic.App.Services;

public sealed record MetadataCandidate(
    string Title, string Artist, string Album, int Year, int Score);

public static class MetadataLookupService
{
    private static readonly HttpClient Client = new()
    {
        Timeout = TimeSpan.FromSeconds(8)
    };

    public static async Task<IReadOnlyList<MetadataCandidate>> SearchAsync(
        TrackItem track, CancellationToken cancellationToken = default)
    {
        var title = string.IsNullOrWhiteSpace(track.Title)
            ? System.IO.Path.GetFileNameWithoutExtension(track.Path)
            : track.Title;
        var query = $"recording:\"{Escape(title)}\"";
        if (!string.IsNullOrWhiteSpace(track.Artist))
        {
            query += $" AND artist:\"{Escape(track.Artist)}\"";
        }

        var url = "https://musicbrainz.org/ws/2/recording?query=" +
                  Uri.EscapeDataString(query) + "&fmt=json&limit=5";
        using var request = new HttpRequestMessage(HttpMethod.Get, url);
        request.Headers.UserAgent.ParseAdd(
            "NopeMusic/0.1 (local music player)");
        using var response = await Client.SendAsync(
            request, HttpCompletionOption.ResponseHeadersRead, cancellationToken);
        response.EnsureSuccessStatusCode();

        await using var stream = await response.Content.ReadAsStreamAsync(
            cancellationToken);
        using var document = await JsonDocument.ParseAsync(
            stream, cancellationToken: cancellationToken);
        if (!document.RootElement.TryGetProperty("recordings",
                                                 out var recordings))
        {
            return Array.Empty<MetadataCandidate>();
        }

        var results = new List<MetadataCandidate>();
        foreach (var recording in recordings.EnumerateArray())
        {
            var score = recording.TryGetProperty("score", out var scoreElement) &&
                        scoreElement.TryGetInt32(out var value)
                ? value
                : 0;
            var recordingTitle = recording.TryGetProperty("title", out var titleElement)
                ? titleElement.GetString() ?? string.Empty
                : string.Empty;
            if (recordingTitle.Length == 0)
            {
                continue;
            }

            var artist = string.Empty;
            if (recording.TryGetProperty("artist-credit", out var credits))
            {
                foreach (var credit in credits.EnumerateArray())
                {
                    if (credit.TryGetProperty("name", out var nameElement))
                    {
                        artist = nameElement.GetString() ?? string.Empty;
                        break;
                    }
                }
            }

            var album = string.Empty;
            var year = 0;
            if (recording.TryGetProperty("releases", out var releases))
            {
                foreach (var release in releases.EnumerateArray())
                {
                    if (album.Length == 0 &&
                        release.TryGetProperty("title", out var albumElement))
                    {
                        album = albumElement.GetString() ?? string.Empty;
                    }
                    if (year == 0 &&
                        release.TryGetProperty("date", out var dateElement))
                    {
                        var date = dateElement.GetString() ?? string.Empty;
                        if (date.Length >= 4)
                        {
                            int.TryParse(date[..4], out year);
                        }
                    }
                    if (album.Length > 0 && year > 0)
                    {
                        break;
                    }
                }
            }

            results.Add(new MetadataCandidate(recordingTitle, artist, album,
                                              year, score));
        }
        return results;
    }

    private static string Escape(string value) =>
        value.Replace("\\", "\\\\").Replace("\"", "\\\"");
}
