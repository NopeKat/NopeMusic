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
    private void ApplyPlayerSettings()
    {
        using (_uiSuppress.Begin())
        {
            VolumeSlider.Value = _settings.Current.Volume;
            var gains = _settings.Current.Equalizer;
            Eq60Slider.Value = gains.ElementAtOrDefault(0);
            Eq250Slider.Value = gains.ElementAtOrDefault(1);
            Eq1kSlider.Value = gains.ElementAtOrDefault(2);
            Eq4kSlider.Value = gains.ElementAtOrDefault(3);
            Eq12kSlider.Value = gains.ElementAtOrDefault(4);
        }

        _player?.SetVolume(_settings.Current.Volume);
        _player?.SetMuted(_settings.Current.Muted);
        _player?.SetRepeatMode(_settings.Current.RepeatMode);
        _player?.SetOutputDevice(_settings.Current.OutputDevice);
        _player?.SetEqualizer(EqualizerGains());
        UpdateMuteButton();
    }

    // The first row always means "follow the system default"; the rest mirror
    // the active render endpoints in the order the core returns them.
    private void RebuildOutputDevices()
    {
        using var scope = _uiSuppress.Begin();
        _outputDevices.Clear();
        OutputDeviceCombo.Items.Clear();
        OutputDeviceCombo.Items.Add(new ComboBoxItem
        {
            Content = _localization.T("output_device_default")
        });
        foreach (var device in PlayerService.EnumerateOutputDevices())
        {
            _outputDevices.Add(device);
            OutputDeviceCombo.Items.Add(new ComboBoxItem
            {
                Content = device.IsDefault
                    ? _localization.T("output_device_flag", device.Name)
                    : device.Name
            });
        }

        var selected = 0;
        var saved = _settings.Current.OutputDevice;
        if (!string.IsNullOrEmpty(saved))
        {
            var index = _outputDevices.FindIndex(device =>
                string.Equals(device.Id, saved, StringComparison.Ordinal));
            if (index >= 0)
            {
                selected = index + 1;
            }
        }
        OutputDeviceCombo.SelectedIndex = selected;
    }

    private void OnOutputDeviceChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_uiSuppress.IsSuppressed)
        {
            return;
        }
        var index = OutputDeviceCombo.SelectedIndex;
        var id = index >= 1 && index - 1 < _outputDevices.Count
            ? _outputDevices[index - 1].Id
            : string.Empty;
        _settings.Current.OutputDevice = id;
        _player?.SetOutputDevice(id);
        QueueSave();
    }

    private float[] EqualizerGains() => new[]
    {
        (float)Eq60Slider.Value,
        (float)Eq250Slider.Value,
        (float)Eq1kSlider.Value,
        (float)Eq4kSlider.Value,
        (float)Eq12kSlider.Value
    };

    private void OnEqualizerChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_uiSuppress.IsSuppressed || _player is null)
        {
            return;
        }
        var gains = EqualizerGains();
        _settings.Current.Equalizer = gains.ToList();
        _player.SetEqualizer(gains);
        _saveTimer.Stop();
        _saveTimer.Start();
    }

    private void OnEqualizerResetClicked(object sender, RoutedEventArgs e)
    {
        using (_uiSuppress.Begin())
        {
            Eq60Slider.Value = 0;
            Eq250Slider.Value = 0;
            Eq1kSlider.Value = 0;
            Eq4kSlider.Value = 0;
            Eq12kSlider.Value = 0;
        }
        OnEqualizerChanged(sender, null!);
    }

    private void ApplyTheme()
    {
        RootGrid.RequestedTheme = _settings.Current.Theme switch
        {
            "light" => ElementTheme.Light,
            "dark" => ElementTheme.Dark,
            _ => ElementTheme.Default
        };
    }

    private static TextBlock TabHeader(string text) => new()
    {
        Text = text,
        Style = (Style)Application.Current.Resources["BodyStrongTextBlockStyle"]
    };

    private void SetName(DependencyObject element, string key) =>
        AutomationProperties.SetName(element, _localization.T(key));

    // Three width tiers instead of visual states: the shell root is a Grid, not
    // a Control, and AdaptiveTrigger did not fire on it, so the layout responds
    // to the measured width directly. Both thresholds are in effective pixels.
    private const double WideWidth = 1000;
    private const double MediumWidth = 720;

    private void ApplyWidthTier(double width)
    {
        if (width <= 0)
        {
            return;
        }
        var wide = width >= WideWidth;
        var narrow = width < MediumWidth;

        ModeCombo.Visibility = wide ? Visibility.Visible : Visibility.Collapsed;
        VolumeSlider.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
        ScanButtonText.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
        CountText.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
        SortCombo.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
        PlayerCover.Visibility = narrow ? Visibility.Collapsed : Visibility.Visible;
    }

    private void UpdateMuteButton()
    {
        var muted = _settings.Current.Muted;
        MuteIcon.Glyph = muted ? "\uE74F" : "\uE767";
        var name = _localization.T(muted ? "unmute" : "mute");
        ToolTipService.SetToolTip(MuteButton, name);
        AutomationProperties.SetName(MuteButton, name);
    }

    private void OnMuteClicked(object sender, RoutedEventArgs e)
    {
        _settings.Current.Muted = !_settings.Current.Muted;
        _player?.SetMuted(_settings.Current.Muted);
        UpdateMuteButton();
        QueueSave();
    }

    // Status and scan state share one strip; it collapses so an idle window
    // keeps no empty band under the toolbar.
    private void UpdateInfoBar()
    {
        var busy = _scanVisible || !string.IsNullOrEmpty(StatusText.Text);
        InfoBar.Visibility = busy
            ? Visibility.Visible
            : Visibility.Collapsed;
    }

    private void ApplyLanguage()
    {
        RunSuppressed(ApplyLanguageText);

        if (_currentTrack is null)
        {
            CurrentTitle.Text = _localization.T("not_playing");
        }
        RebuildCollectionViews();
        _app.Mini?.ApplyLanguage();
    }

    // Writes every localized string; the batch runs suppressed so the combo
    // and slider handlers do not treat the new labels as user input.
    private void ApplyLanguageText()
    {
        // The caption is drawn by the strip over the TitleBar control, and it
        // never changes, so nothing to re-apply here.
        ScanButtonText.Text = _localization.T("scan");
        SearchBox.PlaceholderText = _localization.T("search_placeholder");
        // Pivot renders a bare string with its own oversized header style; a
        // TextBlock keeps the tabs at body size instead of page title size.
        TracksPage.Header = TabHeader(_localization.T("tracks"));
        AlbumsPage.Header = TabHeader(_localization.T("albums"));
        ArtistsPage.Header = TabHeader(_localization.T("artists"));
        LyricsPage.Header = TabHeader(_localization.T("lyrics"));
        CancelScanText.Text = _localization.T("cancel_scan");
        PlaySelectedMenuItem.Text = _localization.T("play_selected");
        PlayNextMenuItem.Text = _localization.T("play_next");
        AddToQueueMenuItem.Text = _localization.T("add_to_queue");
        LookupMetadataMenuItem.Text = _localization.T("lookup_metadata");
        RevealMenuItem.Text = _localization.T("reveal_in_explorer");
        CopyPathMenuItem.Text = _localization.T("copy_path");
        PropertiesMenuItem.Text = _localization.T("properties");
        RemoveMenuItem.Text = _localization.T("remove_from_library");
        ThemeLabel.Text = _localization.T("theme");
        LanguageLabel.Text = _localization.T("language");
        OutputDeviceLabel.Text = _localization.T("output_device");
        EqualizerLabel.Text = _localization.T("equalizer");
        EqualizerResetButton.Content = _localization.T("equalizer_reset");
        AppInfo.Text =
            $"{NativeMethods.VersionString()} · ABI {NativeMethods.AbiVersionString()}";

        ToolTipService.SetToolTip(SettingsButton, _localization.T("settings"));
        ToolTipService.SetToolTip(MiniButton, _localization.T("mini_player"));
        ToolTipService.SetToolTip(PlayPauseButton, _localization.T("play_pause"));
        ToolTipService.SetToolTip(PreviousButton, _localization.T("previous_track"));
        ToolTipService.SetToolTip(NextButton, _localization.T("next_track"));
        ToolTipService.SetToolTip(VolumeSlider, _localization.T("volume"));
        ToolTipService.SetToolTip(ModeCombo, _localization.T("play_mode"));
        UpdateMuteButton();
        UpdateNextTrack();

        // Icon buttons carry no text of their own, so the accessible name has
        // to be set explicitly or a screen reader only says "button".
        SetName(ScanButton, "scan");
        SetName(SearchBox, "search");
        SetName(SettingsButton, "settings");
        SetName(MiniButton, "mini_player");
        SetName(PlayPauseButton, "play_pause");
        SetName(PreviousButton, "previous_track");
        SetName(NextButton, "next_track");
        SetName(VolumeSlider, "volume");
        SetName(ModeCombo, "play_mode");
        SetName(OutputDeviceCombo, "output_device");
        SetName(PositionSlider, "seek");
        SetName(CancelScanButton, "cancel_scan");
        SetName(TrackList, "tracks");
        SetName(AlbumGrid, "albums");
        SetName(ArtistList, "artists");

        AlbumBackButton.Content = _localization.T("back");
        AlbumPlayAllButton.Content = _localization.T("play_all");
        AlbumEnqueueButton.Content = _localization.T("add_all_to_queue");
        ArtistBackButton.Content = _localization.T("back");
        ArtistPlayAllButton.Content = _localization.T("play_all");
        ArtistEnqueueButton.Content = _localization.T("add_all_to_queue");

        RebuildCombo(ThemeCombo, new[]
        {
            _localization.T("theme_system"),
            _localization.T("theme_light"),
            _localization.T("theme_dark")
        }, ThemeIndex(_settings.Current.Theme));

        RebuildCombo(LanguageCombo, new[]
        {
            _localization.T("lang_zh"),
            _localization.T("lang_en")
        }, _settings.Current.Language == "en" ? 1 : 0);

        RebuildCombo(ModeCombo, new[]
        {
            _localization.T("mode_sequential"),
            _localization.T("mode_one"),
            _localization.T("mode_all"),
            _localization.T("mode_shuffle")
        }, _settings.Current.RepeatMode);

        RebuildCombo(SmartCombo, new[]
        {
            _localization.T("smart_all"),
            _localization.T("smart_recent"),
            _localization.T("smart_never"),
            _localization.T("smart_highres"),
            _localization.T("smart_lossless")
        }, _smartMode);
        SetName(SmartCombo, "smart_list");

        RebuildCombo(SortCombo, new[]
        {
            _localization.T("sort_title"),
            _localization.T("sort_artist"),
            _localization.T("sort_album"),
            _localization.T("sort_duration")
        }, _sortMode);
        SetName(SortCombo, "sort");

        RebuildOutputDevices();

        ScanRootsLabel.Text = _localization.T("scan_roots");
        AddScanRootButton.Content = _localization.T("scan_add_root");
        ScanExcludesLabel.Text = _localization.T("scan_excludes");
        ScanExcludesBox.PlaceholderText = _localization.T("scan_excludes_hint");
        ScanExcludesBox.Text = string.Join(Environment.NewLine,
                                           _settings.Current.ScanExcludes);
        RebuildScanRootsPanel();
    }

    private static int ThemeIndex(string theme) => theme switch
    {
        "light" => 1,
        "dark" => 2,
        _ => 0
    };

    private void RebuildCombo(ComboBox combo, string[] items, int selected)
    {
        combo.Items.Clear();
        foreach (var item in items)
        {
            combo.Items.Add(new ComboBoxItem { Content = item });
        }
        combo.SelectedIndex = Math.Clamp(selected, 0, items.Length - 1);
    }

    private void OnVolumeChanged(object sender, RangeBaseValueChangedEventArgs e)
    {
        if (_uiSuppress.IsSuppressed)
        {
            return;
        }
        _player?.SetVolume((int)e.NewValue);
        _settings.Current.Volume = (int)e.NewValue;
        QueueSave();
    }

    private void OnModeChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_uiSuppress.IsSuppressed || ModeCombo.SelectedIndex < 0)
        {
            return;
        }
        _settings.Current.RepeatMode = ModeCombo.SelectedIndex;
        _player?.SetRepeatMode(ModeCombo.SelectedIndex);
        QueueSave();
    }

    private void OnThemeChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_uiSuppress.IsSuppressed || ThemeCombo.SelectedIndex < 0)
        {
            return;
        }
        _settings.Current.Theme = ThemeCombo.SelectedIndex switch
        {
            1 => "light",
            2 => "dark",
            _ => "system"
        };
        ApplyTheme();
        QueueSave();
    }

    private void OnLanguageChanged(object sender, SelectionChangedEventArgs e)
    {
        if (_uiSuppress.IsSuppressed || LanguageCombo.SelectedIndex < 0)
        {
            return;
        }
        _settings.Current.Language = LanguageCombo.SelectedIndex == 1 ? "en" : "zh";
        _localization.SetLanguage(_settings.Current.Language);
        ApplyLanguage();
        QueueSave();
    }

}