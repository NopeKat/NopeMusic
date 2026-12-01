using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace NopeMusic.App.Native;

internal static unsafe partial class NativeMethods
{
    private const string LibraryName = "nope_music";

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_abi_version")]
    internal static partial int AbiVersion();

    // The core returns a pointer to static storage, so marshal it by hand
    // instead of letting the interop layer guess at ownership.
    [LibraryImport(LibraryName, EntryPoint = "nopemusic_abi_version_string")]
    private static partial IntPtr AbiVersionStringPointer();

    internal static string AbiVersionString()
    {
        var pointer = AbiVersionStringPointer();
        return pointer == IntPtr.Zero
            ? string.Empty
            : Marshal.PtrToStringUTF8(pointer) ?? string.Empty;
    }

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_version_string")]
    private static partial IntPtr VersionStringPointer();

    internal static string VersionString()
    {
        var pointer = VersionStringPointer();
        return pointer == IntPtr.Zero
            ? string.Empty
            : Marshal.PtrToStringUTF8(pointer) ?? string.Empty;
    }

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_status_message")]
    private static partial IntPtr StatusMessagePointer(int status);

    internal static string StatusMessage(int status)
    {
        var pointer = StatusMessagePointer(status);
        return pointer == IntPtr.Zero
            ? $"status {status}"
            : Marshal.PtrToStringUTF8(pointer) ?? $"status {status}";
    }

