using System;
using System.IO;
using System.Runtime.InteropServices;
using NopeMusic.App.Native;
using NopeMusic.App.Services;

namespace NopeMusic.App.Services;

public sealed class TrayIconService : IDisposable
{
    private const uint CallbackMessage = TrayNative.WM_APP + 11;
    private const uint IconId = 1;
    private const int SubclassId = 1;

    private const int MenuShow = 1;
    private const int MenuPlayPause = 2;
    private const int MenuNext = 3;
    private const int MenuMini = 4;
    private const int MenuExit = 5;

    private readonly App _app;
    private readonly IntPtr _hwnd;
    private readonly TrayNative.SUBCLASSPROC _proc;
    private readonly uint _taskbarCreated;

    private bool _added;
    private bool _disposed;
    private IntPtr _iconHandle;

    public TrayIconService(IntPtr windowHandle, App app)
    {
        _hwnd = windowHandle;
        _app = app;
        _proc = WndProc;
        _taskbarCreated = TrayNative.RegisterWindowMessageW("TaskbarCreated");
    }

    public void Install()
    {
        var iconPath = Path.Combine(AppContext.BaseDirectory, "Assets",
                                    "NopeMusic.ico");
        if (File.Exists(iconPath))
        {
            _iconHandle = TrayNative.LoadImageW(
                IntPtr.Zero, iconPath, TrayNative.IMAGE_ICON, 0, 0,
                TrayNative.LR_LOADFROMFILE | TrayNative.LR_DEFAULTSIZE);
        }

        TrayNative.SetWindowSubclass(_hwnd, _proc, (UIntPtr)SubclassId, UIntPtr.Zero);
        UpdateIcon(TrayNative.NIM_ADD);
    }

    private IntPtr WndProc(IntPtr hWnd, uint message, IntPtr wParam,
                           IntPtr lParam, UIntPtr id, UIntPtr data)
    {
        if (_disposed)
        {
            return TrayNative.DefSubclassProc(hWnd, message, wParam, lParam);
        }

        if (message == _taskbarCreated && _taskbarCreated != 0)
        {
            _added = false;
            UpdateIcon(TrayNative.NIM_ADD);
        }
        else if (message == CallbackMessage)
        {
            var eventCode = (int)(lParam.ToInt64() & 0xFFFF);
            if (eventCode == TrayNative.WM_CONTEXTMENU)
            {
                ShowMenu();
            }
            else if (eventCode == TrayNative.NIN_SELECT ||
                     eventCode == TrayNative.NIN_KEYSELECT)
            {
                _app.ShowMainWindow();
            }
        }
        else if (message == TrayNative.WM_QUERYENDSESSION)
        {
            _app.SaveSessionState();
            return (IntPtr)1;
        }
        else if (message == TrayNative.WM_ENDSESSION)
        {
            RemoveIcon();
        }
        else if (message == TrayNative.WM_NCDESTROY)
        {
            TrayNative.RemoveWindowSubclass(_hwnd, _proc, (UIntPtr)SubclassId);
        }

        return TrayNative.DefSubclassProc(hWnd, message, wParam, lParam);
    }

    private void UpdateIcon(uint operation)
    {
        var data = new TrayNative.NOTIFYICONDATAW
        {
            cbSize = Marshal.SizeOf<TrayNative.NOTIFYICONDATAW>(),
            hWnd = _hwnd,
            uID = IconId,
            uFlags = TrayNative.NIF_MESSAGE | TrayNative.NIF_ICON | TrayNative.NIF_TIP,
            uCallbackMessage = CallbackMessage,
            hIcon = _iconHandle != IntPtr.Zero
                ? _iconHandle
                : TrayNative.LoadIconW(IntPtr.Zero,
                                       (IntPtr)TrayNative.IDI_APPLICATION),
            szTip = "NopeMusic",
            szInfo = string.Empty,
            szInfoTitle = string.Empty,
            uTimeoutOrVersion = TrayNative.NOTIFYICON_VERSION_4,
            guidItem = Guid.Empty
        };

        if (TrayNative.Shell_NotifyIconW(operation, ref data))
        {
            _added = true;
            if (operation == TrayNative.NIM_ADD)
            {
                var version = data;
                version.uTimeoutOrVersion = TrayNative.NOTIFYICON_VERSION_4;
                TrayNative.Shell_NotifyIconW(TrayNative.NIM_SETVERSION, ref version);
            }
        }
    }

    private void RemoveIcon()
    {
        if (!_added)
        {
            return;
        }
        var data = new TrayNative.NOTIFYICONDATAW
        {
            cbSize = Marshal.SizeOf<TrayNative.NOTIFYICONDATAW>(),
            hWnd = _hwnd,
            uID = IconId
        };
        TrayNative.Shell_NotifyIconW(TrayNative.NIM_DELETE, ref data);
        _added = false;
    }

    private void ShowMenu()
    {
        var localization = LocalizationService.Instance;
        var menu = TrayNative.CreatePopupMenu();
        try
        {
            TrayNative.AppendMenuW(menu, TrayNative.MF_STRING, (UIntPtr)MenuShow,
                                   localization.T("show_main"));
            TrayNative.AppendMenuW(menu, TrayNative.MF_STRING,
                                   (UIntPtr)MenuPlayPause,
                                   localization.T("play_pause"));
            TrayNative.AppendMenuW(menu, TrayNative.MF_STRING, (UIntPtr)MenuNext,
                                   localization.T("next_track"));
            TrayNative.AppendMenuW(menu, TrayNative.MF_STRING, (UIntPtr)MenuMini,
                                   localization.T("mini_player"));
            TrayNative.AppendMenuW(menu, TrayNative.MF_SEPARATOR, UIntPtr.Zero, null);
            TrayNative.AppendMenuW(menu, TrayNative.MF_STRING, (UIntPtr)MenuExit,
                                   localization.T("exit_app"));

            TrayNative.GetCursorPos(out var point);
            TrayNative.SetForegroundWindow(_hwnd);
            var command = TrayNative.TrackPopupMenu(
                menu, TrayNative.TPM_RETURNCMD | TrayNative.TPM_RIGHTBUTTON,
                point.X, point.Y, 0, _hwnd, IntPtr.Zero);
            TrayNative.PostMessageW(_hwnd, TrayNative.WM_NULL, IntPtr.Zero, IntPtr.Zero);

            switch (command)
            {
                case MenuShow:
                    _app.ShowMainWindow();
                    break;
                case MenuPlayPause:
                    _app.TogglePlayPause();
                    break;
                case MenuNext:
                    _app.NextTrack();
                    break;
                case MenuMini:
                    _app.ToggleMiniPlayer();
                    break;
                case MenuExit:
                    _app.ExitApplication();
                    break;
            }
        }
        finally
        {
            TrayNative.DestroyMenu(menu);
        }
    }

    public void Dispose()
    {
        if (_disposed)
        {
            return;
        }
        _disposed = true;
        RemoveIcon();
        TrayNative.RemoveWindowSubclass(_hwnd, _proc, (UIntPtr)SubclassId);
        if (_iconHandle != IntPtr.Zero)
        {
            TrayNative.DestroyIcon(_iconHandle);
            _iconHandle = IntPtr.Zero;
        }
    }
}
