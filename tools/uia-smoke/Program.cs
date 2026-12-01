using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;
using System.Windows.Automation;

namespace UiaSmoke;

internal static class Program
{
    private const uint LeftDown = 0x0002;
    private const uint LeftUp = 0x0004;
    private const uint WmClose = 0x0010;

    [DllImport("user32.dll")]
    private static extern bool SetForegroundWindow(IntPtr window);

    [DllImport("user32.dll")]
    private static extern IntPtr GetForegroundWindow();

    [DllImport("user32.dll")]
    private static extern uint GetWindowThreadProcessId(IntPtr window,
                                                        out uint processId);

    [DllImport("user32.dll")]
    private static extern bool AttachThreadInput(uint attach, uint attachTo,
                                                 bool attachFlag);

    [DllImport("user32.dll")]
    private static extern bool BringWindowToTop(IntPtr window);

    [DllImport("user32.dll")]
    private static extern IntPtr SetFocus(IntPtr window);

    [DllImport("user32.dll")]
    private static extern bool ShowWindow(IntPtr window, int command);

    [DllImport("kernel32.dll")]
    private static extern uint GetCurrentThreadId();

    [DllImport("user32.dll")]
    private static extern bool SetCursorPos(int x, int y);

    [DllImport("user32.dll")]
    private static extern void mouse_event(uint flags, uint dx, uint dy,
                                           uint data, UIntPtr extraInfo);

    [DllImport("user32.dll")]
    private static extern bool PostMessageW(IntPtr window, uint message,
                                            IntPtr wParam, IntPtr lParam);

    private static int Main(string[] args)
    {
        if (args.Length < 1)
        {
            Console.Error.WriteLine("usage: UiaSmoke <NopeMusic.App.exe>");
            return 2;
        }

        var executable = Path.GetFullPath(args[0]);
        if (!File.Exists(executable))
        {
            Console.Error.WriteLine($"app not found: {executable}");
            return 2;
        }

        using var process = Process.Start(new ProcessStartInfo(executable)
        {
            UseShellExecute = false,
            WorkingDirectory = Path.GetDirectoryName(executable)!
        });
        if (process is null)
        {
            return 2;
        }

        try
        {
            var window = WaitForWindow(process.Id, 40);
            if (window is null)
            {
                return Fail("main window not found");
            }
            process.Refresh();
            ForceForeground(process.MainWindowHandle);

            var list = WaitForElement(window, "TrackList", 40);
            if (list is null)
            {
                return Fail("track list missing");
            }
            var item = WaitForChild(list, ControlType.ListItem, 40);
            if (item is null)
            {
                return Fail("track list is empty");
            }

            Console.WriteLine(
                $"item='{item.Current.Name}' rect={item.Current.BoundingRectangle}");

            var title = WaitForElement(window, "CurrentTitle", 10);
            if (title is null)
            {
                return Fail("current title missing");
            }

            // A window that has just been built and launched is often not
            // allowed to take the foreground yet, so the first click lands on
            // whatever is on top. Retry instead of failing the whole run.
            var started = false;
            for (var attempt = 1; attempt <= 4 && !started; attempt++)
            {
                ForceForeground(process.MainWindowHandle);
                Thread.Sleep(300);
                Select(item);
                Thread.Sleep(100);
                DoubleClick(item);
                started = WaitForTitle(title, attempt == 1 ? 4 : 6);
                if (!started)
                {
                    Console.WriteLine($"attempt {attempt} did not start playback");
                }
            }
            if (!started)
            {
                var status = WaitForElement(window, "StatusText", 2);
                Console.Error.WriteLine(
                    $"title='{title.Current.Name}' status='{status?.Current.Name}' " +
                    $"foreground={GetForegroundWindow() == process.MainWindowHandle}");
                return Fail("playback did not start");
            }

            var position = WaitForElement(window, "PositionText", 5);
            if (position is null)
            {
                return Fail("position text missing");
            }
            if (!WaitForChange(position, 3500))
            {
                return Fail("position did not advance");
            }

            var playPause = WaitForElement(window, "PlayPauseButton", 5);
            if (playPause is null || !Invoke(playPause))
            {
                return Fail("play button not invokable");
            }
            Thread.Sleep(800);
            var pausedValue = position.Current.Name;
            Thread.Sleep(1500);
            if (position.Current.Name != pausedValue)
            {
                return Fail("position advanced while paused");
            }

            if (!Invoke(playPause))
            {
                return Fail("resume failed");
            }
            if (!WaitForChange(position, 2500))
            {
                return Fail("position did not resume");
            }

            var handle = new IntPtr(window.Current.NativeWindowHandle);
            PostMessageW(handle, WmClose, IntPtr.Zero, IntPtr.Zero);
            Thread.Sleep(1500);
            if (process.HasExited)
            {
                return Fail("window closed instead of hiding");
            }

            Console.WriteLine("PASS");
            return 0;
        }
        catch (Exception exception)
        {
            return Fail(exception.ToString());
        }
        finally
        {
            if (!process.HasExited)
            {
                process.Kill(true);
            }
        }
    }

