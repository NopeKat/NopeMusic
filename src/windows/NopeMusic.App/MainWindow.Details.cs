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
    // ---- Album and artist details ---------------------------------------

    // The detail replaces the grid instead of filtering the tracks page: the
    // album order (disc, then track number) is the point of the view.
    private void OnAlbumItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is not AlbumItem album)
        {
            return;
        }

        var tracks = _allTracks
            .Where(track =>
                string.Equals(track.Album, album.Name,
                              StringComparison.OrdinalIgnoreCase) &&
                string.Equals(track.Artist, album.AlbumArtist,
                              StringComparison.OrdinalIgnoreCase))
            .OrderBy(track => track.DiscNo)
            .ThenBy(track => track.TrackNo)
            .ThenBy(track => track.DisplayTitle,
                    StringComparer.CurrentCultureIgnoreCase)
            .ToList();
        _albumDetailTracks = tracks;

        AlbumDetailTitle.Text = album.Name;
        AlbumDetailSubtitle.Text = string.IsNullOrWhiteSpace(album.AlbumArtist)
            ? _localization.T("unknown_artist")
            : album.AlbumArtist;
        AlbumDetailCount.Text = album.Year > 0
            ? _localization.T("album_summary", tracks.Count, album.Year)
            : _localization.T("track_count", tracks.Count);
        AlbumDetailCover.Source = CoverImageCache.Get(album.CoverFile);
        AlbumTrackList.ItemsSource = tracks;
        AlbumPlayAllButton.IsEnabled = tracks.Count > 0;
        AlbumEnqueueButton.IsEnabled = tracks.Count > 0;

        AlbumGrid.Visibility = Visibility.Collapsed;
        AlbumDetailPanel.Visibility = Visibility.Visible;
    }

    private void OnAlbumBackClicked(object sender, RoutedEventArgs e)
    {
        AlbumDetailPanel.Visibility = Visibility.Collapsed;
        AlbumGrid.Visibility = Visibility.Visible;
        _albumDetailTracks = Array.Empty<TrackItem>();
    }

    private void OnArtistItemClick(object sender, ItemClickEventArgs e)
    {
        if (e.ClickedItem is not ArtistItem artist)
        {
            return;
        }

        var tracks = _allTracks
            .Where(track => string.Equals(track.Artist, artist.Name,
                                          StringComparison.OrdinalIgnoreCase))
            .OrderBy(track => track.Album,
                     StringComparer.CurrentCultureIgnoreCase)
            .ThenBy(track => track.DiscNo)
            .ThenBy(track => track.TrackNo)
            .ToList();
        _artistDetailTracks = tracks;
        var albums = tracks
            .Select(track => track.Album)
            .Distinct(StringComparer.CurrentCultureIgnoreCase)
            .Count();

        ArtistDetailTitle.Text = artist.Name;
        ArtistDetailCount.Text = _localization.T("artist_summary", tracks.Count,
                                                 albums);
        ArtistTrackList.ItemsSource = tracks;
        ArtistPlayAllButton.IsEnabled = tracks.Count > 0;
        ArtistEnqueueButton.IsEnabled = tracks.Count > 0;

        ArtistList.Visibility = Visibility.Collapsed;
        ArtistDetailPanel.Visibility = Visibility.Visible;
    }

    private void OnArtistBackClicked(object sender, RoutedEventArgs e)
    {
        ArtistDetailPanel.Visibility = Visibility.Collapsed;
        ArtistList.Visibility = Visibility.Visible;
        _artistDetailTracks = Array.Empty<TrackItem>();
    }

    private void OnAlbumPlayAllClicked(object sender, RoutedEventArgs e) =>
        PlayTracks(_albumDetailTracks);

    private void OnAlbumEnqueueClicked(object sender, RoutedEventArgs e) =>
        EnqueueTracks(_albumDetailTracks, playNext: false);

    private void OnArtistPlayAllClicked(object sender, RoutedEventArgs e) =>
        PlayTracks(_artistDetailTracks);

    private void OnArtistEnqueueClicked(object sender, RoutedEventArgs e) =>
        EnqueueTracks(_artistDetailTracks, playNext: false);

    private void OnDetailTrackDoubleTapped(object sender, DoubleTappedRoutedEventArgs e)
    {
        if (sender is not ListView list || list.SelectedItem is not TrackItem track)
        {
            return;
        }
        if (list.ItemsSource is not IEnumerable<TrackItem> source)
        {
            return;
        }
        var tracks = source.ToList();
        var index = tracks.IndexOf(track);
        if (index >= 0)
        {
            PlayTracksFrom(tracks, index);
        }
    }

    // Enter plays the selection and Delete removes it, matching the main list,
    // so the detail view does not need its own context menu.
    private void OnDetailTrackListKeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (sender is not ListView list)
        {
            return;
        }
        if (e.Key == Windows.System.VirtualKey.Enter)
        {
            e.Handled = true;
            if (list.SelectedItem is TrackItem track &&
                list.ItemsSource is IEnumerable<TrackItem> source)
            {
                var tracks = source.ToList();
                var index = tracks.IndexOf(track);
                if (index >= 0)
                {
                    PlayTracksFrom(tracks, index);
                }
            }
        }
        else if (e.Key == Windows.System.VirtualKey.Delete)
        {
            e.Handled = true;
            var removed = new List<TrackItem>();
            foreach (var item in list.SelectedItems)
            {
                if (item is TrackItem track)
                {
                    removed.Add(track);
                }
            }
            if (removed.Count == 0 && list.SelectedItem is TrackItem single)
            {
                removed.Add(single);
            }
            RemoveTracks(removed);
        }
    }

}