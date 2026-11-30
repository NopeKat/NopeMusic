using System.Runtime.InteropServices;

namespace NopeMusic.App.Native;

internal static partial class NativeMethods
{
    private const string LibraryName = "nope_music";

    [LibraryImport(LibraryName, EntryPoint = "nope_music_abi_version")]
    internal static partial int AbiVersion();

    [LibraryImport(LibraryName, EntryPoint = "nope_music_version_string", StringMarshalling = StringMarshalling.Utf8)]
    [return: MarshalAs(UnmanagedType.LPStr)]
    internal static partial string VersionString();
}
