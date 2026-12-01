using System;
using System.Collections.Generic;
using System.IO;
using Microsoft.UI.Dispatching;

namespace NopeMusic.App.Services;

public sealed class FolderMonitorService : IDisposable
{
    private const int DebounceSeconds = 2;

    private readonly DispatcherQueueTimer _timer;
    private readonly List<FileSystemWatcher> _watchers = new();
    private bool _dirty;

    public FolderMonitorService(DispatcherQueue dispatcher)
    {
        _timer = dispatcher.CreateTimer();
        _timer.Interval = TimeSpan.FromSeconds(DebounceSeconds);
        _timer.IsRepeating = false;
        _timer.Tick += (_, _) => Flush();
    }

    public event Action? Changed;

    public void SetRoot(string path) => SetRoots(new[] { path });

    public void SetRoots(IEnumerable<string> paths)
    {
        DisposeWatcher();
        foreach (var path in paths)
        {
            if (string.IsNullOrEmpty(path) || !Directory.Exists(path))
            {
                continue;
            }

            FileSystemWatcher watcher;
            try
            {
                watcher = new FileSystemWatcher(path)
                {
                    IncludeSubdirectories = true,
                    NotifyFilter = NotifyFilters.FileName |
                                   NotifyFilters.DirectoryName |
                                   NotifyFilters.LastWrite |
                                   NotifyFilters.Size,
                    InternalBufferSize = 64 * 1024
                };
            }
            catch (Exception)
            {
                // A root that vanished or denies access simply stays unwatched.
                continue;
            }
            watcher.Created += OnChanged;
            watcher.Changed += OnChanged;
            watcher.Deleted += OnChanged;
            watcher.Renamed += OnRenamed;
            watcher.Error += (_, _) => MarkDirty();
            watcher.EnableRaisingEvents = true;
            _watchers.Add(watcher);
        }
    }

    public void Pause()
    {
        foreach (var watcher in _watchers)
        {
            watcher.EnableRaisingEvents = false;
        }
    }

    public void Resume()
    {
        foreach (var watcher in _watchers)
        {
            watcher.EnableRaisingEvents = true;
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
        foreach (var watcher in _watchers)
        {
            watcher.EnableRaisingEvents = false;
            watcher.Dispose();
        }
        _watchers.Clear();
    }

    public void Dispose()
    {
        _timer.Stop();
        DisposeWatcher();
    }
}
