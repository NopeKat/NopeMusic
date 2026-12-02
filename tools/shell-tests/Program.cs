using System;
using System.Collections.Generic;
using System.Linq;
using NopeMusic.App;
using NopeMusic.App.Models;

namespace NopeMusic.Tests;

/// <summary>
/// Self-written assertions for the UI-free shell logic, run manually with
/// <c>dotnet run --project tools/shell-tests</c>. No third-party framework and
/// no CI, matching the project test policy.
/// </summary>
internal static class Program
{
    private static int _failures;

    private static int Main()
    {
        ResetRotatesFromStart();
        ResetClampsOutOfRangeStart();
        ResetIgnoresEmptyInput();
        SetSingleReplacesQueue();
        AppendKeepsCurrentIndex();
        InsertAfterCurrentFollowsThePlayingTrack();
        InsertAfterCurrentOnEmptyQueueInsertsAtHead();
        TrySelectMatchesCaseInsensitively();
        TrySelectLeavesIndexWhenMissing();
        NextPathStopsAtQueueEnd();
        OrderedFromCurrentRotatesToHead();
        ClearResetsIndex();

        ContainsMatchesAnyCase();
        ContainsRejectsEmptyValues();
        IsLosslessAcceptsKnownExtensions();
        IsLosslessRejectsLossyAndEmpty();
        IsHighResolutionCoversDepthAndRate();

        SuppressorNestsScopes();
        SuppressorIgnoresStaleScopes();

        Console.WriteLine(_failures == 0
            ? "all checks passed"
            : $"{_failures} check(s) failed");
        return _failures == 0 ? 0 : 1;
    }

    private static void ResetRotatesFromStart()
    {
        var queue = new QueueState();
        queue.Reset(new[] { "a", "b", "c" }, 1);
        Check("reset rotates from start", Same(queue.Paths, "b", "c", "a"));
        Check("reset points at the first entry", queue.Index == 0);
    }

    private static void ResetClampsOutOfRangeStart()
    {
        var queue = new QueueState();
        queue.Reset(new[] { "a", "b" }, 7);
        Check("reset clamps a high start", Same(queue.Paths, "a", "b"));
        queue.Reset(new[] { "a", "b" }, -3);
        Check("reset clamps a negative start", Same(queue.Paths, "a", "b"));
    }

    private static void ResetIgnoresEmptyInput()
    {
        var queue = new QueueState();
        queue.Reset(new[] { "a" }, 0);
        queue.Reset(Array.Empty<string>(), 0);
        Check("reset keeps the queue on empty input", Same(queue.Paths, "a"));
    }

    private static void SetSingleReplacesQueue()
    {
        var queue = new QueueState();
        queue.Restore(new[] { "a", "b" });
        queue.SetSingle("c");
        Check("single path replaces the queue", Same(queue.Paths, "c"));
        Check("single path becomes current", queue.Index == 0);
    }

    private static void AppendKeepsCurrentIndex()
    {
        var queue = new QueueState();
        queue.Reset(new[] { "a", "b" }, 0);
        queue.TrySelect("b");
        queue.Append(new[] { "c" });
        Check("append keeps the current index", queue.Index == 1);
        Check("append keeps the order", Same(queue.Paths, "a", "b", "c"));
    }

    private static void InsertAfterCurrentFollowsThePlayingTrack()
    {
        var queue = new QueueState();
        queue.Reset(new[] { "a", "b", "c" }, 0);
        queue.TrySelect("b");
        queue.InsertAfterCurrent(new[] { "x", "y" });
        Check("insert lands after the current track",
              Same(queue.Paths, "a", "b", "x", "y", "c"));
    }

    private static void InsertAfterCurrentOnEmptyQueueInsertsAtHead()
    {
        var queue = new QueueState();
        queue.InsertAfterCurrent(new[] { "x" });
        Check("insert on an empty queue lands at the head",
              Same(queue.Paths, "x"));
    }

    private static void TrySelectMatchesCaseInsensitively()
    {
        var queue = new QueueState();
        queue.Reset(new[] { @"C:\Music\A.mp3", @"C:\Music\B.mp3" }, 0);
        Check("select ignores case", queue.TrySelect(@"c:\music\b.MP3"));
        Check("select updates the index", queue.Index == 1);
    }

