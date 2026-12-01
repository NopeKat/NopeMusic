using System;
using System.Collections.Generic;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using System.Threading.Tasks;
using NopeMusic.App.Models;
using NopeMusic.App.Native;

namespace NopeMusic.App.Services;

public sealed class LibraryService : IDisposable, ScanProgressRelay
{
    private const uint PageSize = 500;

    // The native library handle is single-threaded; every call goes through
    // this gate so scans, page loads and shutdown cannot overlap.
    private readonly SemaphoreSlim _gate = new(1, 1);
    private readonly GCHandle _relayHandle;
    private IntPtr _library;

    public LibraryService()
    {
        RootDirectory = Path.Combine(PortablePaths.LocalRoot, "NopeMusic");
        CacheDirectory = Path.Combine(RootDirectory, "cache");
        Directory.CreateDirectory(RootDirectory);
        Directory.CreateDirectory(CacheDirectory);

        var databasePath = Path.Combine(RootDirectory, "library.db");
        var status = NativeMethods.LibraryOpen(databasePath, out _library);
        ThrowIfFailed(status, "打开媒体库");
        status = NativeMethods.LibrarySetCacheDir(_library, CacheDirectory);
        ThrowIfFailed(status, "设置封面缓存目录");

        _relayHandle = GCHandle.Alloc(this);
        NativeMethods.LibrarySetScanProgressCallback(
            _library, GCHandle.ToIntPtr(_relayHandle));
    }

    public event Action<ulong, string>? ScanProgress;

    public void ForwardScan(ulong scanned, IntPtr path)
    {
        var current = path == IntPtr.Zero
            ? string.Empty
            : Marshal.PtrToStringUTF8(path) ?? string.Empty;
        ScanProgress?.Invoke(scanned, current);
    }

    // Called once when a track starts, so smart lists see a stable count even
    // if the user skips after a few seconds.
    public void MarkPlayed(ulong trackId)
    {
        if (_library == IntPtr.Zero || trackId == 0)
        {
            return;
        }
        _gate.Wait();
        try
        {
            NativeMethods.LibraryMarkPlayed(_library, trackId);
        }
        catch (Exception exception)
        {
            // Playback must not fail because a counter could not be written.
            System.Diagnostics.Debug.WriteLine(
                "shell: mark played failed: " + exception.Message);
        }
        finally
        {
            _gate.Release();
        }
    }

    public void CancelScan()
    {
        if (_library != IntPtr.Zero)
        {
            NativeMethods.LibraryCancelScan(_library);
        }
    }

    public void SetScanExcludes(IReadOnlyList<string> patterns)    {
        _gate.Wait();
        try
        {
            var items = new string[patterns.Count];
            for (var i = 0; i < patterns.Count; i++)
            {
                items[i] = patterns[i];
            }
            var status = NativeMethods.LibrarySetScanExcludes(_library, items);
            ThrowIfFailed(status, "设置扫描排除规则");
        }
        finally
        {
            _gate.Release();
        }
    }

    public void RemoveTrack(ulong trackId)
    {
        _gate.Wait();
        try
        {
            var status = NativeMethods.LibraryRemoveTrack(_library, trackId);
            ThrowIfFailed(status, "从媒体库移除");
        }
        finally
        {
            _gate.Release();
        }
    }

    public void UpdateTrackMetadata(ulong trackId, string title, string artist,
                                    string album, int year)
    {
        _gate.Wait();
        try
        {
            var status = NativeMethods.LibraryUpdateTrack(
                _library, trackId, title, artist, album, year);
            ThrowIfFailed(status, "更新曲目元数据");
        }
        finally
        {
            _gate.Release();
        }
    }

    public string RootDirectory { get; }

    public string CacheDirectory { get; }

    public Task<ScanResult> ScanAsync(string rootPath)
    {
        return Task.Run(() =>
        {
            _gate.Wait();
            try
            {
                var status = NativeMethods.LibraryScan(_library, rootPath,
                                                       out var result);
                if (status == 7)
                {
                    throw new OperationCanceledException("scan cancelled");
                }
                ThrowIfFailed(status, "扫描媒体库");
                return result;
            }
            finally
            {
                _gate.Release();
            }
        });
    }

    public unsafe List<TrackItem> LoadAll()
    {
        _gate.Wait();
        try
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
                        tracks.Add(ConvertTrack(pointer + i));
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
        finally
        {
            _gate.Release();
        }
    }

