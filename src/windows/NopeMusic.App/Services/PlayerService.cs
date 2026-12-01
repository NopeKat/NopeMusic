using System;
using System.Collections.Generic;
using System.Linq;
using System.Runtime.InteropServices;
using Microsoft.UI.Dispatching;
using NopeMusic.App.Models;
using NopeMusic.App.Native;

namespace NopeMusic.App.Services;

public sealed class PlayerService : IDisposable, PlayerEventRelay
{
    private const int StatePlaying = 1;

    private readonly DispatcherQueue _dispatcher;
    private readonly GCHandle _selfHandle;
    private IntPtr _player;
    private bool _hasQueue;

    public PlayerService(DispatcherQueue dispatcher)
    {
        _dispatcher = dispatcher;
        _player = NativeMethods.PlayerOpen();
        if (_player == IntPtr.Zero)
        {
            throw new InvalidOperationException("核心播放器创建失败");
        }
        _selfHandle = GCHandle.Alloc(this);
        var status = NativeMethods.PlayerSetEventCallback(
            _player, GCHandle.ToIntPtr(_selfHandle));
        ThrowIfFailed(status, "注册播放事件");
    }

    public event Action<string>? TrackChanged;
    public event Action? QueueFinished;
    public event Action? DeviceLost;
    public event Action? DeviceReopened;
    public event Action<string>? Failed;

    // Enumerating endpoints does not touch the player handle, so it can run
    // before playback starts and while a track is playing.
    public static unsafe List<AudioOutputDevice> EnumerateOutputDevices()
    {
        var devices = new List<AudioOutputDevice>();
        var count = NativeMethods.AudioOutputDeviceCount();
        for (uint index = 0; index < count; index++)
        {
            var info = new NativeMethods.AudioDeviceInfo
            {
                StructSize = (uint)sizeof(NativeMethods.AudioDeviceInfo)
            };
            if (NativeMethods.AudioOutputDeviceInfo(index, ref info) != 0)
            {
                continue;
            }
            devices.Add(new AudioOutputDevice(
                ReadUtf8(info.Id),
                ReadUtf8(info.Name),
                info.IsDefault != 0));
        }
        return devices;
    }

    private static unsafe string ReadUtf8(byte* pointer) =>
        Marshal.PtrToStringUTF8((IntPtr)pointer) ?? string.Empty;

    public int State => NativeMethods.PlayerState(_player);

    public void PlayQueue(IReadOnlyList<string> paths, int startIndex)
    {
        if (paths.Count == 0)
        {
            return;
        }
        if (startIndex < 0 || startIndex >= paths.Count)
        {
            startIndex = 0;
        }
        if (State != 0)
        {
            NativeMethods.PlayerStop(_player);
        }

        var ordered = new string[paths.Count];
        for (var i = 0; i < paths.Count; i++)
        {
            ordered[i] = paths[(startIndex + i) % paths.Count];
        }
        ThrowIfFailed(NativeMethods.PlayerSetQueue(_player, ordered), "设置队列");
        _hasQueue = true;
        ThrowIfFailed(NativeMethods.PlayerPlay(_player), "开始播放");
    }

    public bool HasQueue => _hasQueue;

    public void LoadQueue(IReadOnlyList<string> paths, int startIndex)
    {
        if (paths.Count == 0)
        {
            return;
        }
        if (startIndex < 0 || startIndex >= paths.Count)
        {
            startIndex = 0;
        }
        var ordered = new string[paths.Count];
        for (var i = 0; i < paths.Count; i++)
        {
            ordered[i] = paths[(startIndex + i) % paths.Count];
        }
        ThrowIfFailed(NativeMethods.PlayerSetQueue(_player, ordered), "恢复队列");
        _hasQueue = true;
    }

    public void AppendQueue(IReadOnlyList<string> paths)
    {
        if (paths.Count == 0)
        {
            return;
        }
        ThrowIfFailed(NativeMethods.PlayerAppendQueue(_player, paths.ToArray()),
                      "追加队列");
        _hasQueue = true;
    }

    public void InsertNext(IReadOnlyList<string> paths)
    {
        if (paths.Count == 0)
        {
            return;
        }
        ThrowIfFailed(NativeMethods.PlayerInsertNext(_player, paths.ToArray()),
                      "插入下一首");
        _hasQueue = true;
    }

    public void Play() => NativeMethods.PlayerPlay(_player);

    public void Pause() => NativeMethods.PlayerPause(_player);

    public void Stop() => NativeMethods.PlayerStop(_player);

    public void Next() => NativeMethods.PlayerNext(_player);

    public void Previous() => NativeMethods.PlayerPrevious(_player);

    public void Seek(long positionMs) => NativeMethods.PlayerSeek(_player, positionMs);

    public void SetVolume(int volume) => NativeMethods.PlayerSetVolume(_player, volume);

    public void SetEqualizer(float[] gainsDb)
    {
        if (gainsDb.Length == 0)
        {
            return;
        }
        ThrowIfFailed(NativeMethods.PlayerSetEqualizer(
                          _player, gainsDb, (UIntPtr)gainsDb.Length),
                      "设置均衡器");
    }

    public void SetMuted(bool muted) =>
        NativeMethods.PlayerSetMuted(_player, muted ? 1 : 0);

    public void SetRepeatMode(int mode) => NativeMethods.PlayerSetRepeatMode(_player, mode);

    // An empty id means "follow the system default device".
    public void SetOutputDevice(string deviceId) =>
        ThrowIfFailed(NativeMethods.PlayerSetOutputDevice(_player, deviceId ?? string.Empty),
                      "切换输出设备");

    public (long PositionMs, long DurationMs) Progress()
    {
        NativeMethods.PlayerPositionMs(_player, out var position);
        NativeMethods.PlayerDurationMs(_player, out var duration);
        return (position, duration);
    }

    public void Forward(int type, IntPtr message)
    {
        var text = message == IntPtr.Zero
            ? string.Empty
            : Marshal.PtrToStringUTF8(message) ?? string.Empty;
        _dispatcher.TryEnqueue(() => Dispatch(type, text));
    }

    private void Dispatch(int type, string message)
    {
        switch (type)
        {
            case 0:
                TrackChanged?.Invoke(message);
                break;
            case 1:
                QueueFinished?.Invoke();
                break;
            case 2:
                DeviceLost?.Invoke();
                break;
            case 3:
                DeviceReopened?.Invoke();
                break;
            case 4:
                Failed?.Invoke(message);
                break;
        }
    }

    private static void ThrowIfFailed(int status, string operation)
    {
        if (status != 0)
        {
            throw new InvalidOperationException(
                $"{operation}失败：{NativeMethods.StatusMessage(status)}");
        }
    }

    public void Dispose()
    {
        if (_player == IntPtr.Zero)
        {
            return;
        }
        NativeMethods.PlayerClearEventCallback(_player);
        NativeMethods.PlayerStop(_player);
        NativeMethods.PlayerClose(_player);
        _player = IntPtr.Zero;
        if (_selfHandle.IsAllocated)
        {
            _selfHandle.Free();
        }
    }
}
