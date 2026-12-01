using System.Diagnostics;
using System.Runtime.InteropServices;
using Microsoft.Graphics.Canvas;
using Windows.Graphics;
using Windows.Graphics.Capture;
using Windows.Graphics.DirectX;
using Windows.Graphics.DirectX.Direct3D11;
using WinRT;

namespace NopeCapture;

/// <summary>
/// Grabs one frame of a window with Windows.Graphics.Capture and writes it as a
/// PNG. Used to check what the shell actually looks like: colours, Mica,
/// glyphs and spacing cannot be verified from XAML or UI Automation alone.
/// </summary>
internal static class Program
{
    // IGraphicsCaptureItemInterop, the only way to get an item from an HWND.
    private const string InteropIid = "3628E81B-3CAC-4C60-B7F4-23CE0E0C3356";
    private const string ItemIid = "79C3F95B-31F7-4EC2-A464-632EF5D30760";

    [ComImport]
    [Guid(InteropIid)]
    [InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    private interface IGraphicsCaptureItemInterop
    {
        [PreserveSig]
        int CreateForWindow(IntPtr window, ref Guid iid, out IntPtr result);

        [PreserveSig]
        int CreateForMonitor(IntPtr monitor, ref Guid iid, out IntPtr result);
    }

    [DllImport("combase.dll", PreserveSig = true)]
    private static extern int RoGetActivationFactory(
        IntPtr activatableClassId, ref Guid iid, out IntPtr factory);

    [DllImport("combase.dll", PreserveSig = true)]
    private static extern int WindowsCreateString(
        [MarshalAs(UnmanagedType.LPWStr)] string sourceString, int length,
        out IntPtr hstring);

    [DllImport("combase.dll", PreserveSig = true)]
    private static extern int WindowsDeleteString(IntPtr hstring);

    private static int Main(string[] args)
    {
        var processName = Value(args, "--process") ?? "NopeMusic.App";
        var output = Value(args, "--out") ?? "capture.png";
        var delayMs = int.TryParse(Value(args, "--delay"), out var delay) ? delay : 800;
        var timeoutMs = int.TryParse(Value(args, "--timeout"), out var timeout)
            ? timeout
            : 10000;

        var hwnd = Value(args, "--hwnd") is { } raw
            ? (IntPtr)long.Parse(raw)
            : FindWindow(processName);
        if (hwnd == IntPtr.Zero)
        {
            Console.Error.WriteLine($"no window found for {processName}");
            return 1;
        }

        // Give the window a moment to finish animating or repainting.
        Thread.Sleep(delay);

        try
        {
            var direct3DDevice = CreateDirect3DDevice();
            using var device = CanvasDevice.CreateFromDirect3D11Device(
                direct3DDevice);
            var item = CreateItem(hwnd);
            var size = item.Size;
            Console.WriteLine($"window {size.Width}x{size.Height}");

            using var pool = Direct3D11CaptureFramePool.CreateFreeThreaded(
                direct3DDevice, DirectXPixelFormat.B8G8R8A8UIntNormalized,
                2, size);
            using var session = pool.CreateCaptureSession(item);
            try
            {
                // The yellow capture border belongs to the system, not the app.
                session.IsBorderRequired = false;
            }
            catch
            {
                // Older builds do not support turning it off.
            }

            using var frameReady = new ManualResetEventSlim(false);
            CanvasBitmap? bitmap = null;
            pool.FrameArrived += (sender, _) =>
            {
                using var frame = sender.TryGetNextFrame();
                if (frame is null)
                {
                    return;
                }
                bitmap ??= CanvasBitmap.CreateFromDirect3D11Surface(
                    device, frame.Surface);
                frameReady.Set();
            };

            session.StartCapture();
            if (!frameReady.Wait(timeoutMs) || bitmap is null)
            {
                Console.Error.WriteLine("no frame arrived");
                return 1;
            }

            var path = Path.GetFullPath(output);
            bitmap.SaveAsync(path, CanvasBitmapFileFormat.Png)
                .AsTask()
                .GetAwaiter()
                .GetResult();
            bitmap.Dispose();
            Console.WriteLine($"saved {path}");
            return 0;
        }
        catch (Exception exception)
        {
            Console.Error.WriteLine(exception);
            return 1;
        }
    }

    private static string? Value(string[] args, string name)
    {
        var index = Array.IndexOf(args, name);
        return index >= 0 && index + 1 < args.Length ? args[index + 1] : null;
    }

    private static IntPtr FindWindow(string processName)
    {
        var process = Process.GetProcessesByName(processName)
            .FirstOrDefault(candidate => candidate.MainWindowHandle != IntPtr.Zero);
        return process?.MainWindowHandle ?? IntPtr.Zero;
    }

    private const string DxgiDeviceIid = "54EC77FA-1377-44E6-8C32-88FD5F44C84C";

    [DllImport("d3d11.dll")]
    private static extern int D3D11CreateDevice(
        IntPtr adapter, int driverType, IntPtr software, uint flags,
        IntPtr featureLevels, uint featureLevelCount, uint sdkVersion,
        out IntPtr device, out int featureLevel, out IntPtr context);

    [DllImport("d3d11.dll")]
    private static extern int CreateDirect3D11DeviceFromDXGIDevice(
        IntPtr dxgiDevice, out IntPtr graphicsDevice);

    // Win2D wants a WinRT device, and the capture frame pool wants one too, so
    // the tool creates the D3D11 device itself instead of borrowing Win2D's.
    private static IDirect3DDevice CreateDirect3DDevice()
    {
        const int hardware = 1;
        const uint bgraSupport = 0x20;
        const uint sdkVersion = 7;

        var hr = D3D11CreateDevice(
            IntPtr.Zero, hardware, IntPtr.Zero, bgraSupport,
            IntPtr.Zero, 0, sdkVersion,
            out var d3dDevice, out _, out var context);
        Marshal.ThrowExceptionForHR(hr);

        var dxgiIid = new Guid(DxgiDeviceIid);
        Marshal.ThrowExceptionForHR(
            Marshal.QueryInterface(d3dDevice, ref dxgiIid, out var dxgiDevice));
        try
        {
            Marshal.ThrowExceptionForHR(
                CreateDirect3D11DeviceFromDXGIDevice(dxgiDevice, out var inspectable));
            try
            {
                return MarshalInterface<IDirect3DDevice>.FromAbi(inspectable);
            }
            finally
            {
                Marshal.Release(inspectable);
            }
        }
        finally
        {
            Marshal.Release(dxgiDevice);
            Marshal.Release(d3dDevice);
            if (context != IntPtr.Zero)
            {
                Marshal.Release(context);
            }
        }
    }

    private static GraphicsCaptureItem CreateItem(IntPtr hwnd)
    {
        var className = "Windows.Graphics.Capture.GraphicsCaptureItem";
        var created = WindowsCreateString(className, className.Length,
                                          out var hstring);
        Marshal.ThrowExceptionForHR(created);
        try
        {
            var interopIid = new Guid(InteropIid);
            Marshal.ThrowExceptionForHR(
                RoGetActivationFactory(hstring, ref interopIid, out var factory));
            var interop =
                (IGraphicsCaptureItemInterop)Marshal.GetObjectForIUnknown(factory);

            var itemIid = new Guid(ItemIid);
            Marshal.ThrowExceptionForHR(
                interop.CreateForWindow(hwnd, ref itemIid, out var item));
            try
            {
                return MarshalInterface<GraphicsCaptureItem>.FromAbi(item);
            }
            finally
            {
                Marshal.Release(item);
            }
        }
        finally
        {
            WindowsDeleteString(hstring);
        }
    }
}