    public unsafe List<AlbumItem> LoadAlbums()
    {
        _gate.Wait();
        try
        {
            var albums = new List<AlbumItem>();
            var buffer = new NativeMethods.AlbumInfo[PageSize];
            ulong offset = 0;

            while (true)
            {
                for (var i = 0; i < buffer.Length; i++)
                {
                    buffer[i].StructSize = (uint)sizeof(NativeMethods.AlbumInfo);
                }
                var status = NativeMethods.LibraryQueryAlbums(
                    _library, offset, PageSize, buffer, PageSize, out var written);
                ThrowIfFailed(status, "读取专辑");

                fixed (NativeMethods.AlbumInfo* pointer = buffer)
                {
                    for (var i = 0; i < written; i++)
                    {
                        albums.Add(new AlbumItem
                        {
                            Id = pointer[i].Id,
                            Name = ReadUtf8(pointer[i].Name),
                            AlbumArtist = ReadUtf8(pointer[i].AlbumArtist),
                            CoverFile = ReadUtf8(pointer[i].CoverFile),
                            TrackCount = pointer[i].TrackCount,
                            Year = pointer[i].Year
                        });
                    }
                }

                if (written < PageSize)
                {
                    break;
                }
                offset += written;
            }
            return albums;
        }
        finally
        {
            _gate.Release();
        }
    }

    public unsafe List<ArtistItem> LoadArtists()
    {
        _gate.Wait();
        try
        {
            var artists = new List<ArtistItem>();
            var buffer = new NativeMethods.ArtistInfo[PageSize];
            ulong offset = 0;

            while (true)
            {
                for (var i = 0; i < buffer.Length; i++)
                {
                    buffer[i].StructSize = (uint)sizeof(NativeMethods.ArtistInfo);
                }
                var status = NativeMethods.LibraryQueryArtists(
                    _library, offset, PageSize, buffer, PageSize, out var written);
                ThrowIfFailed(status, "读取艺术家");

                fixed (NativeMethods.ArtistInfo* pointer = buffer)
                {
                    for (var i = 0; i < written; i++)
                    {
                        artists.Add(new ArtistItem
                        {
                            Id = pointer[i].Id,
                            Name = ReadUtf8(pointer[i].Name),
                            TrackCount = pointer[i].TrackCount
                        });
                    }
                }

                if (written < PageSize)
                {
                    break;
                }
                offset += written;
            }
            return artists;
        }
        finally
        {
            _gate.Release();
        }
    }

    public ulong TrackCount()
    {
        _gate.Wait();
        try
        {
            var status = NativeMethods.LibraryTrackCount(_library, out var count);
            ThrowIfFailed(status, "读取曲目数");
            return count;
        }
        finally
        {
            _gate.Release();
        }
    }

    // The probe opens the file without decoding, so it stays off the shared
    // gate: a scan running at the same time must not make the menu wait.
    public unsafe TrackStreamDetails? ReadStreamInfo(string path)
    {
        if (string.IsNullOrEmpty(path))
        {
            return null;
        }
        var info = new NativeMethods.TrackStream
        {
            StructSize = (uint)sizeof(NativeMethods.TrackStream)
        };
        var status = NativeMethods.TrackReadStreamInfo(path, ref info);
        if (status != 0)
        {
            return null;
        }
        return new TrackStreamDetails(
            Container: ReadUtf8(info.Container),
            Codec: ReadUtf8(info.Codec),
            SampleRate: info.SampleRate,
            ChannelCount: info.ChannelCount,
            BitsPerSample: info.BitsPerSample,
            BitRate: info.BitRate,
            DurationMs: info.DurationMs,
            FileSize: info.FileSize);
    }

    private static unsafe string ReadUtf8(byte* pointer) =>
        Marshal.PtrToStringUTF8((IntPtr)pointer) ?? string.Empty;

    private static unsafe TrackItem ConvertTrack(NativeMethods.TrackInfo* info)
    {
        return new TrackItem
        {
            Id = info->Id,
            Title = ReadUtf8(info->Title),
            Artist = ReadUtf8(info->Artist),
            Album = ReadUtf8(info->Album),
            Path = ReadUtf8(info->Path),
            CoverFile = ReadUtf8(info->CoverFile),
            DurationMs = info->DurationMs,
            TrackNo = info->TrackNo,
            DiscNo = info->DiscNo,
            SampleRate = info->SampleRate,
            BitsPerSample = info->BitsPerSample,
            PlayCount = info->PlayCount,
            LastPlayedAt = info->LastPlayedAt,
            AddedAt = info->AddedAt
        };
    }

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
        _gate.Wait();
        try
        {
            if (_library != IntPtr.Zero)
            {
                NativeMethods.LibraryClearScanProgressCallback(_library);
                NativeMethods.LibraryClose(_library);
                _library = IntPtr.Zero;
            }
        }
        finally
        {
            _gate.Release();
        }
        if (_relayHandle.IsAllocated)
        {
            _relayHandle.Free();
        }
        _gate.Dispose();
    }
}
