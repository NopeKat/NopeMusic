using Microsoft.UI.Xaml;
using NopeMusic.App.Native;

namespace NopeMusic.App;

public sealed partial class MainWindow : Window
{
    public MainWindow()
    {
        InitializeComponent();
        Title = "NopeMusic";

        try
        {
            VersionText.Text = $"{NativeMethods.VersionString()} (ABI {NativeMethods.AbiVersion()})";
        }
        catch (DllNotFoundException)
        {
            VersionText.Text = "核心库未加载（nope_music.dll）";
        }
        catch (EntryPointNotFoundException)
        {
            VersionText.Text = "核心库入口缺失";
        }
    }
}
