using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.RegularExpressions;
using System.Threading;
using System.Windows.Automation;

namespace PerfRunner;

// Drives the WinUI shell through UIA and reports the numbers defined in
// CRAFTS.md 8.6. Prints one JSON object on stdout so perf-bench.ps1 only
// has to parse values, never text.
internal static class Program
{
    private const uint LeftDown = 0x0002;
    private const uint LeftUp = 0x0004;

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

    private static readonly StringBuilder Json = new();

    private static int Main(string[] args)
    {
        if (args.Length < 4)
        {
            Console.Error.WriteLine(
                "usage: PerfRunner cold|play <app.exe> <seconds> <timeout>");
            return 2;
        }

        var mode = args[0];
        var executable = Path.GetFullPath(args[1]);
        var timeout = int.Parse(args[3], CultureInfo.InvariantCulture);
        // select mode takes a zero based tab index and a dwell time.
        var tab = mode == "select"
            ? int.Parse(args[2], CultureInfo.InvariantCulture)
            : 0;
        var dwell = mode == "select"
            ? int.Parse(args[3], CultureInfo.InvariantCulture)
            : 0;
        var seconds = mode == "select"
            ? 0
            : int.Parse(args[2], CultureInfo.InvariantCulture);

        if (!File.Exists(executable))
        {
            return Fail(mode, $"app not found: {executable}");
        }
        if (mode is not ("cold" or "play" or "layout" or "select"))
        {
            return Fail(mode, $"unknown mode: {mode}");
        }

        try
        {
            return mode switch
            {
                "cold" => RunCold(executable, seconds, timeout),
                "play" => RunPlay(executable, seconds, timeout),
                "layout" => RunLayout(executable, timeout),
                "select" => RunSelect(executable, tab, dwell),
                _ => Fail(mode, $"unknown mode: {mode}")
            };
        }
        catch (Exception exception)
        {
            return Fail(mode, exception.Message);
        }
    }

    // Selects a tab and keeps the window open long enough for an external
    // screenshot to be taken, then closes it.
    private static int RunSelect(string executable, int tab, int dwellSeconds)
    {
        using var process = Start(executable);
        if (process is null)
        {
            return Fail("select", "process did not start");
        }

        try
        {
            var window = WaitForWindow(process, 60);
            if (window is null)
            {
                return Fail("select", "main window not found");
            }
            if (WaitForElement(window, "TrackList", 60) is null)
            {
                return Fail("select", "track list missing");
            }

            var selected = false;
            var index = 0;
            var tabs = window.FindAll(TreeScope.Descendants,
                new PropertyCondition(AutomationElement.ControlTypeProperty,
                                      ControlType.TabItem));
            foreach (AutomationElement element in tabs)
            {
                if (index != tab)
                {
                    ++index;
                    continue;
                }
                if (element.TryGetCurrentPattern(SelectionItemPattern.Pattern,
                                                 out var pattern) &&
                    pattern is SelectionItemPattern item)
                {
                    item.Select();
                    selected = true;
                }
                break;
            }
            if (!selected)
            {
                return Fail("select", $"tab index not found: {tab}");
            }

            Thread.Sleep(Math.Max(dwellSeconds, 1) * 1000);
            WriteJson("select");
            Add("tab", tab);
            Add("ok", true);
            Flush();
            return 0;
        }
        finally
        {
            Kill(process);
        }
    }

    // Dumps the geometry of the named controls so a layout change can be
    // checked without a screenshot: everything has to sit inside the window
    // and the rows have to stay in order.
    private static int RunLayout(string executable, int timeout)
    {
        using var process = Start(executable);
        if (process is null)
        {
            return Fail("layout", "process did not start");
        }

        try
        {
            var window = WaitForWindow(process, timeout);
            if (window is null)
            {
                return Fail("layout", "main window not found");
            }
            if (WaitForElement(window, "TrackList", timeout) is not null)
            {
                var list = WaitForElement(window, "TrackList", timeout);
                if (list is not null)
                {
                    WaitForChild(list, ControlType.ListItem, timeout);
                }
            }
            else
            {
                return Fail("layout", "track list missing");
            }
            Thread.Sleep(500);

            var ids = new[]
            {
                "ScanButton", "SearchBox", "CountText", "SettingsButton",
                "MiniButton", "StatusText", "TrackList", "CurrentTitle",
                "PreviousButton", "PlayPauseButton", "NextButton",
                "MuteButton", "VolumeSlider", "ModeCombo", "PositionSlider",
                "PositionText"
            };

            WriteJson("layout");
            AppendPair("window", Rect(window));
            foreach (var id in ids)
            {
                var element = WaitForElement(window, id, 2);
                if (element is not null)
                {
                    AppendPair(id, Rect(element));
                }
            }
            Add("ok", true);
            Flush();
            return 0;
        }
        finally
        {
            Kill(process);
        }
    }