    private static void TrySelectLeavesIndexWhenMissing()
    {
        var queue = new QueueState();
        queue.Reset(new[] { "a", "b" }, 0);
        queue.TrySelect("b");
        Check("select reports a miss", !queue.TrySelect("z"));
        Check("a miss keeps the old index", queue.Index == 1);
    }

    private static void NextPathStopsAtQueueEnd()
    {
        var queue = new QueueState();
        queue.Reset(new[] { "a", "b" }, 0);
        Check("next follows the current track", queue.NextPath == "b");
        queue.TrySelect("b");
        Check("next is empty at the end", queue.NextPath is null);
    }

    private static void OrderedFromCurrentRotatesToHead()
    {
        var queue = new QueueState();
        queue.Reset(new[] { "a", "b", "c", "d" }, 0);
        queue.TrySelect("c");
        Check("saved order starts at the current track",
              Same(queue.OrderedFromCurrent(), "c", "d", "a", "b"));
    }

    private static void ClearResetsIndex()
    {
        var queue = new QueueState();
        queue.Reset(new[] { "a" }, 0);
        queue.Clear();
        Check("clear empties the queue", queue.Count == 0 && queue.IsEmpty);
        Check("clear resets the index", queue.Index == -1);
        Check("clear drops the next path", queue.NextPath is null);
    }

    private static void ContainsMatchesAnyCase()
    {
        Check("contains matches a substring",
              TrackFilters.Contains("Hello World", "world"));
        Check("contains ignores case",
              TrackFilters.Contains("hello", "ELL"));
    }

    private static void ContainsRejectsEmptyValues()
    {
        // Callers trim and reject a blank search first, so an empty term never
        // reaches this predicate.
        Check("contains rejects an empty value",
              !TrackFilters.Contains(string.Empty, "a"));
        Check("contains accepts a one-character term",
              TrackFilters.Contains("abc", "b"));
    }

    private static void IsLosslessAcceptsKnownExtensions()
    {
        Check("lossless accepts flac", TrackFilters.IsLossless("x.FLAC"));
        Check("lossless accepts wav", TrackFilters.IsLossless("x.wav"));
        Check("lossless accepts aiff", TrackFilters.IsLossless("x.aiff"));
        Check("lossless accepts ape", TrackFilters.IsLossless("x.ape"));
    }

    private static void IsLosslessRejectsLossyAndEmpty()
    {
        Check("lossless rejects mp3", !TrackFilters.IsLossless("x.mp3"));
        Check("lossless rejects an empty path", !TrackFilters.IsLossless(string.Empty));
    }

    private static void IsHighResolutionCoversDepthAndRate()
    {
        Check("24 bit is high resolution",
              TrackFilters.IsHighResolution(24, 44100));
        Check("96 kHz is high resolution",
              TrackFilters.IsHighResolution(16, 96000));
        Check("16 bit 44.1 kHz is not high resolution",
              !TrackFilters.IsHighResolution(16, 44100));
    }

    private static void SuppressorNestsScopes()
    {
        var suppressor = new UiSuppressor();
        Check("handlers are active by default", !suppressor.IsSuppressed);
        using (var outer = suppressor.Begin())
        {
            using (var inner = suppressor.Begin())
            {
                Check("nested scopes keep the handlers off",
                      suppressor.IsSuppressed);
            }
            Check("an inner release keeps the outer scope",
                  suppressor.IsSuppressed);
        }
        Check("the last release re-enables the handlers",
              !suppressor.IsSuppressed);
    }

    private static void SuppressorIgnoresStaleScopes()
    {
        var suppressor = new UiSuppressor();
        var stale = suppressor.Begin();
        stale.Dispose();
        stale.Dispose();
        Check("double dispose does not underflow", !suppressor.IsSuppressed);

        using (suppressor.Begin())
        {
            stale.Dispose();
            Check("a stale scope does not release a newer one",
                  suppressor.IsSuppressed);
        }
    }

    private static bool Same(IReadOnlyList<string> actual, params string[] expected) =>
        actual.SequenceEqual(expected, StringComparer.Ordinal);

    private static void Check(string name, bool passed)
    {
        Console.WriteLine((passed ? "PASS " : "FAIL ") + name);
        if (!passed)
        {
            ++_failures;
        }
    }
}
