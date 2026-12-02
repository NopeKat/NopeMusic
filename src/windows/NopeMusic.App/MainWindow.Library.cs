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
    private async Task LoadViewsAsync()
    {
        if (_library is null)
        {
            return;
        }

        var generation = ++_loadGeneration;
        StatusText.Text = _localization.T("status_loading");
        var library = _library;

        // Tracks first: the list is what makes the shell usable, so filling it
        // must not wait for the album and artist aggregates.
        var tracksPhase = Stopwatch.StartNew();
        var tracks = await Task.Run(library.LoadAll);
        if (generation != _loadGeneration)
        {
            return;
        }

        _allTracks = tracks;
        if (_currentTrack is not null)
        {
            _currentTrack = FindTrack(_currentTrack.Path);
        }
        RefreshVisibleTracks();
        CountText.Text = _localization.T("track_count", _allTracks.Count);
        tracksPhase.Stop();
        _app.Log?.Info(
            $"shell: startup tracks ready tracks={_allTracks.Count} " +
            $"ms={App.StartupElapsedMs} phase_ms={tracksPhase.ElapsedMilliseconds}");

        // Albums and artists only feed their own views. Loading them after the
        // list is on screen keeps a large library off the first usable frame.
        var viewsPhase = Stopwatch.StartNew();
        var aggregates = await Task.Run(() => (
            Albums: library.LoadAlbums(),
            Artists: library.LoadArtists()));
        if (generation != _loadGeneration)
        {
            return;
        }

        _allAlbums = aggregates.Albums;
        _allArtists = aggregates.Artists;
        RebuildAggregateViews();
        viewsPhase.Stop();
        _app.Log?.Info(
            $"shell: startup views ready albums={_allAlbums.Count} " +
            $"artists={_allArtists.Count} ms={App.StartupElapsedMs} " +
            $"phase_ms={viewsPhase.ElapsedMilliseconds}");
    }

    private void RebuildAggregateViews()
    {
        _albums.Clear();
        foreach (var album in _allAlbums)
        {
            _albums.Add(album);
        }
        _artists.Clear();
        foreach (var artist in _allArtists)
        {
            _artists.Add(artist);
        }
    }

    private void RebuildCollectionViews()
    {
        RebuildAggregateViews();
        RefreshVisibleTracks();
    }

    private void RefreshVisibleTracks()
    {
        IEnumerable<TrackItem> query = _allTracks;

        if (!string.IsNullOrWhiteSpace(_searchText))
        {
            var term = _searchText.Trim();
            query = query.Where(track =>
                Contains(track.Title, term) ||
                Contains(track.Artist, term) ||
                Contains(track.Album, term));
        }

        // Smart lists are cheap because everything they need is already on the
        // track rows: no extra query, no second load pass.
        switch (_smartMode)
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
                    track.BitsPerSample >= 24 || track.SampleRate >= 96000);
                break;
            case 4:
                query = query.Where(track => IsLossless(track.Path));
                break;
        }

        if (_smartMode != 1)
        {
            query = ApplySort(query);
        }
        var selectedPath = (TrackList.SelectedItem as TrackItem)?.Path;

        // Swap the whole source in one assignment instead of adding rows one by
        // one: a 1万 track library spends about 0.1 s in CollectionChanged
        // notifications alone, and the list is rebuilt on every filter change
        // anyway. The capacity hint also avoids the growth copies.
        var visible = new List<TrackItem>(_allTracks.Count);
        foreach (var track in query)
        {
            visible.Add(track);
        }
        _visibleTracks = visible;
        TrackList.ItemsSource = visible;

        if (selectedPath is not null)
        {
            var selected = visible.FirstOrDefault(track =>
                string.Equals(track.Path, selectedPath, StringComparison.OrdinalIgnoreCase));
            if (selected is not null)
            {
                TrackList.SelectedItem = selected;
            }
        }
    }

    private static bool Contains(string value, string term) =>
        !string.IsNullOrEmpty(value) &&
        value.Contains(term, StringComparison.OrdinalIgnoreCase);

    // Codec names are not stored on the row, but the extension is enough for
    // the lossless bucket: mp3/ogg/aac/m4a are the lossy containers here.
    private static bool IsLossless(string path)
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

    private void OnSmartModeChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressUi)
        {
            return;
        }
        _smartMode = Math.Max(0, SmartCombo.SelectedIndex);
        RefreshVisibleTracks();
    }

    private void OnSortChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_suppressUi)
        {
            return;
        }
        _sortMode = Math.Clamp(SortCombo.SelectedIndex, 0, 3);
        RefreshVisibleTracks();
    }

    private IOrderedEnumerable<TrackItem> ApplySort(IEnumerable<TrackItem> query) =>
        _sortMode switch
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

    private void OnSearchTextChanged(AutoSuggestBox sender,
                                     AutoSuggestBoxTextChangedEventArgs args)
    {
        if (_suppressUi)
        {
            return;
        }
        _searchText = SearchBox.Text;
        if (string.IsNullOrEmpty(_searchText))
        {
            _searchTimer.Stop();
            RefreshVisibleTracks();
            return;
        }
        _searchTimer.Stop();
        _searchTimer.Start();
    }

}