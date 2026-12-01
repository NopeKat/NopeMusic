namespace NopeMusic.App.Models;

/// <summary>
/// One render endpoint reported by the core. The id is the platform's stable
/// endpoint string and is what the player stores; the name is display only.
/// </summary>
public sealed record AudioOutputDevice(string Id, string Name, bool IsDefault);
