using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using NopeMusic.App.Models;
using NopeMusic.App.Native;

namespace NopeMusic.App.Services;

public sealed class LibraryService : IDisposable
{
    private const uint PageSize = 500;

    private IntPtr _library;

    public LibraryService()
    {
        var localAppData = Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData);
        RootDirectory = Path.Combine(localAppData, "NopeMusic");
        CacheDirectory = Path.Combine(RootDirectory, "cache");
        Directory.CreateDirectory(RootDirectory);
        Directory.CreateDirectory(CacheDirectory);

        var databasePath = Path.Combine(RootDirectory, "library.db");
        var status = NativeMethods.LibraryOpen(databasePath, out _library);
        ThrowIfFailed(status, "打开媒体库");
        status = NativeMethods.LibrarySetCacheDir(_library, CacheDirectory);
        ThrowIfFailed(status, "设置封面缓存目录");
    }

    public string RootDirectory { get; }

    public string CacheDirectory { get; }

    public Task<ScanResult> ScanAsync(string rootPath)
    {
        return Task.Run(() =>
        {
            var status = NativeMethods.LibraryScan(_library, rootPath,
                                                   out var result);
            ThrowIfFailed(status, "扫描媒体库");
            return result;
        });
    }

    public unsafe List<TrackItem> LoadAll()
    {
        var tracks = new List<TrackItem>();
        var buffer = new NativeMethods.TrackInfo[PageSize];
        ulong offset = 0;

        while (true)
        {
            for (var i = 0; i < buffer.Length; i++)
            {
                buffer[i].StructSize = (uint)sizeof(NativeMethods.TrackInfo);
            }

            var status = NativeMethods.LibraryQueryTracks(
                _library, offset, PageSize, buffer, PageSize, out var written);
            ThrowIfFailed(status, "读取曲目");

            fixed (NativeMethods.TrackInfo* pointer = buffer)
            {
                for (var i = 0; i < written; i++)
                {
                    tracks.Add(Convert(pointer + i));
                }
            }

            if (written < PageSize)
            {
                break;
            }
            offset += written;
        }
        return tracks;
    }

    public ulong TrackCount()
    {
        var status = NativeMethods.LibraryTrackCount(_library, out var count);
        ThrowIfFailed(status, "读取曲目数");
        return count;
    }

    private static unsafe TrackItem Convert(NativeMethods.TrackInfo* info)
    {
        return new TrackItem
        {
            Id = info->Id,
            Title = ReadUtf8(info->Title),
            Artist = ReadUtf8(info->Artist),
            Album = ReadUtf8(info->Album),
            Path = ReadUtf8(info->Path),
            CoverFile = ReadUtf8(info->CoverFile),
            DurationMs = info->DurationMs
        };
    }

    private static unsafe string ReadUtf8(byte* pointer) =>
        Marshal.PtrToStringUTF8((IntPtr)pointer) ?? string.Empty;

    private static void ThrowIfFailed(int status, string operation)
    {
        if (status != 0)
        {
            throw new InvalidOperationException(
                $"{operation}失败：{NativeMethods.StatusMessage(status)}");
        }
    }

    public void Dispose()
    {
        if (_library != IntPtr.Zero)
        {
            NativeMethods.LibraryClose(_library);
            _library = IntPtr.Zero;
        }
    }
}