    // ---- Player -----------------------------------------------------------

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_open")]
    internal static partial IntPtr PlayerOpen();

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_close")]
    internal static partial void PlayerClose(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_set_queue")]
    private static partial int PlayerSetQueueRaw(IntPtr player, IntPtr paths,
                                                 UIntPtr count);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_append_queue")]
    private static partial int PlayerAppendQueueRaw(IntPtr player, IntPtr paths,
                                                    UIntPtr count);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_insert_next")]
    private static partial int PlayerInsertNextRaw(IntPtr player, IntPtr paths,
                                                   UIntPtr count);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_play")]
    internal static partial int PlayerPlay(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_pause")]
    internal static partial int PlayerPause(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_stop")]
    internal static partial int PlayerStop(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_next")]
    internal static partial int PlayerNext(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_previous")]
    internal static partial int PlayerPrevious(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_seek")]
    internal static partial int PlayerSeek(IntPtr player, long positionMs);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_position_ms")]
    internal static partial int PlayerPositionMs(IntPtr player, out long positionMs);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_duration_ms")]
    internal static partial int PlayerDurationMs(IntPtr player, out long durationMs);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_set_equalizer")]
    internal static partial int PlayerSetEqualizer(IntPtr player, float[] gains,
                                                    UIntPtr count);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_set_volume")]
    internal static partial int PlayerSetVolume(IntPtr player, int volume);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_set_muted")]
    internal static partial int PlayerSetMuted(IntPtr player, int muted);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_set_repeat_mode")]
    internal static partial int PlayerSetRepeatMode(IntPtr player, int mode);

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct AudioDeviceInfo
    {
        public uint StructSize;
        public uint Flags;
        public int IsDefault;
        public fixed byte Id[1024];
        public fixed byte Name[256];
    }

    [LibraryImport(LibraryName,
        EntryPoint = "nopemusic_audio_output_device_count")]
    internal static partial uint AudioOutputDeviceCount();

    [LibraryImport(LibraryName,
        EntryPoint = "nopemusic_audio_output_device_info")]
    internal static partial int AudioOutputDeviceInfo(uint index,
                                                      ref AudioDeviceInfo info);

    [LibraryImport(LibraryName,
        EntryPoint = "nopemusic_player_set_output_device",
        StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int PlayerSetOutputDevice(IntPtr player,
                                                      string deviceId);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_state")]
    internal static partial int PlayerState(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_has_device")]
    internal static partial int PlayerHasDevice(IntPtr player, out int hasDevice);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_player_set_event_callback")]
    private static partial int PlayerSetEventCallbackRaw(IntPtr player,
                                                        IntPtr callback,
                                                        IntPtr userData);

    internal static int PlayerSetQueue(IntPtr player, string[] paths) =>
        PlayerQueueCall(paths, raw => PlayerSetQueueRaw(
            player, raw.Address, raw.Count));

    internal static int PlayerAppendQueue(IntPtr player, string[] paths) =>
        PlayerQueueCall(paths, raw => PlayerAppendQueueRaw(
            player, raw.Address, raw.Count));

    internal static int PlayerInsertNext(IntPtr player, string[] paths) =>
        PlayerQueueCall(paths, raw => PlayerInsertNextRaw(
            player, raw.Address, raw.Count));

    private static int PlayerQueueCall(
        string[] paths, Func<(IntPtr Address, UIntPtr Count), int> call)
    {
        if (paths.Length == 0)
        {
            return 1;
        }
        var pointers = new IntPtr[paths.Length];
        try
        {
            for (var i = 0; i < paths.Length; i++)
            {
                pointers[i] = Marshal.StringToCoTaskMemUTF8(paths[i]);
            }
            var handle = GCHandle.Alloc(pointers, GCHandleType.Pinned);
            try
            {
                return call((handle.AddrOfPinnedObject(),
                             (UIntPtr)paths.Length));
            }
            finally
            {
                handle.Free();
            }
        }
        finally
        {
            foreach (var pointer in pointers)
            {
                if (pointer != IntPtr.Zero)
                {
                    Marshal.FreeCoTaskMem(pointer);
                }
            }
        }
    }

    internal static int PlayerSetEventCallback(IntPtr player, IntPtr userData)
    {
        var callback = (IntPtr)(delegate* unmanaged[Cdecl]<int, IntPtr, IntPtr, void>)
            &OnPlayerEvent;
        return PlayerSetEventCallbackRaw(player, callback, userData);
    }

    internal static void PlayerClearEventCallback(IntPtr player)
    {
        PlayerSetEventCallbackRaw(player, IntPtr.Zero, IntPtr.Zero);
    }

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    private static void OnPlayerEvent(int type, IntPtr message, IntPtr userData)
    {
        if (userData == IntPtr.Zero)
        {
            return;
        }
        if (GCHandle.FromIntPtr(userData).Target is PlayerEventRelay relay)
        {
            relay.Forward(type, message);
        }
    }

    // ---- Library ----------------------------------------------------------

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct TrackInfo
    {
        public uint StructSize;
        public uint Flags;
        public ulong Id;
        public ulong CoverId;
        public long DurationMs;
        public int TrackNo;
        public int DiscNo;
        public int Year;
        public fixed byte Title[256];
        public fixed byte Artist[256];
        public fixed byte Album[256];
        public fixed byte Path[1024];
        public fixed byte CoverFile[1024];
        public int SampleRate;
        public int BitsPerSample;
        public long PlayCount;
        public long LastPlayedAt;
        public long AddedAt;
    }

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_open",
        StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int LibraryOpen(string databasePath,
                                            out IntPtr library);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_close")]
    internal static partial void LibraryClose(IntPtr library);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_set_cache_dir",
        StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int LibrarySetCacheDir(IntPtr library,
                                                   string cacheDir);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_scan",
        StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int LibraryScan(IntPtr library, string rootPath,
                                            out ScanResult result);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_track_count")]
    internal static partial int LibraryTrackCount(IntPtr library,
                                                  out ulong count);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_query_tracks")]
    internal static partial int LibraryQueryTracks(IntPtr library, ulong offset,
                                                   uint limit,
                                                   [Out] TrackInfo[] tracks,
                                                   uint capacity,
                                                   out uint written);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_mark_played")]
    internal static partial int LibraryMarkPlayed(IntPtr library, ulong trackId);

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct AlbumInfo
    {
        public uint StructSize;
        public uint Flags;
        public ulong Id;
        public ulong CoverId;
        public ulong TrackCount;
        public long Year;
        public fixed byte Name[256];
        public fixed byte AlbumArtist[256];
        public fixed byte CoverFile[1024];
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct ArtistInfo
    {
        public uint StructSize;
        public uint Flags;
        public ulong Id;
        public ulong TrackCount;
        public fixed byte Name[256];
    }

    [DllImport(LibraryName, EntryPoint = "nopemusic_track_lyrics")]
    internal static extern int TrackLyrics(
        [MarshalAs(UnmanagedType.LPUTF8Str)] string path,
        [Out] byte[] lyrics, uint capacity, out uint length);

    // Layout mirrors nopemusic_track_stream; the fixed strings are UTF-8 with a
    // trailing NUL, so the shell reads them with Marshal.PtrToStringUTF8.
    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct TrackStream
    {
        public uint StructSize;
        public uint Flags;
        public long DurationMs;
        public long BitRate;
        public long FileSize;
        public int SampleRate;
        public int ChannelCount;
        public int BitsPerSample;
        public fixed byte Container[256];
        public fixed byte Codec[256];
    }

    [LibraryImport(LibraryName,
        EntryPoint = "nopemusic_track_read_stream_info",
        StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int TrackReadStreamInfo(string path,
                                                    ref TrackStream info);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_cancel_scan")]
    internal static partial int LibraryCancelScan(IntPtr library);

    [LibraryImport(LibraryName,
        EntryPoint = "nopemusic_library_set_scan_excludes")]
    private static partial int LibrarySetScanExcludesRaw(IntPtr library,
                                                         IntPtr patterns,
                                                         UIntPtr count);

    internal static int LibrarySetScanExcludes(IntPtr library, string[] patterns)
    {
        if (patterns.Length == 0)
        {
            return LibrarySetScanExcludesRaw(library, IntPtr.Zero, UIntPtr.Zero);
        }
        var pointers = new IntPtr[patterns.Length];
        try
        {
            for (var i = 0; i < patterns.Length; i++)
            {
                pointers[i] = Marshal.StringToCoTaskMemUTF8(patterns[i]);
            }
            var handle = GCHandle.Alloc(pointers, GCHandleType.Pinned);
            try
            {
                return LibrarySetScanExcludesRaw(
                    library, handle.AddrOfPinnedObject(),
                    (UIntPtr)patterns.Length);
            }
            finally
            {
                handle.Free();
            }
        }
        finally
        {
            foreach (var pointer in pointers)
            {
                if (pointer != IntPtr.Zero)
                {
                    Marshal.FreeCoTaskMem(pointer);
                }
            }
        }
    }

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_remove_track")]
    internal static partial int LibraryRemoveTrack(IntPtr library, ulong trackId);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_update_track",
        StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int LibraryUpdateTrack(IntPtr library, ulong trackId,
                                                   string title, string artist,
                                                   string album, int year);

    [LibraryImport(LibraryName,
        EntryPoint = "nopemusic_library_set_scan_progress_callback")]
    private static partial int LibrarySetScanProgressCallbackRaw(
        IntPtr library, IntPtr callback, IntPtr userData);

    internal static int LibrarySetScanProgressCallback(IntPtr library,
                                                      IntPtr userData)
    {
        var callback =
            (IntPtr)(delegate* unmanaged[Cdecl]<ulong, IntPtr, IntPtr, void>)
                &OnScanProgress;
        return LibrarySetScanProgressCallbackRaw(library, callback, userData);
    }

    internal static void LibraryClearScanProgressCallback(IntPtr library)
    {
        LibrarySetScanProgressCallbackRaw(library, IntPtr.Zero, IntPtr.Zero);
    }

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    private static void OnScanProgress(ulong scanned, IntPtr path,
                                       IntPtr userData)
    {
        if (userData == IntPtr.Zero)
        {
            return;
        }
        if (GCHandle.FromIntPtr(userData).Target is ScanProgressRelay relay)
        {
            relay.ForwardScan(scanned, path);
        }
    }

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_set_log_callback")]
    private static partial int SetLogCallbackRaw(IntPtr callback,
                                                 IntPtr userData);

    internal static int SetLogCallback(IntPtr userData)
    {
        var callback =
            (IntPtr)(delegate* unmanaged[Cdecl]<int, IntPtr, IntPtr, void>)
                &OnLogMessage;
        return SetLogCallbackRaw(callback, userData);
    }

    internal static void ClearLogCallback() =>
        SetLogCallbackRaw(IntPtr.Zero, IntPtr.Zero);

    [UnmanagedCallersOnly(CallConvs = new[] { typeof(CallConvCdecl) })]
    private static void OnLogMessage(int level, IntPtr message,
                                     IntPtr userData)
    {
        if (userData == IntPtr.Zero)
        {
            return;
        }
        if (GCHandle.FromIntPtr(userData).Target is LogRelay relay)
        {
            relay.Forward(level, message);
        }
    }

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_query_albums")]
    internal static partial int LibraryQueryAlbums(IntPtr library, ulong offset,
                                                   uint limit,
                                                   [Out] AlbumInfo[] albums,
                                                   uint capacity,
                                                   out uint written);

    [LibraryImport(LibraryName, EntryPoint = "nopemusic_library_query_artists")]
    internal static partial int LibraryQueryArtists(IntPtr library, ulong offset,
                                                    uint limit,
                                                    [Out] ArtistInfo[] artists,
                                                    uint capacity,
                                                    out uint written);
}

// Bridges the unmanaged callback to a managed service without letting the
// native side hold a delegate reference.
internal interface PlayerEventRelay
{
    void Forward(int type, IntPtr message);
}

internal interface ScanProgressRelay
{
    void ForwardScan(ulong scanned, IntPtr path);
}

internal interface LogRelay
{
    void Forward(int level, IntPtr message);
}

[StructLayout(LayoutKind.Sequential)]
public struct ScanResult
{
    public ulong Added;
    public ulong Updated;
    public ulong Skipped;
    public ulong Missing;
}
