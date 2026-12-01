using System;
using System.Runtime.InteropServices;

namespace NopeMusic.App.Native;

// Placement goes through Win32 because the shell restores its own remembered
// rectangle right around activation, which lands on top of any AppWindow move
// made before the window is shown.
internal static partial class WindowInterop
{
    internal const uint NoZOrder = 0x0004;
    internal const uint NoActivate = 0x0010;

    [LibraryImport("user32.dll")]
    internal static partial uint GetDpiForWindow(IntPtr hwnd);

    [LibraryImport("user32.dll")]
    [return: MarshalAs(UnmanagedType.Bool)]
    internal static partial bool SetWindowPos(
        IntPtr hwnd, IntPtr insertAfter, int x, int y, int width, int height, uint flags);
}
