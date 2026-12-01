using System;
using System.Collections.Generic;
using System.IO;
using Microsoft.UI.Xaml.Media.Imaging;

namespace NopeMusic.App.Models;

public static class CoverImageCache
{
    private static readonly Dictionary<string, BitmapImage?> Cache =
        new(StringComparer.OrdinalIgnoreCase);

    public static BitmapImage? Get(string path, bool thumbnail = false)
    {
        if (thumbnail && path.EndsWith("-512.webp", StringComparison.OrdinalIgnoreCase))
        {
            var small = path[..^"-512.webp".Length] + "-128.webp";
            if (File.Exists(small))
            {
                path = small;
            }
        }
        if (string.IsNullOrEmpty(path) || !File.Exists(path))
        {
            return null;
        }
        if (Cache.TryGetValue(path, out var cached))
        {
            return cached;
        }
        try
        {
            var image = new BitmapImage(new Uri(path));
            Cache[path] = image;
            return image;
        }
        catch
        {
            Cache[path] = null;
            return null;
        }
    }
}