    private static string Rect(AutomationElement element)
    {
        var rect = element.Current.BoundingRectangle;
        return string.Format(
            CultureInfo.InvariantCulture,
            "{{\"x\":{0:0},\"y\":{1:0},\"w\":{2:0},\"h\":{3:0}}}",
            rect.X, rect.Y, rect.Width, rect.Height);
    }

    private static int RunCold(string executable, int idleSeconds, int timeout)
    {
        var logOffset = CurrentLogLength();
        var stopwatch = Stopwatch.StartNew();
        using var process = Start(executable);
        if (process is null)
        {
            return Fail("cold", "process did not start");
        }

        try
        {
            var window = WaitForWindow(process, timeout);
            if (window is null)
            {
                return Fail("cold", "main window not found", stopwatch);
            }
            var windowMs = stopwatch.Elapsed.TotalMilliseconds;
            ForceForeground(process);

            var list = WaitForElement(window, "TrackList", timeout);
            if (list is null)
            {
                return Fail("cold", "track list missing", stopwatch);
            }
            var listMs = stopwatch.Elapsed.TotalMilliseconds;
            var item = WaitForChild(list, ControlType.ListItem, timeout);
            if (item is null)
            {
                return Fail("cold", "track list is empty; seed the library first",
                            stopwatch);
            }

            stopwatch.Stop();
            var coldMs = stopwatch.Elapsed.TotalMilliseconds;

            // The shell logs its own startup phases; those numbers are taken
            // inside the process and are far less noisy than UIA polling.
            var inAppTracksMs = ReadLogValue(
                "startup tracks ready .*? ms=(\\d+)", 2000, logOffset);
            var inAppViewsMs = ReadLogValue(
                "startup views ready .*? ms=(\\d+)", 2000, logOffset);
            var tracksPhaseMs = ReadLogValue(
                "startup tracks ready .*?phase_ms=(\\d+)", 500, logOffset);
            var viewsPhaseMs = ReadLogValue(
                "startup views ready .*?phase_ms=(\\d+)", 500, logOffset);

            // Let startup work (library load, silent rescan, GC) settle, then
            // sample the idle state on a quiet window.
            var settleSeconds = Math.Max(idleSeconds, 0);
            var sampleSeconds = Math.Min(5, settleSeconds);
            if (settleSeconds > sampleSeconds)
            {
                Thread.Sleep((settleSeconds - sampleSeconds) * 1000);
            }
            var idleCpu = SampleCpuPercent(process, sampleSeconds,
                                           out var idleWorkingSet,
                                           out var idlePrivate);

            WriteJson("cold");
            Add("coldStartMs", coldMs);
            Add("windowMs", windowMs);
            Add("listMs", listMs);
            if (inAppTracksMs.HasValue)
            {
                Add("inAppTracksMs", inAppTracksMs.Value);
            }
            if (inAppViewsMs.HasValue)
            {
                Add("inAppViewsMs", inAppViewsMs.Value);
            }
            if (tracksPhaseMs.HasValue)
            {
                Add("tracksPhaseMs", tracksPhaseMs.Value);
            }
            if (viewsPhaseMs.HasValue)
            {
                Add("viewsPhaseMs", viewsPhaseMs.Value);
            }
            Add("idleWorkingSetMb", idleWorkingSet);
            Add("idlePrivateMb", idlePrivate);
            Add("idleCpuPercent", idleCpu);
            Add("cores", Environment.ProcessorCount);
            Add("ok", true);
            Flush();
            return 0;
        }
        finally
        {
            Kill(process);
        }
    }

