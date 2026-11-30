using System.Runtime.InteropServices;

namespace NopeMusic.App.Native;

internal static partial class NativeMethods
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
}
