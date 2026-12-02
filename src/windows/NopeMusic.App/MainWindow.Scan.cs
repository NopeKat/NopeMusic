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
    private async void OnScanClicked(object sender, RoutedEventArgs e)
    {
        if (!_ready)
        {
            return;
        }

        var picker = new FolderPicker();
        picker.FileTypeFilter.Add("*");
        WinRT.Interop.InitializeWithWindow.Initialize(
            picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
        var folder = await picker.PickSingleFolderAsync();
        if (folder is null)
        {
            return;
        }
        AddScanRoot(folder.Path);
        await ScanRootAsync(folder.Path, silent: false);
    }

    // Roots that still exist on disk; a removed or unavailable folder stays in
    // the settings list but never blocks startup.
    private List<string> ExistingScanRoots() =>
        _settings.Current.ScanRoots
            .Where(root => !string.IsNullOrEmpty(root) && Directory.Exists(root))
            .ToList();

    private void AddScanRoot(string path)
    {
        if (string.IsNullOrWhiteSpace(path))
        {
            return;
        }
        var roots = _settings.Current.ScanRoots;
        if (roots.Any(root => string.Equals(root, path,
                                            StringComparison.OrdinalIgnoreCase)))
        {
            return;
        }
        roots.Add(path);
        _settings.Current.LastScanRoot = path;
        _settings.Save(_settings.Current);
        RebuildScanRootsPanel();
        _monitor.SetRoots(ExistingScanRoots());
    }

    private void RemoveScanRoot(string path)
    {
        _settings.Current.ScanRoots.RemoveAll(root =>
            string.Equals(root, path, StringComparison.OrdinalIgnoreCase));
        _settings.Current.LastScanRoot = string.Empty;
        _settings.Save(_settings.Current);
        RebuildScanRootsPanel();
        _monitor.SetRoots(ExistingScanRoots());
    }

    private void ApplyScanExcludes()
    {
        if (_library is null)
        {
            return;
        }
        try
        {
            _library.SetScanExcludes(_settings.Current.ScanExcludes);
        }
        catch (Exception exception)
        {
            _app.Log?.Error("shell: set scan excludes failed: " + exception.Message);
        }
    }

    // One row per configured root: the path on the left, a remove button on the
    // right. The list is small by design, so the rows are built directly rather
    // than through a bound template.
    private void RebuildScanRootsPanel()
    {
        ScanRootsPanel.Children.Clear();
        if (_settings.Current.ScanRoots.Count == 0)
        {
            ScanRootsPanel.Children.Add(new TextBlock
            {
                Text = _localization.T("scan_none"),
                Style = (Style)Application.Current.Resources[
                    "CaptionTextBlockStyle"]
            });
            return;
        }

        foreach (var root in _settings.Current.ScanRoots)
        {
            var row = new Grid { ColumnSpacing = 8 };
            row.ColumnDefinitions.Add(new ColumnDefinition
            {
                Width = new GridLength(1, GridUnitType.Star)
            });
            row.ColumnDefinitions.Add(new ColumnDefinition
            {
                Width = GridLength.Auto
            });

            var label = new TextBlock
            {
                Text = root,
                Style = (Style)Application.Current.Resources[
                    "CaptionTextBlockStyle"],
                TextTrimming = TextTrimming.CharacterEllipsis,
                VerticalAlignment = VerticalAlignment.Center
            };
            var remove = new Button
            {
                Content = _localization.T("remove"),
                Padding = new Thickness(8, 2, 8, 2)
            };
            var captured = root;
            remove.Click += (_, _) => RemoveScanRoot(captured);
            Grid.SetColumn(remove, 1);

            row.Children.Add(label);
            row.Children.Add(remove);
            ScanRootsPanel.Children.Add(row);
        }
    }

    private async void OnAddScanRootClicked(object sender, RoutedEventArgs e)
    {
        var picker = new FolderPicker();
        picker.FileTypeFilter.Add("*");
        WinRT.Interop.InitializeWithWindow.Initialize(
            picker, WinRT.Interop.WindowNative.GetWindowHandle(this));
        var folder = await picker.PickSingleFolderAsync();
        if (folder is null)
        {
            return;
        }
        AddScanRoot(folder.Path);
    }

    // Rewrites the exclusion list on every edit; the core only reads it when a
    // scan starts, so no rescan is triggered here.
    private void OnScanExcludesChanged(object sender, TextChangedEventArgs e)
    {
        if (_uiSuppress.IsSuppressed)
        {
            return;
        }
        var patterns = ScanExcludesBox.Text
            .Split(new[] { "\r\n", "\n" }, StringSplitOptions.RemoveEmptyEntries)
            .Select(line => line.Trim())
            .Where(line => line.Length > 0)
            .ToList();
        if (patterns.SequenceEqual(_settings.Current.ScanExcludes))
        {
            return;
        }
        _settings.Current.ScanExcludes = patterns;
        ApplyScanExcludes();
        QueueSave();
    }

    private void OnScanMenuOpening(object sender, object e)
    {
        ScanMenu.Items.Clear();
        var add = new MenuFlyoutItem
        {
            Text = _localization.T("scan_add_folder")
        };
        add.Click += OnScanClicked;
        ScanMenu.Items.Add(add);

        var roots = ExistingScanRoots();
        if (roots.Count == 0)
        {
            return;
        }
        var all = new MenuFlyoutItem
        {
            Text = _localization.T("scan_rescan_all", roots.Count)
        };
        all.Click += async (_, _) => await ScanAllAsync(silent: false);
        ScanMenu.Items.Add(all);
        ScanMenu.Items.Add(new MenuFlyoutSeparator());
        foreach (var root in roots)
        {
            var item = new MenuFlyoutItem
            {
                Text = _localization.T("scan_rescan_root", root)
            };
            var captured = root;
            item.Click += async (_, _) => await ScanRootAsync(captured, silent: false);
            ScanMenu.Items.Add(item);
        }
    }

    private async Task<ScanResult?> ScanRootAsync(string root, bool silent)
    {
        if (_library is null)
        {
            return null;
        }
        if (_scanning)
        {
            _pendingRescan = true;
            return null;
        }

        _scanning = true;
        _scanVisible = !silent;
        _monitor.Pause();
        if (!silent)
        {
            ScanButton.IsEnabled = false;
            StatusText.Text = _localization.T("status_scanning");
            _scanTotal = await CountAudioFilesAsync(root);
            ScanProgress.IsIndeterminate = _scanTotal <= 0;
            ScanProgress.Maximum = Math.Max(1, _scanTotal);
            ScanProgress.Value = 0;
            ScanProgress.Visibility = Visibility.Visible;
            CancelScanButton.Visibility = Visibility.Visible;
            UpdateInfoBar();
        }

        try
        {
            var result = await _library.ScanAsync(root);
            _settings.Current.LastScanRoot = root;
            _settings.Save(_settings.Current);
            _monitor.SetRoots(ExistingScanRoots());
            await LoadViewsAsync();
            StatusText.Text = _localization.T(
                "status_scan_done", result.Added, result.Updated,
                result.Skipped, result.Missing);
            _app.Log?.Info(
                $"shell: scan done root={root} added={result.Added} updated={result.Updated} skipped={result.Skipped} missing={result.Missing}");
            return result;
        }
        catch (OperationCanceledException)
        {
            StatusText.Text = _localization.T("status_scan_cancelled");
            _app.Log?.Info("shell: scan cancelled by user");
            return null;
        }
        catch (Exception exception)
        {
            StatusText.Text = _localization.T("status_scan_failed", exception.Message);
            _app.Log?.Error("shell: scan failed: " + exception);
            return null;
        }
        finally
        {
            _scanning = false;
            _scanVisible = false;
            ScanButton.IsEnabled = true;
            ScanProgress.Visibility = Visibility.Collapsed;
            ScanProgress.IsIndeterminate = false;
            CancelScanButton.Visibility = Visibility.Collapsed;
            UpdateInfoBar();
            _monitor.Resume();
            if (_pendingRescan)
            {
                _pendingRescan = false;
                await ScanRootAsync(root, silent: true);
            }
        }
    }

    // Every configured root, scanned in order; the strip reports one total
    // instead of flashing a status per folder.
    private async Task ScanAllAsync(bool silent)
    {
        var roots = ExistingScanRoots();
        if (roots.Count == 0)
        {
            return;
        }
        var totals = new ScanResult();
        var scanned = 0;
        foreach (var root in roots)
        {
            var result = await ScanRootAsync(root, silent: true);
            if (result is null)
            {
                continue;
            }
            totals.Added += result.Value.Added;
            totals.Updated += result.Value.Updated;
            totals.Skipped += result.Value.Skipped;
            totals.Missing += result.Value.Missing;
            ++scanned;
        }
        if (scanned > 1 || silent)
        {
            StatusText.Text = _localization.T(
                "status_scan_done", totals.Added, totals.Updated,
                totals.Skipped, totals.Missing);
        }
        _app.Log?.Info(
            $"shell: scan all done roots={scanned} added={totals.Added} updated={totals.Updated} skipped={totals.Skipped} missing={totals.Missing}");
    }

    // The core reports how many files it has looked at, not how many there
    // are, so the shell counts the audio files first to show real progress.
    private static Task<int> CountAudioFilesAsync(string root) => Task.Run(() =>
    {
        var extensions = new HashSet<string>(StringComparer.OrdinalIgnoreCase)
        {
            ".mp3", ".flac", ".m4a", ".wav", ".ogg"
        };
        try
        {
            var count = 0;
            foreach (var path in Directory.EnumerateFiles(
                         root, "*", SearchOption.AllDirectories))
            {
                if (extensions.Contains(Path.GetExtension(path)))
                {
                    ++count;
                }
            }
            return count;
        }
        catch
        {
            return 0;
        }
    });

    private void OnScanProgress(ulong scanned, string currentPath)
    {
        if (!_scanVisible)
        {
            return;
        }
        DispatcherQueue.TryEnqueue(() =>
        {
            if (_scanVisible)
            {
                ScanProgress.Value = Math.Min(scanned, (ulong)ScanProgress.Maximum);
                StatusText.Text = _scanTotal > 0
                    ? _localization.T("status_scanning_progress", scanned, _scanTotal)
                    : _localization.T("status_scanning_count", scanned);
            }
        });
    }

    private void OnCancelScanClicked(object sender, RoutedEventArgs e)
    {
        _library?.CancelScan();
        _app.Log?.Info("shell: cancel scan requested");
    }

    private void OnRefreshTick(DispatcherQueueTimer sender, object args)
    {
        if (_scanning || _scanVisible)
        {
            return;
        }
        if (ExistingScanRoots().Count == 0)
        {
            return;
        }
        _app.Log?.Info("shell: periodic library refresh");
        _ = ScanAllAsync(silent: true);
    }

    private void OnFolderChanged()
    {
        if (_scanning)
        {
            _pendingRescan = true;
            return;
        }
        if (ExistingScanRoots().Count > 0)
        {
            _ = ScanAllAsync(silent: true);
        }
    }

}