    private static int RunPlay(string executable, int playSeconds, int timeout)
    {
        var stopwatch = Stopwatch.StartNew();
        using var process = Start(executable);
        if (process is null)
        {
            return Fail("play", "process did not start");
        }

        try
        {
            var window = WaitForWindow(process, timeout);
            if (window is null)
            {
                return Fail("play", "main window not found");
            }
            ForceForeground(process);

            var list = WaitForElement(window, "TrackList", timeout);
            if (list is null)
            {
                return Fail("play", "track list missing");
            }
            var item = WaitForChild(list, ControlType.ListItem, timeout);
            if (item is null)
            {
                return Fail("play", "track list is empty; seed the library first");
            }

            var startupReadyMs = stopwatch.Elapsed.TotalMilliseconds;

            var title = WaitForElement(window, "CurrentTitle", 5);
            if (title is null)
            {
                return Fail("play", "current title text missing");
            }

            // Select first: a window that just appeared swallows the first
            // click while it activates, and the handler needs a selected row.
            ForceForeground(process);
            Thread.Sleep(500);
            Select(item);
            Thread.Sleep(150);

            var clicked = false;
            var playbackStartMs = 0.0;
            var attempts = 0;
            while (!clicked && attempts < 4)
            {
                ++attempts;
                var click = Stopwatch.StartNew();
                ForceForeground(process);
                DoubleClick(item);
                clicked = WaitForTitle(title, attempts == 1 ? 4 : 6);
                if (clicked)
                {
                    playbackStartMs = click.Elapsed.TotalMilliseconds;
                    break;
                }
                Log($"play attempt {attempts} failed; " +
                    $"foreground={GetForegroundWindow() == process.MainWindowHandle} " +
                    $"focusedPid={FocusedProcessId()} item={SafeRect(item)}");
                Select(item);
                Thread.Sleep(400);
            }
            if (!clicked)
            {
                var status = WaitForElement(window, "StatusText", 2);
                return Fail("play",
                    $"playback did not start after {attempts} attempts; " +
                    $"title='{SafeName(title)}' status='{SafeName(status)}'");
            }

            var position = WaitForElement(window, "PositionText", 5);
            if (position is null)
            {
                return Fail("play", "position text missing");
            }
            if (!WaitForChange(position, 5000))
            {
                return Fail("play", "position did not advance");
            }

            // Give the decoder and the output thread a steady state before
            // sampling; the first buffers are the expensive ones.
            Thread.Sleep(1000);
            var baseline = position.Current.Name;
            var cpu = SampleCpuPercent(process, Math.Max(playSeconds, 1),
                                       out var workingSet, out var privateBytes);

            if (position.Current.Name == baseline)
            {
                return Fail("play", "playback stopped during the sample");
            }

            WriteJson("play");
            Add("startupReadyMs", startupReadyMs);
            Add("playbackStartMs", playbackStartMs);
            Add("playbackCpuPercent", cpu);
            Add("playbackWorkingSetMb", workingSet);
            Add("playbackPrivateMb", privateBytes);
            Add("cores", Environment.ProcessorCount);
            Add("ok", true);
            Flush();
            return 0;
        }
        finally
        {
            Kill(process);
        }
    }

    private static Process? Start(string executable)
    {
        return Process.Start(new ProcessStartInfo(executable)
        {
            UseShellExecute = false,
            WorkingDirectory = Path.GetDirectoryName(executable)!
        });
    }

