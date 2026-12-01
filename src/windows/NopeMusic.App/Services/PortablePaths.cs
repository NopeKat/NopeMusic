using System;
using System.IO;

namespace NopeMusic.App.Services;

// The portable NSIS launcher sets NOPEMUSIC_PORTABLE=1 before starting the
// app. In that mode every path the app owns stays under the executable
// directory, so the portable build never writes to AppData or the registry.
internal static class PortablePaths
{
    private const string PortableFlag = "NOPEMUSIC_PORTABLE";

    public static bool IsPortable =>
        string.Equals(
            Environment.GetEnvironmentVariable(PortableFlag),
            "1",
            StringComparison.Ordinal);

    public static string LocalRoot =>
        IsPortable
            ? Path.Combine(AppContext.BaseDirectory, "data", "local")
            : Environment.GetFolderPath(
                Environment.SpecialFolder.LocalApplicationData);

    public static string RoamingRoot =>
        IsPortable
            ? Path.Combine(AppContext.BaseDirectory, "data", "roaming")
            : Environment.GetFolderPath(
                Environment.SpecialFolder.ApplicationData);
}
