using System;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;

namespace NopeMusic.App.Native;

internal static unsafe partial class NativeMethods
{
    private const string LibraryName = "nope_music";

    [LibraryImport(LibraryName, EntryPoint = "nope_music_abi_version")]
    internal static partial int AbiVersion();

    // The core returns a pointer to static storage, so marshal it by hand
    // instead of letting the interop layer guess at ownership.
    [LibraryImport(LibraryName, EntryPoint = "nope_music_version_string")]
    private static partial IntPtr VersionStringPointer();

    internal static string VersionString()
    {
        var pointer = VersionStringPointer();
        return pointer == IntPtr.Zero
            ? string.Empty
            : Marshal.PtrToStringUTF8(pointer) ?? string.Empty;
    }

    [LibraryImport(LibraryName, EntryPoint = "nope_music_status_message")]
    private static partial IntPtr StatusMessagePointer(int status);

    internal static string StatusMessage(int status)
    {
        var pointer = StatusMessagePointer(status);
        return pointer == IntPtr.Zero
            ? $"status {status}"
            : Marshal.PtrToStringUTF8(pointer) ?? $"status {status}";
    }

    // ---- Player -----------------------------------------------------------

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_open")]
    internal static partial IntPtr PlayerOpen();

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_close")]
    internal static partial void PlayerClose(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_set_queue")]
    private static partial int PlayerSetQueueRaw(IntPtr player, IntPtr paths,
                                                 UIntPtr count);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_play")]
    internal static partial int PlayerPlay(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_pause")]
    internal static partial int PlayerPause(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_stop")]
    internal static partial int PlayerStop(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_next")]
    internal static partial int PlayerNext(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_previous")]
    internal static partial int PlayerPrevious(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_seek")]
    internal static partial int PlayerSeek(IntPtr player, long positionMs);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_position_ms")]
    internal static partial int PlayerPositionMs(IntPtr player, out long positionMs);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_duration_ms")]
    internal static partial int PlayerDurationMs(IntPtr player, out long durationMs);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_set_volume")]
    internal static partial int PlayerSetVolume(IntPtr player, int volume);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_set_muted")]
    internal static partial int PlayerSetMuted(IntPtr player, int muted);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_set_repeat_mode")]
    internal static partial int PlayerSetRepeatMode(IntPtr player, int mode);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_state")]
    internal static partial int PlayerState(IntPtr player);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_has_device")]
    internal static partial int PlayerHasDevice(IntPtr player, out int hasDevice);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_player_set_event_callback")]
    private static partial int PlayerSetEventCallbackRaw(IntPtr player,
                                                        IntPtr callback,
                                                        IntPtr userData);

    internal static int PlayerSetQueue(IntPtr player, string[] paths)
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
                return PlayerSetQueueRaw(player, handle.AddrOfPinnedObject(),
                                         (UIntPtr)paths.Length);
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
    }

    [LibraryImport(LibraryName, EntryPoint = "nope_music_library_open",
        StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int LibraryOpen(string databasePath,
                                            out IntPtr library);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_library_close")]
    internal static partial void LibraryClose(IntPtr library);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_library_set_cache_dir",
        StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int LibrarySetCacheDir(IntPtr library,
                                                   string cacheDir);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_library_scan",
        StringMarshalling = StringMarshalling.Utf8)]
    internal static partial int LibraryScan(IntPtr library, string rootPath,
                                            out ScanResult result);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_library_track_count")]
    internal static partial int LibraryTrackCount(IntPtr library,
                                                  out ulong count);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_library_query_tracks")]
    internal static partial int LibraryQueryTracks(IntPtr library, ulong offset,
                                                   uint limit,
                                                   [Out] TrackInfo[] tracks,
                                                   uint capacity,
                                                   out uint written);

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

    [LibraryImport(LibraryName, EntryPoint = "nope_music_library_query_albums")]
    internal static partial int LibraryQueryAlbums(IntPtr library, ulong offset,
                                                   uint limit,
                                                   [Out] AlbumInfo[] albums,
                                                   uint capacity,
                                                   out uint written);

    [LibraryImport(LibraryName, EntryPoint = "nope_music_library_query_artists")]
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

[StructLayout(LayoutKind.Sequential)]
public struct ScanResult
{
    public ulong Added;
    public ulong Updated;
    public ulong Skipped;
    public ulong Missing;
}