    private static AutomationElement? WaitForWindow(Process process, int timeout)
    {
        var condition = new PropertyCondition(
            AutomationElement.ProcessIdProperty, process.Id);
        var deadline = DateTime.UtcNow.AddSeconds(timeout);
        while (DateTime.UtcNow < deadline)
        {
            if (process.HasExited)
            {
                throw new InvalidOperationException(
                    "the shell exited during startup; another instance may be " +
                    "running and swallowing the launch");
            }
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
                // The window is still being created.
            }
            Thread.Sleep(20);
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
                // The visual tree is rebuilt while the library loads.
            }
            Thread.Sleep(20);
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
            Thread.Sleep(20);
        }
        return null;
    }

    private static double SampleCpuPercent(Process process, int seconds,
                                           out double workingSetMb,
                                           out double privateMb)
    {
        var startCpu = process.TotalProcessorTime;
        var stopwatch = Stopwatch.StartNew();
        while (stopwatch.Elapsed.TotalSeconds < seconds && !process.HasExited)
        {
            Thread.Sleep(200);
            process.Refresh();
        }

        var elapsed = stopwatch.Elapsed.TotalMilliseconds;
        var delta = process.HasExited
            ? 0
            : (process.TotalProcessorTime - startCpu).TotalMilliseconds;

        process.Refresh();
        workingSetMb = process.HasExited
            ? 0
            : process.WorkingSet64 / (1024.0 * 1024.0);
        privateMb = process.HasExited
            ? 0
            : process.PrivateMemorySize64 / (1024.0 * 1024.0);
        return elapsed <= 0 ? 0 : delta / elapsed * 100.0;
    }

    private static void ForceForeground(Process process)
    {
        process.Refresh();
        var window = process.MainWindowHandle;
        if (window == IntPtr.Zero)
        {
            return;
        }
        ShowWindow(window, 9);
        var foreground = GetForegroundWindow();
        var foregroundThread = GetWindowThreadProcessId(foreground, out _);
        var currentThread = GetCurrentThreadId();
        var attached = foregroundThread != 0 && foregroundThread != currentThread &&
                       AttachThreadInput(currentThread, foregroundThread, true);
        SetForegroundWindow(window);
        BringWindowToTop(window);
        SetFocus(window);
        if (attached)
        {
            AttachThreadInput(currentThread, foregroundThread, false);
        }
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

    private static string SafeRect(AutomationElement element)
    {
        try
        {
            return element.Current.BoundingRectangle.ToString();
        }
        catch (ElementNotAvailableException)
        {
            return "<gone>";
        }
    }

    private static int FocusedProcessId()
    {
        try
        {
            return AutomationElement.FocusedElement.Current.ProcessId;
        }
        catch (ElementNotAvailableException)
        {
            return -1;
        }
    }

    private static void Log(string message)
    {
        Console.Error.WriteLine(message);
    }

    private static string LogPath => Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),
        "NopeMusic", "logs", "nopemusic.log");

    // Reads the most recent match of a log line written after logOffset, so a
    // previous launch in the same pass cannot answer for the current one.
    private static double? ReadLogValue(string pattern, int timeoutMs,
                                        long logOffset)
    {
        var deadline = DateTime.UtcNow.AddMilliseconds(timeoutMs);
        while (DateTime.UtcNow < deadline)
        {
            try
            {
                if (File.Exists(LogPath))
                {
                    using var stream = new FileStream(LogPath, FileMode.Open,
                                                      FileAccess.Read,
                                                      FileShare.ReadWrite);
                    using var reader = new StreamReader(stream);
                    var text = reader.ReadToEnd();
                    var start = text.Length < logOffset ? 0 : (int)logOffset;
                    var matches = Regex.Matches(text.Substring(start), pattern);
                    if (matches.Count > 0)
                    {
                        var value = matches[matches.Count - 1].Groups[1].Value;
                        if (double.TryParse(value, NumberStyles.Integer,
                                            CultureInfo.InvariantCulture,
                                            out var parsed))
                        {
                            return parsed;
                        }
                    }
                }
            }
            catch (IOException)
            {
                // The writer may be flushing; retry until the deadline.
            }
            Thread.Sleep(50);
        }
        return null;
    }

    private static long CurrentLogLength()
    {
        try
        {
            var info = new FileInfo(LogPath);
            return info.Exists ? info.Length : 0;
        }
        catch (IOException)
        {
            return 0;
        }
    }

    private static string SafeName(AutomationElement? element)
    {
        if (element is null)
        {
            return "<missing>";
        }
        try
        {
            return element.Current.Name;
        }
        catch (ElementNotAvailableException)
        {
            return "<gone>";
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
            Thread.Sleep(50);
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
            Thread.Sleep(100);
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

    private static void Kill(Process process)
    {
        try
        {
            if (!process.HasExited)
            {
                process.Kill(true);
                process.WaitForExit(5000);
            }
        }
        catch
        {
            // Best effort; the wrapper also kills leftovers.
        }
    }

    private static void WriteJson(string mode)
    {
        Json.Clear();
        Json.Append('{');
        AppendPair("mode", Quote(mode), first: true);
    }

    private static void Add(string key, double value)
    {
        AppendPair(key, value.ToString("0.###", CultureInfo.InvariantCulture));
    }

    private static void Add(string key, bool value)
    {
        AppendPair(key, value ? "true" : "false");
    }

    private static void AppendPair(string key, string raw, bool first = false)
    {
        if (!first)
        {
            Json.Append(',');
        }
        Json.Append('"').Append(Escape(key)).Append("\":").Append(raw);
    }

    private static void Flush()
    {
        Console.Out.WriteLine(Json.ToString() + "}");
    }

    private static string Quote(string text)
    {
        return "\"" + Escape(text) + "\"";
    }

    private static string Escape(string text)
    {
        var builder = new StringBuilder(text.Length);
        foreach (var character in text)
        {
            switch (character)
            {
                case '"': builder.Append("\\\""); break;
                case '\\': builder.Append("\\\\"); break;
                case '\r': builder.Append("\\r"); break;
                case '\n': builder.Append("\\n"); break;
                default: builder.Append(character); break;
            }
        }
        return builder.ToString();
    }

    private static int Fail(string mode, string message,
                            Stopwatch? stopwatch = null)
    {
        stopwatch?.Stop();
        WriteJson(mode);
        if (stopwatch is not null)
        {
            Add("elapsedMs", stopwatch.Elapsed.TotalMilliseconds);
        }
        AppendPair("error", Quote(message));
        Add("ok", false);
        Flush();
        Console.Error.WriteLine("FAIL: " + message);
        return 1;
    }
}
