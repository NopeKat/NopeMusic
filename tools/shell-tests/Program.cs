using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text.RegularExpressions;
using NopeMusic.App;
using NopeMusic.App.Models;
using NopeMusic.App.Services;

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

        QueryOnEmptyLibrary();
        QuerySearchMatchesEveryColumn();
        QueryNeverPlayedList();
        QueryHighResolutionList();
        QueryLosslessList();
        QueryRecentListTakesTwoHundred();
        QuerySortsByTitle();
        QuerySortsByDuration();
        QuerySortKeepsInputOrderOnTies();

        LocalizationTablesMatch();
        LocalizationFormatArgumentsMatch();
        LocalizationKeysResolveInSource();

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

    private static void QueryOnEmptyLibrary()
    {
        var result = TrackQuery.Filter(Array.Empty<Row>(), string.Empty, 0, 0);
        Check("query on an empty library stays empty", result.Count == 0);
    }

    private static void QuerySearchMatchesEveryColumn()
    {
        var rows = new[]
        {
            NewRow("Opening", "Aria", "First Light"),
            NewRow("Drift", "Beacon", "Nightfall")
        };
        Check("search matches the title",
              TrackQuery.Filter(rows, "drift", 0, 0).Count == 1);
        Check("search matches the artist",
              TrackQuery.Filter(rows, "aria", 0, 0).Count == 1);
        Check("search matches the album",
              TrackQuery.Filter(rows, "nightfall", 0, 0).Count == 1);
        Check("search trims the term",
              TrackQuery.Filter(rows, "  beacon  ", 0, 0).Count == 1);
        Check("search ignores case",
              TrackQuery.Filter(rows, "OPENING", 0, 0).Count == 1);
        Check("search misses return nothing",
              TrackQuery.Filter(rows, "absent", 0, 0).Count == 0);
    }

    private static void QueryNeverPlayedList()
    {
        var rows = new[]
        {
            NewRow("Played", plays: 3),
            NewRow("Fresh")
        };
        var result = TrackQuery.Filter(rows, string.Empty, 2, 0);
        Check("never-played keeps only unplayed rows",
              result.Count == 1 && result[0].Title == "Fresh");
    }

    private static void QueryHighResolutionList()
    {
        var rows = new[]
        {
            NewRow("Deep", bits: 24),
            NewRow("Fast", sampleRate: 96000),
            NewRow("Plain", bits: 16, sampleRate: 44100)
        };
        Check("high-resolution keeps 24 bit and 96 kHz",
              TrackQuery.Filter(rows, string.Empty, 3, 0).Count == 2);
    }

    private static void QueryLosslessList()
    {
        var rows = new[]
        {
            NewRow("Lossless", path: @"C:\Music\a.flac"),
            NewRow("Lossy", path: @"C:\Music\b.mp3")
        };
        var result = TrackQuery.Filter(rows, string.Empty, 4, 0);
        Check("lossless keeps only lossless paths",
              result.Count == 1 && result[0].Title == "Lossless");
    }

    private static void QueryRecentListTakesTwoHundred()
    {
        var rows = new Row[205];
        for (var i = 0; i < rows.Length; i++)
        {
            rows[i] = NewRow("Track " + i, addedAt: i, id: (ulong)i);
        }
        var result = TrackQuery.Filter(rows, string.Empty, 1, 3);
        Check("recent list stops at 200", result.Count == 200);
        Check("recent list starts at the newest",
              result[0].AddedAt == 204);
        Check("recent list ignores the sort mode",
              result[199].AddedAt == 5);
    }

    private static void QuerySortsByTitle()
    {
        var rows = new[]
        {
            NewRow("banana"),
            NewRow("Apple"),
            NewRow("cherry")
        };
        var result = TrackQuery.Filter(rows, string.Empty, 0, 0);
        Check("default sort ignores case on the title",
              result[0].Title == "Apple" && result[2].Title == "cherry");
    }

    private static void QuerySortsByDuration()
    {
        var rows = new[]
        {
            NewRow("Long", duration: 3000),
            NewRow("Short", duration: 1000),
            NewRow("Middle", duration: 2000)
        };
        var result = TrackQuery.Filter(rows, string.Empty, 0, 3);
        Check("duration sort runs shortest first",
              result[0].Title == "Short" && result[2].Title == "Long");
    }

    private static void QuerySortKeepsInputOrderOnTies()
    {
        var rows = new[]
        {
            NewRow("Same", "Zed"),
            NewRow("Same", "Zed"),
            NewRow("Same", "Zed")
        };
        var result = TrackQuery.Filter(rows, string.Empty, 0, 0);
        Check("a full tie keeps the input order",
              ReferenceEquals(result[0], rows[0]) &&
              ReferenceEquals(result[1], rows[1]) &&
              ReferenceEquals(result[2], rows[2]));
    }

    private static void LocalizationTablesMatch()
    {
        var zh = LocalizationService.TableFor("zh");
        var en = LocalizationService.TableFor("en");
        var missingEnglish = zh.Keys.Where(key => !en.ContainsKey(key)).ToList();
        var missingChinese = en.Keys.Where(key => !zh.ContainsKey(key)).ToList();
        if (missingEnglish.Count > 0 || missingChinese.Count > 0)
        {
            Console.WriteLine("  missing en: " + string.Join(", ", missingEnglish));
            Console.WriteLine("  missing zh: " + string.Join(", ", missingChinese));
        }
        Check($"both tables define the same {zh.Count} keys",
              missingEnglish.Count == 0 && missingChinese.Count == 0);
        Check("no localized entry is blank",
              zh.Values.Concat(en.Values)
                .All(value => !string.IsNullOrWhiteSpace(value)));
    }

    private static void LocalizationFormatArgumentsMatch()
    {
        var zh = LocalizationService.TableFor("zh");
        var en = LocalizationService.TableFor("en");
        var mismatched = new List<string>();
        foreach (var pair in zh)
        {
            if (!en.TryGetValue(pair.Key, out var english))
            {
                continue;
            }
            if (!Placeholders(pair.Value).SetEquals(Placeholders(english)))
            {
                mismatched.Add(pair.Key);
            }
        }
        if (mismatched.Count > 0)
        {
            Console.WriteLine("  format mismatch: " + string.Join(", ", mismatched));
        }
        Check("both languages declare the same format arguments",
              mismatched.Count == 0);
    }

    private static void LocalizationKeysResolveInSource()
    {
        var root = FindRepositoryRoot();
        if (root is null)
        {
            Check("the repository root is locatable", false);
            return;
        }

        var table = LocalizationService.TableFor("zh");
        var used = new HashSet<string>(StringComparer.Ordinal);
        var separator = Path.DirectorySeparatorChar;
        foreach (var file in Directory.EnumerateFiles(
                     Path.Combine(root, "src", "windows"), "*.cs",
                     SearchOption.AllDirectories))
        {
            if (file.Contains(separator + "obj" + separator) ||
                file.Contains(separator + "bin" + separator))
            {
                continue;
            }
            var text = File.ReadAllText(file);
            foreach (Match call in Regex.Matches(text, @"\bT\(([^()]*)\)"))
            {
                foreach (Match literal in Regex.Matches(call.Groups[1].Value,
                                                        "\"([a-z0-9_]+)\""))
                {
                    used.Add(literal.Groups[1].Value);
                }
            }
        }

        var unresolved = used.Where(key => !table.ContainsKey(key))
                             .OrderBy(key => key)
                             .ToList();
        if (unresolved.Count > 0)
        {
            Console.WriteLine("  unresolved keys: " + string.Join(", ", unresolved));
        }
        Check($"every T() key resolves ({used.Count} keys used)",
              unresolved.Count == 0);
    }

    private static HashSet<int> Placeholders(string value) =>
        Regex.Matches(value, @"\{(\d+)\}")
             .Select(match => int.Parse(match.Groups[1].Value))
             .ToHashSet();

    private static string? FindRepositoryRoot()
    {
        var directory = new DirectoryInfo(AppContext.BaseDirectory);
        while (directory is not null)
        {
            if (File.Exists(Path.Combine(directory.FullName, "CMakeLists.txt")) &&
                Directory.Exists(Path.Combine(directory.FullName, "src")))
            {
                return directory.FullName;
            }
            directory = directory.Parent;
        }
        return null;
    }

    private static Row NewRow(
        string title,
        string artist = "",
        string album = "",
        string path = "",
        long addedAt = 0,
        ulong id = 0,
        int sampleRate = 44100,
        int bits = 16,
        long plays = 0,
        long duration = 0) => new()
        {
            Title = title,
            Artist = artist,
            Album = album,
            Path = path,
            AddedAt = addedAt,
            Id = id,
            SampleRate = sampleRate,
            BitsPerSample = bits,
            PlayCount = plays,
            DurationMs = duration
        };

    private sealed class Row : ITrackRow
    {
        public ulong Id { get; init; }

        public string Title { get; init; } = string.Empty;

        public string Artist { get; init; } = string.Empty;

        public string Album { get; init; } = string.Empty;

        public string Path { get; init; } = string.Empty;

        public long DurationMs { get; init; }

        public int SampleRate { get; init; }

        public int BitsPerSample { get; init; }

        public long PlayCount { get; init; }

        public long AddedAt { get; init; }

        public string DisplayTitle =>
            string.IsNullOrWhiteSpace(Title)
                ? System.IO.Path.GetFileName(Path)
                : Title;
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
