using System;
using System.Collections.Generic;
using System.Linq;

namespace NopeMusic.App.Models;

/// <summary>
/// The queue order the shell keeps in memory. The core owns playback; this
/// mirrors its order so the next-track label and the saved queue agree with
/// what will actually play. The played path is always at <see cref="Index"/>.
/// </summary>
internal sealed class QueueState
{
    private readonly List<string> _paths = new();

    public IReadOnlyList<string> Paths => _paths;

    public int Count => _paths.Count;

    public bool IsEmpty => _paths.Count == 0;

    /// <summary>Index of the playing path, or -1 when nothing is playing.</summary>
    public int Index { get; private set; } = -1;

    /// <summary>The path after the current one, or null at the end.</summary>
    public string? NextPath =>
        Index >= 0 && Index + 1 < _paths.Count ? _paths[Index + 1] : null;

    public void Clear()
    {
        _paths.Clear();
        Index = -1;
    }

    /// <summary>Rebuilds the queue so it starts at <paramref name="startIndex"/>
    /// and wraps around; the playing path ends up first.</summary>
    public void Reset(IReadOnlyList<string> paths, int startIndex)
    {
        if (paths.Count == 0)
        {
            return;
        }
        var start = startIndex < 0 || startIndex >= paths.Count ? 0 : startIndex;
        _paths.Clear();
        for (var i = 0; i < paths.Count; i++)
        {
            _paths.Add(paths[(start + i) % paths.Count]);
        }
        Index = 0;
    }

    /// <summary>Adopts a queue restored from settings, playing from its head.</summary>
    public void Restore(IEnumerable<string> paths)
    {
        _paths.Clear();
        _paths.AddRange(paths);
        Index = 0;
    }

    /// <summary>Replaces the queue with a single path, used when the core
    /// reports a track the shell never queued.</summary>
    public void SetSingle(string path)
    {
        _paths.Clear();
        _paths.Add(path);
        Index = 0;
    }

    public void Append(IEnumerable<string> paths) => _paths.AddRange(paths);

    /// <summary>Inserts right after the playing path, matching the core's
    /// "play next" order.</summary>
    public void InsertAfterCurrent(IEnumerable<string> paths)
    {
        var insert = Math.Clamp(Index + 1, 0, _paths.Count);
        _paths.InsertRange(insert, paths);
    }

    /// <summary>Points the index at <paramref name="path"/> when it is already
    /// queued; returns false without touching the index when it is not.</summary>
    public bool TrySelect(string path)
    {
        var index = _paths.FindIndex(item =>
            string.Equals(item, path, StringComparison.OrdinalIgnoreCase));
        if (index < 0)
        {
            return false;
        }
        Index = index;
        return true;
    }

    /// <summary>The queue in save order: the playing path first, then the rest.</summary>
    public List<string> OrderedFromCurrent()
    {
        if (_paths.Count == 0)
        {
            return new List<string>();
        }
        var start = Math.Clamp(Index < 0 ? 0 : Index, 0, _paths.Count - 1);
        return _paths.Skip(start).Concat(_paths.Take(start)).ToList();
    }
}
