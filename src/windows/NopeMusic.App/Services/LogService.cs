using System;
using System.Collections.Concurrent;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using NopeMusic.App.Native;

namespace NopeMusic.App.Services;

public sealed class LogService : IDisposable, LogRelay
{
    private const long MaxBytes = 2 * 1024 * 1024;
    private const int MaxBackups = 3;

    private readonly string _filePath;
    private readonly object _fileLock = new();
    private readonly BlockingCollection<string> _queue = new(2048);
    private readonly GCHandle _handle;
    private readonly Task _writer;
    private bool _disposed;

    public LogService()
    {
        var local = Environment.GetFolderPath(
            Environment.SpecialFolder.LocalApplicationData);
        var directory = Path.Combine(local, "NopeMusic", "logs");
        Directory.CreateDirectory(directory);
        _filePath = Path.Combine(directory, "nopemusic.log");
        RotateIfNeeded();

        _handle = GCHandle.Alloc(this);
        NativeMethods.SetLogCallback(GCHandle.ToIntPtr(_handle));
        _writer = Task.Run(WriteLoop);
    }

    public string FilePath => _filePath;

    public void Forward(int level, IntPtr message)
    {
        var text = message == IntPtr.Zero
            ? string.Empty
            : Marshal.PtrToStringUTF8(message) ?? string.Empty;
        Write(level, text);
    }

    public void Info(string message) => Write(1, message);

    public void Warn(string message) => Write(2, message);

    public void Error(string message) => Write(3, message);

    private void Write(int level, string message)
    {
        if (_disposed)
        {
            return;
        }
        var name = level switch
        {
            0 => "DEBUG",
            2 => "WARN",
            3 => "ERROR",
            _ => "INFO"
        };
        var line = $"{DateTime.Now:yyyy-MM-dd HH:mm:ss.fff} [{name}] {message}";
        try
        {
            _queue.TryAdd(line);
        }
        catch (InvalidOperationException)
        {
            // Shutdown raced with a late core message.
        }
    }

    private void WriteLoop()
    {
        foreach (var line in _queue.GetConsumingEnumerable())
        {
            try
            {
                lock (_fileLock)
                {
                    RotateIfNeeded();
                    File.AppendAllText(_filePath, line + Environment.NewLine,
                                       Encoding.UTF8);
                }
            }
            catch
            {
                // Logging must never take the application down.
            }
        }
    }

    private void RotateIfNeeded()
    {
        if (!File.Exists(_filePath))
        {
            return;
        }
        var info = new FileInfo(_filePath);
        if (info.Length < MaxBytes)
        {
            return;
        }

        for (var index = MaxBackups; index >= 1; --index)
        {
            var source = $"{_filePath}.{index}";
            if (!File.Exists(source))
            {
                continue;
            }
            if (index == MaxBackups)
            {
                File.Delete(source);
                continue;
            }
            File.Move(source, $"{_filePath}.{index + 1}", true);
        }
        File.Move(_filePath, _filePath + ".1", true);
    }

    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        _disposed = true;
        NativeMethods.ClearLogCallback();
        _queue.CompleteAdding();
        try
        {
            _writer.Wait(TimeSpan.FromSeconds(2));
        }
        catch
        {
            // Best effort flush.
        }
        if (_handle.IsAllocated)
        {
            _handle.Free();
        }
        _queue.Dispose();
    }
}
