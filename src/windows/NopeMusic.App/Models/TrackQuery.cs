using System;
using System.Collections.Generic;
using System.Linq;

namespace NopeMusic.App.Models;

/// <summary>
/// Turns the loaded rows into the list the tracks page shows: search first,
/// then the smart-list rule, then the sort order.
/// </summary>
internal static class TrackQuery
{
    public static List<T> Filter<T>(
        IReadOnlyList<T> tracks, string searchText, int smartMode, int sortMode)
        where T : ITrackRow
    {
        IEnumerable<T> query = tracks;

        if (!string.IsNullOrWhiteSpace(searchText))
        {
            var term = searchText.Trim();
            query = query.Where(track =>
                TrackFilters.Contains(track.Title, term) ||
                TrackFilters.Contains(track.Artist, term) ||
                TrackFilters.Contains(track.Album, term));
        }

        // Smart lists are cheap because everything they need is already on the
        // track rows: no extra query, no second load pass.
        switch (smartMode)
        {
            case 1:
                query = query.OrderByDescending(track => track.AddedAt)
                             .ThenByDescending(track => track.Id)
                             .Take(200);
                break;
            case 2:
                query = query.Where(track => track.PlayCount == 0);
                break;
            case 3:
                query = query.Where(track =>
                    TrackFilters.IsHighResolution(track.BitsPerSample,
                                                  track.SampleRate));
                break;
            case 4:
                query = query.Where(track => TrackFilters.IsLossless(track.Path));
                break;
        }

        if (smartMode != 1)
        {
            query = ApplySort(query, sortMode);
        }

        // Sized for the whole library: the list is rebuilt on every filter
        // change, so the capacity hint just avoids the growth copies.
        var visible = new List<T>(tracks.Count);
        foreach (var track in query)
        {
            visible.Add(track);
        }
        return visible;
    }

    private static IOrderedEnumerable<T> ApplySort<T>(
        IEnumerable<T> query, int sortMode) where T : ITrackRow =>
        sortMode switch
        {
            1 => query.OrderBy(track => track.Artist,
                               StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.Album,
                              StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.DisplayTitle,
                              StringComparer.CurrentCultureIgnoreCase),
            2 => query.OrderBy(track => track.Album,
                               StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.Artist,
                              StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.DisplayTitle,
                              StringComparer.CurrentCultureIgnoreCase),
            3 => query.OrderBy(track => track.DurationMs)
                      .ThenBy(track => track.DisplayTitle,
                              StringComparer.CurrentCultureIgnoreCase),
            _ => query.OrderBy(track => track.DisplayTitle,
                               StringComparer.CurrentCultureIgnoreCase)
                      .ThenBy(track => track.Artist,
                              StringComparer.CurrentCultureIgnoreCase)
        };
}
