namespace NopeMusic.App.Models;

/// <summary>
/// Technical parameters of one audio file, as reported by the core probe.
/// Zero means "the decoder could not tell", which the properties panel shows
/// as unknown rather than as a real zero.
/// </summary>
public sealed record TrackStreamDetails(
    string Container,
    string Codec,
    int SampleRate,
    int ChannelCount,
    int BitsPerSample,
    long BitRate,
    long DurationMs,
    long FileSize);
