using System;
using System.Collections.Generic;
using System.IO;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace NopeMusic.App.Services;

public sealed class WindowGeometry
{
    public int X { get; set; }
    public int Y { get; set; }
    public int Width { get; set; }
    public int Height { get; set; }
    public bool Valid { get; set; }
}

public sealed class AppSettings
{
    [JsonPropertyName("version")]
    public int SchemaVersion { get; set; } = 1;

    public string Language { get; set; } = "zh";

    public string Theme { get; set; } = "system";

    public int Volume { get; set; } = 100;

    public bool Muted { get; set; }

    public int RepeatMode { get; set; }

    /// <summary>Legacy single root; migrated into ScanRoots on load.</summary>
    public string LastScanRoot { get; set; } = string.Empty;

    /// <summary>Folders the library scans and watches; scanned in this order.</summary>
    public List<string> ScanRoots { get; set; } = new();

    /// <summary>Wildcard names pruned from every scan, one per entry.</summary>
    public List<string> ScanExcludes { get; set; } = new();

    /// <summary>Pinned render endpoint id; empty follows the system default.</summary>
    public string OutputDevice { get; set; } = string.Empty;

    public List<string> Queue { get; set; } = new();

    public List<float> Equalizer { get; set; } = new() { 0, 0, 0, 0, 0 };

    public long QueuePositionMs { get; set; }

    public WindowGeometry Window { get; set; } = new();
}

public sealed class SettingsService
{
    private static readonly JsonSerializerOptions Options = new()
    {
        WriteIndented = true,
        DefaultIgnoreCondition = JsonIgnoreCondition.Never
    };

    private readonly object _lock = new();

    private SettingsService(string filePath, AppSettings settings)
    {
        FilePath = filePath;
        Current = settings;
    }

    public string FilePath { get; }

    public AppSettings Current { get; }

    public static SettingsService Load()
    {
        var directory = Path.Combine(PortablePaths.RoamingRoot, "NopeMusic");
        Directory.CreateDirectory(directory);
        var filePath = Path.Combine(directory, "settings.json");

        AppSettings settings;
        try
        {
            if (File.Exists(filePath))
            {
                var json = File.ReadAllText(filePath);
                settings = JsonSerializer.Deserialize<AppSettings>(json) ?? new AppSettings();
            }
            else
            {
                settings = new AppSettings();
            }
        }
        catch
        {
            try
            {
                File.Copy(filePath, Path.Combine(directory, "settings.bad.json"), true);
            }
            catch
            {
                // Best effort only.
            }
            settings = new AppSettings();
        }

        Normalize(settings);
        return new SettingsService(filePath, settings);
    }

    private static void Normalize(AppSettings settings)
    {
        settings.Language = settings.Language is "zh" or "en" ? settings.Language : "zh";
        settings.Theme = settings.Theme is "system" or "light" or "dark"
            ? settings.Theme
            : "system";
        settings.Volume = Math.Clamp(settings.Volume, 0, 100);
        if (settings.RepeatMode < 0 || settings.RepeatMode > 3)
        {
            settings.RepeatMode = 0;
        }
        settings.LastScanRoot ??= string.Empty;
        settings.OutputDevice ??= string.Empty;
        settings.ScanRoots ??= new List<string>();
        settings.ScanExcludes ??= new List<string>();
        // Older profiles only know one root; keep them working and let the
        // shell own the list from then on.
        if (settings.ScanRoots.Count == 0 &&
            !string.IsNullOrWhiteSpace(settings.LastScanRoot))
        {
            settings.ScanRoots.Add(settings.LastScanRoot);
        }
        settings.Window ??= new WindowGeometry();
        if (settings.Window.Width < 600 || settings.Window.Height < 400)
        {
            settings.Window.Valid = false;
        }
    }

    public void Save(AppSettings settings)
    {
        lock (_lock)
        {
            try
            {
                var directory = Path.GetDirectoryName(FilePath);
                if (!string.IsNullOrEmpty(directory))
                {
                    Directory.CreateDirectory(directory);
                }

                var json = JsonSerializer.Serialize(settings, Options);
                var temporary = FilePath + ".tmp";
                using (var stream = new FileStream(temporary, FileMode.Create,
                                                   FileAccess.Write, FileShare.None))
                {
                    var bytes = System.Text.Encoding.UTF8.GetBytes(json);
                    stream.Write(bytes, 0, bytes.Length);
                    stream.Flush(true);
                }

                if (File.Exists(FilePath))
                {
                    File.Replace(temporary, FilePath, null);
                }
                else
                {
                    File.Move(temporary, FilePath);
                }
            }
            catch
            {
                // Settings are best effort; never crash playback over a write.
            }
        }
    }
}
