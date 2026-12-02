using System;
using Microsoft.UI.Dispatching;

namespace NopeMusic.App.Services;

/// <summary>
/// Debounces settings writes: every <see cref="Schedule"/> restarts the delay,
/// so only the last change inside the window reaches the save callback.
/// </summary>
internal sealed class SaveScheduler : IDisposable
{
    private readonly DispatcherQueueTimer _timer;
    private readonly Action _save;
    private bool _disposed;

    public SaveScheduler(DispatcherQueue queue, TimeSpan delay, Action save)
    {
        _save = save;
        _timer = queue.CreateTimer();
        _timer.Interval = delay;
        _timer.IsRepeating = false;
        _timer.Tick += (_, _) =>
        {
            _timer.Stop();
            _save();
        };
    }

    public void Schedule()
    {
        if (_disposed)
        {
            return;
        }
        _timer.Stop();
        _timer.Start();
    }

    public void Stop() => _timer.Stop();

    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        _disposed = true;
        _timer.Stop();
    }
}
