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
    private async void OnLookupMetadataClicked(object sender, RoutedEventArgs e)
    {
        if (_library is null)
        {
            return;
        }
        var track = SelectedTracks().FirstOrDefault();
        if (track is null)
        {
            return;
        }

        try
        {
            StatusText.Text = _localization.T("lookup_metadata");
            var candidates = await MetadataLookupService.SearchAsync(track);
            if (candidates.Count == 0)
            {
                StatusText.Text = _localization.T("metadata_no_match");
                return;
            }
            var best = candidates
                .OrderByDescending(candidate => candidate.Score)
                .First();
            var panel = new StackPanel { Spacing = 6 };
            panel.Children.Add(new TextBlock
            {
                Text = best.Title,
                Style = (Style)Application.Current.Resources[
                    "BodyStrongTextBlockStyle"],
                TextWrapping = TextWrapping.Wrap
            });
            panel.Children.Add(new TextBlock
            {
                Text = string.Join(" · ", new[]
                {
                    best.Artist,
                    best.Album,
                    best.Year > 0 ? best.Year.ToString() : string.Empty
                }.Where(value => !string.IsNullOrWhiteSpace(value))),
                TextWrapping = TextWrapping.Wrap
            });
            panel.Children.Add(new TextBlock
            {
                Text = _localization.T("metadata_source"),
                Style = (Style)Application.Current.Resources[
                    "CaptionTextBlockStyle"]
            });

            var dialog = new ContentDialog
            {
                XamlRoot = RootGrid.XamlRoot,
                Title = _localization.T("metadata_lookup_title"),
                Content = panel,
                PrimaryButtonText = _localization.T("metadata_apply"),
                CloseButtonText = _localization.T("metadata_cancel"),
                DefaultButton = ContentDialogButton.Primary
            };
            if (await dialog.ShowAsync() != ContentDialogResult.Primary)
            {
                return;
            }

            _library.UpdateTrackMetadata(track.Id, best.Title, best.Artist,
                                         best.Album, best.Year);
            ReplaceTrackMetadata(track, best);
            RefreshVisibleTracks();
            await LoadViewsAsync();
            StatusText.Text = _localization.T("metadata_applied", best.Title);
        }
        catch (Exception exception)
        {
            StatusText.Text = _localization.T("metadata_lookup_failed",
                                              exception.Message);
            _app.Log?.Error("shell: metadata lookup failed: " + exception.Message);
        }
    }

    private void ReplaceTrackMetadata(TrackItem track, MetadataCandidate candidate)
    {
        var index = _allTracks.IndexOf(track);
        if (index < 0)
        {
            return;
        }
        var updated = new TrackItem
        {
            Id = track.Id,
            Title = candidate.Title,
            Artist = candidate.Artist,
            Album = candidate.Album,
            Path = track.Path,
            CoverFile = track.CoverFile,
            DurationMs = track.DurationMs,
            TrackNo = track.TrackNo,
            DiscNo = track.DiscNo,
            SampleRate = track.SampleRate,
            BitsPerSample = track.BitsPerSample,
            PlayCount = track.PlayCount,
            LastPlayedAt = track.LastPlayedAt,
            AddedAt = track.AddedAt
        };
        _allTracks[index] = updated;
        if (ReferenceEquals(_currentTrack, track))
        {
            _currentTrack = updated;
            CurrentTitle.Text = updated.DisplayTitle;
            CurrentArtist.Text = updated.DisplaySubtitle;
        }
    }

    private void OnRevealSelectedClicked(object sender, RoutedEventArgs e)
    {
        var track = SelectedTracks().FirstOrDefault();
        if (track is null || string.IsNullOrEmpty(track.Path))
        {
            return;
        }
        try
        {
            Process.Start(new ProcessStartInfo("explorer.exe",
                                               $"/select,\"{track.Path}\"")
            {
                UseShellExecute = true
            });
        }
        catch (Exception exception)
        {
            _app.Log?.Error("shell: reveal failed: " + exception.Message);
        }
    }

    // Multiple selection copies one path per line so the result can be pasted
    // straight into a terminal or a playlist file.
    private void OnCopyPathClicked(object sender, RoutedEventArgs e)
    {
        var paths = SelectedTracks()
            .Select(track => track.Path)
            .Where(path => !string.IsNullOrEmpty(path))
            .ToList();
        if (paths.Count == 0)
        {
            return;
        }
        var package = new DataPackage();
        package.SetText(string.Join(Environment.NewLine, paths));
        Clipboard.SetContent(package);
        StatusText.Text = _localization.T("status_copied", paths.Count);
    }

    private async void OnPropertiesClicked(object sender, RoutedEventArgs e)
    {
        var track = SelectedTracks().FirstOrDefault();
        if (track is null || string.IsNullOrEmpty(track.Path))
        {
            return;
        }
        var details = _library?.ReadStreamInfo(track.Path);
        if (details is null)
        {
            StatusText.Text = _localization.T("info_unavailable");
            return;
        }

        var grid = new Grid
        {
            ColumnSpacing = 16,
            RowSpacing = 6,
            MinWidth = 320
        };
        grid.ColumnDefinitions.Add(new ColumnDefinition
        {
            Width = GridLength.Auto
        });
        grid.ColumnDefinitions.Add(new ColumnDefinition
        {
            Width = new GridLength(1, GridUnitType.Star)
        });
        foreach (var (label, value) in StreamRows(track, details))
        {
            grid.RowDefinitions.Add(new RowDefinition { Height = GridLength.Auto });
            var row = grid.RowDefinitions.Count - 1;
            var header = new TextBlock
            {
                Text = label,
                Style = (Style)Application.Current.Resources["CaptionTextBlockStyle"],
                Foreground = (Brush)Application.Current.Resources[
                    "TextFillColorSecondaryBrush"]
            };
            Grid.SetRow(header, row);
            grid.Children.Add(header);
            var body = new TextBlock
            {
                Text = value,
                TextWrapping = TextWrapping.Wrap
            };
            Grid.SetRow(body, row);
            Grid.SetColumn(body, 1);
            grid.Children.Add(body);
        }

        var dialog = new ContentDialog
        {
            XamlRoot = RootGrid.XamlRoot,
            Title = _localization.T("properties_title"),
            Content = grid,
            CloseButtonText = _localization.T("close"),
            DefaultButton = ContentDialogButton.Close
        };
        await dialog.ShowAsync();
    }

    private IEnumerable<(string Label, string Value)> StreamRows(
        TrackItem track, TrackStreamDetails details)
    {
        var unknown = _localization.T("info_unknown");
        if (!string.IsNullOrWhiteSpace(details.Container))
        {
            yield return (_localization.T("info_container"), details.Container);
        }
        if (!string.IsNullOrWhiteSpace(details.Codec))
        {
            yield return (_localization.T("info_codec"),
                          details.Codec.ToUpperInvariant());
        }
        if (details.SampleRate > 0)
        {
            var kilo = details.SampleRate / 1000.0;
            yield return (_localization.T("info_sample_rate"),
                          $"{kilo:0.#} kHz");
        }
        if (details.ChannelCount > 0)
        {
            var channels = details.ChannelCount switch
            {
                1 => _localization.T("channels_mono"),
                2 => _localization.T("channels_stereo"),
                var count => _localization.T("channels_count", count)
            };
            yield return (_localization.T("info_channels"), channels);
        }
        if (details.BitsPerSample > 0)
        {
            yield return (_localization.T("info_bit_depth"),
                          $"{details.BitsPerSample} bit");
        }
        if (details.BitRate > 0)
        {
            yield return (_localization.T("info_bit_rate"),
                          $"{details.BitRate / 1000} kbps");
        }
        var duration = details.DurationMs > 0 ? details.DurationMs : track.DurationMs;
        yield return (_localization.T("info_duration"),
                      duration > 0 ? FormatTime(duration) : unknown);
        yield return (_localization.T("info_file_size"),
                      details.FileSize > 0 ? FormatSize(details.FileSize) : unknown);
        yield return (_localization.T("info_path"), track.Path);
    }

    private static string FormatSize(long bytes)
    {
        string[] units = { "B", "KB", "MB", "GB" };
        var size = (double)bytes;
        var unit = 0;
        while (size >= 1024 && unit < units.Length - 1)
        {
            size /= 1024;
            ++unit;
        }
        return unit == 0 ? $"{bytes} B" : $"{size:0.0} {units[unit]}";
    }

    private void OnRemoveSelectedClicked(object sender, RoutedEventArgs e) =>
        RemoveTracks(SelectedTracks());

    private void OnTrackListKeyDown(object sender, KeyRoutedEventArgs e)
    {
        if (e.Key == Windows.System.VirtualKey.Enter)
        {
            e.Handled = true;
            PlayTracks(SelectedTracks());
        }
        else if (e.Key == Windows.System.VirtualKey.Delete)
        {
            e.Handled = true;
            RemoveTracks(SelectedTracks());
        }
    }

    private void RemoveTracks(IReadOnlyList<TrackItem> tracks)
    {
        if (_library is null || tracks.Count == 0)
        {
            return;
        }
        var removed = 0;
        foreach (var track in tracks)
        {
            try
            {
                _library.RemoveTrack(track.Id);
                ++removed;
            }
            catch (Exception exception)
            {
                StatusText.Text = _localization.T("status_remove_failed",
                                                  exception.Message);
                _app.Log?.Error("shell: remove failed: " + exception.Message);
                break;
            }
        }
        if (removed > 0)
        {
            StatusText.Text = _localization.T("status_removed", removed);
            _ = LoadViewsAsync();
        }
    }

    private bool IsTextBoxFocused() =>
        FocusManager.GetFocusedElement(RootGrid.XamlRoot) is TextBox;

    private void OnPlayPauseShortcut(KeyboardAccelerator sender,
                                     KeyboardAcceleratorInvokedEventArgs args)
    {
        args.Handled = true;
        _app.TogglePlayPause();
    }

    private void OnPreviousShortcut(KeyboardAccelerator sender,
                                    KeyboardAcceleratorInvokedEventArgs args)
    {
        if (IsTextBoxFocused())
        {
            args.Handled = false;
            return;
        }
        args.Handled = true;
        _player?.Previous();
    }

    private void OnNextShortcut(KeyboardAccelerator sender,
                                KeyboardAcceleratorInvokedEventArgs args)
    {
        if (IsTextBoxFocused())
        {
            args.Handled = false;
            return;
        }
        args.Handled = true;
        _player?.Next();
    }

    private void OnVolumeUpShortcut(KeyboardAccelerator sender,
                                    KeyboardAcceleratorInvokedEventArgs args)
    {
        if (IsTextBoxFocused())
        {
            args.Handled = false;
            return;
        }
        args.Handled = true;
        VolumeSlider.Value = Math.Min(100, VolumeSlider.Value + 5);
    }

    private void OnVolumeDownShortcut(KeyboardAccelerator sender,
                                      KeyboardAcceleratorInvokedEventArgs args)
    {
        if (IsTextBoxFocused())
        {
            args.Handled = false;
            return;
        }
        args.Handled = true;
        VolumeSlider.Value = Math.Max(0, VolumeSlider.Value - 5);
    }

    private void OnFocusSearchShortcut(KeyboardAccelerator sender,
                                       KeyboardAcceleratorInvokedEventArgs args)
    {
        args.Handled = true;
        MainPivot.SelectedIndex = 0;
        SearchBox.Focus(FocusState.Programmatic);
    }

    private void OnMiniShortcut(KeyboardAccelerator sender,
                                KeyboardAcceleratorInvokedEventArgs args)
    {
        args.Handled = true;
        _app.ToggleMiniPlayer();
    }

    private void OnDragOver(object sender, DragEventArgs e)
    {
        if (e.DataView.Contains(StandardDataFormats.StorageItems))
        {
            e.AcceptedOperation = DataPackageOperation.Copy;
        }
    }

    private async void OnDrop(object sender, DragEventArgs e)
    {
        if (!e.DataView.Contains(StandardDataFormats.StorageItems))
        {
            return;
        }

        var deferral = e.GetDeferral();
        try
        {
            var items = await e.DataView.GetStorageItemsAsync();
            var folders = new List<string>();
            var files = new List<string>();
            foreach (var item in items)
            {
                var path = item.Path;
                if (string.IsNullOrEmpty(path))
                {
                    continue;
                }
                if (item is StorageFolder)
                {
                    folders.Add(path);
                }
                else if (item is StorageFile)
                {
                    files.Add(path);
                }
            }

            if (files.Count > 0 && _player is not null)
            {
                files.Sort(StringComparer.OrdinalIgnoreCase);
                if (_player.HasQueue)
                {
                    _player.AppendQueue(files);
                    _queuePaths.AddRange(files);
                    UpdateNextTrack();
                    ScheduleQueueSave();
                    StatusText.Text = _localization.T("status_queued", files.Count);
                }
                else
                {
                    _player.PlayQueue(files, 0);
                    SetQueueState(files, 0);
                }
            }
            foreach (var folder in folders)
            {
                await ScanRootAsync(folder, silent: false);
            }
        }
        finally
        {
            deferral.Complete();
        }
    }

}