using Microsoft.UI.Xaml;
using Microsoft.UI.Xaml.Controls;

namespace NopeMusic.App.Services;

/// <summary>
/// Owns the status line and the info bar it lives in. Setting the text or the
/// busy flag are the only ways visibility changes, so the window no longer has
/// to watch the text block for changes.
/// </summary>
internal sealed class StatusPresenter
{
    private readonly TextBlock _text;
    private readonly FrameworkElement _bar;
    private bool _busy;

    public StatusPresenter(TextBlock text, FrameworkElement bar)
    {
        _text = text;
        _bar = bar;
    }

    public string Text
    {
        get => _text.Text;
        set
        {
            _text.Text = value ?? string.Empty;
            Refresh();
        }
    }

    /// <summary>True while a scan strip has to stay visible even without text.</summary>
    public bool Busy
    {
        get => _busy;
        set
        {
            _busy = value;
            Refresh();
        }
    }

    private void Refresh() =>
        _bar.Visibility = _busy || !string.IsNullOrEmpty(_text.Text)
            ? Visibility.Visible
            : Visibility.Collapsed;
}
