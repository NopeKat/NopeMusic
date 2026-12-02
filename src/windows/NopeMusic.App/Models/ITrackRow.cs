namespace NopeMusic.App.Models;

/// <summary>
/// The columns the library query reads. Kept minimal so the query can run on
/// rows outside the shell view model, including test doubles.
/// </summary>
public interface ITrackRow
{
    ulong Id { get; }

    string Title { get; }

    string Artist { get; }

    string Album { get; }

    string Path { get; }

    long DurationMs { get; }

    int SampleRate { get; }

    int BitsPerSample { get; }

    long PlayCount { get; }

    long AddedAt { get; }

    string DisplayTitle { get; }
}
