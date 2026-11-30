using System;
using System.IO;
using Microsoft.UI.Dispatching;

namespace NopeMusic.App.Services;

public sealed class FolderMonitorService : IDisposable
{
    private const int DebounceSeconds = 2;

    private readonly DispatcherQueueTimer _timer;
    private FileSystemWatcher? _watcher;
    private bool _dirty;

    public FolderMonitorService(DispatcherQueue dispatcher)
    {
        _timer = dispatcher.CreateTimer();
        _timer.Interval = TimeSpan.FromSeconds(DebounceSeconds);
        _timer.IsRepeating = false;
        _timer.Tick += (_, _) => Flush();
    }

    public event Action? Changed;

    public void SetRoot(string path)
    {
        DisposeWatcher();
        if (string.IsNullOrEmpty(path) || !Directory.Exists(path))
        {
            return;
        }

        _watcher = new FileSystemWatcher(path)
        {
            IncludeSubdirectories = true,
            NotifyFilter = NotifyFilters.FileName | NotifyFilters.DirectoryName |
                           NotifyFilters.LastWrite | NotifyFilters.Size,
            InternalBufferSize = 64 * 1024
        };
        _watcher.Created += OnChanged;
        _watcher.Changed += OnChanged;
        _watcher.Deleted += OnChanged;
        _watcher.Renamed += OnRenamed;
        _watcher.Error += (_, _) => MarkDirty();
        _watcher.EnableRaisingEvents = true;
    }

    public void Pause()
    {
        if (_watcher is not null)
        {
            _watcher.EnableRaisingEvents = false;
        }
    }

    public void Resume()
    {
        if (_watcher is not null)
        {
            _watcher.EnableRaisingEvents = true;
        }
        if (_dirty)
        {
            _timer.Stop();
            _timer.Start();
        }
    }

    private void OnChanged(object sender, FileSystemEventArgs args) => MarkDirty();

    private void OnRenamed(object sender, RenamedEventArgs args) => MarkDirty();

    private void MarkDirty()
    {
        _dirty = true;
        _timer.Stop();
        _timer.Start();
    }

    private void Flush()
    {
        if (!_dirty)
        {
            return;
        }
        _dirty = false;
        Changed?.Invoke();
    }

    private void DisposeWatcher()
    {
        if (_watcher is null)
        {
            return;
        }
        _watcher.EnableRaisingEvents = false;
        _watcher.Dispose();
        _watcher = null;
    }

    public void Dispose()
    {
        _timer.Stop();
        DisposeWatcher();
    }
}