    private static AutomationElement? WaitForWindow(int processId, int seconds)
    {
        var condition = new PropertyCondition(
            AutomationElement.ProcessIdProperty, processId);
        var deadline = DateTime.UtcNow.AddSeconds(seconds);
        while (DateTime.UtcNow < deadline)
        {
            try
            {
                var element = AutomationElement.RootElement.FindFirst(
                    TreeScope.Children, condition);
                if (element is not null &&
                    !string.IsNullOrEmpty(element.Current.Name))
                {
                    return element;
                }
            }
            catch (ElementNotAvailableException)
            {
                // Window is still being created.
            }
            Thread.Sleep(300);
        }
        return null;
    }

    private static AutomationElement? WaitForElement(AutomationElement root,
                                                     string automationId,
                                                     int seconds)
    {
        var condition = new PropertyCondition(
            AutomationElement.AutomationIdProperty, automationId);
        var deadline = DateTime.UtcNow.AddSeconds(seconds);
        while (DateTime.UtcNow < deadline)
        {
            try
            {
                var element = root.FindFirst(TreeScope.Descendants, condition);
                if (element is not null)
                {
                    return element;
                }
            }
            catch (ElementNotAvailableException)
            {
                // The tree can be rebuilt while the library loads.
            }
            Thread.Sleep(300);
        }
        return null;
    }

    private static AutomationElement? WaitForChild(AutomationElement root,
                                                   ControlType type,
                                                   int seconds)
    {
        var condition = new PropertyCondition(
            AutomationElement.ControlTypeProperty, type);
        var deadline = DateTime.UtcNow.AddSeconds(seconds);
        while (DateTime.UtcNow < deadline)
        {
            try
            {
                var element = root.FindFirst(TreeScope.Descendants, condition);
                if (element is not null)
                {
                    return element;
                }
            }
            catch (ElementNotAvailableException)
            {
                // Keep waiting for the list to populate.
            }
            Thread.Sleep(300);
        }
        return null;
    }

    private static void ForceForeground(IntPtr window)
    {
        ShowWindow(window, 9);
        var foreground = GetForegroundWindow();
        var foregroundThread = GetWindowThreadProcessId(foreground, out _);
        var currentThread = GetCurrentThreadId();
        var attached = backgroundThreadAttached(foregroundThread, currentThread);
        SetForegroundWindow(window);
        BringWindowToTop(window);
        SetFocus(window);
        if (attached)
        {
            AttachThreadInput(currentThread, foregroundThread, false);
        }
        Console.WriteLine($"foreground={GetForegroundWindow() == window}");
    }

    private static bool backgroundThreadAttached(uint foregroundThread,
                                                 uint currentThread)
    {
        if (foregroundThread == 0 || foregroundThread == currentThread)
        {
            return false;
        }
        return AttachThreadInput(currentThread, foregroundThread, true);
    }

    private static void Select(AutomationElement element)
    {
        try
        {
            if (element.TryGetCurrentPattern(SelectionItemPattern.Pattern,
                                             out var pattern) &&
                pattern is SelectionItemPattern selection)
            {
                selection.Select();
            }
        }
        catch (ElementNotAvailableException)
        {
            // Selection is best effort; the double click still runs.
        }
    }

    private static void DoubleClick(AutomationElement element)
    {
        var rectangle = element.Current.BoundingRectangle;
        var x = (int)(rectangle.Left + rectangle.Width / 2);
        var y = (int)(rectangle.Top + rectangle.Height / 2);
        SetCursorPos(x, y);
        Thread.Sleep(100);
        for (var click = 0; click < 2; ++click)
        {
            mouse_event(LeftDown, 0, 0, 0, UIntPtr.Zero);
            mouse_event(LeftUp, 0, 0, 0, UIntPtr.Zero);
            Thread.Sleep(80);
        }
    }

    private static bool WaitForTitle(AutomationElement title, int seconds)
    {
        var deadline = DateTime.UtcNow.AddSeconds(seconds);
        while (DateTime.UtcNow < deadline)
        {
            try
            {
                var name = title.Current.Name;
                if (!string.IsNullOrWhiteSpace(name) &&
                    name != "未在播放" && name != "Nothing playing")
                {
                    return true;
                }
            }
            catch (ElementNotAvailableException)
            {
                return false;
            }
            Thread.Sleep(200);
        }
        return false;
    }

    private static bool WaitForChange(AutomationElement element, int seconds)
    {
        string baseline;
        try
        {
            baseline = element.Current.Name;
        }
        catch (ElementNotAvailableException)
        {
            return false;
        }

        var deadline = DateTime.UtcNow.AddSeconds(seconds);
        while (DateTime.UtcNow < deadline)
        {
            Thread.Sleep(200);
            try
            {
                if (element.Current.Name != baseline)
                {
                    return true;
                }
            }
            catch (ElementNotAvailableException)
            {
                return false;
            }
        }
        return false;
    }

    private static bool Invoke(AutomationElement element)
    {
        try
        {
            if (element.TryGetCurrentPattern(InvokePattern.Pattern,
                                             out var pattern) &&
                pattern is InvokePattern invoke)
            {
                invoke.Invoke();
                return true;
            }
        }
        catch (ElementNotAvailableException)
        {
            return false;
        }
        return false;
    }

    private static int Fail(string message)
    {
        Console.Error.WriteLine("FAIL: " + message);
        return 1;
    }
}
