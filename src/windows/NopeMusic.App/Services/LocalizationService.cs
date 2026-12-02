using System;
using System.Collections.Generic;

namespace NopeMusic.App.Services;

public sealed class LocalizationService
{
    private static readonly Dictionary<string, string> Chinese = new()
    {
        ["scan"] = "扫描",
        ["scan_add_folder"] = "添加文件夹并扫描…",
        ["scan_rescan_all"] = "重新扫描全部位置（{0} 个）",
        ["scan_rescan_root"] = "重扫：{0}",
        ["scan_roots"] = "扫描位置",
        ["scan_add_root"] = "添加文件夹",
        ["scan_excludes"] = "排除规则",
        ["scan_excludes_hint"] = "每行一条，按目录名或文件名匹配，支持 * 和 ?",
        ["remove"] = "移除",
        ["scan_none"] = "尚未添加扫描位置",
        ["search"] = "搜索",
        ["search_placeholder"] = "搜索标题、艺术家或专辑",
        ["tracks"] = "曲目",
        ["albums"] = "专辑",
        ["artists"] = "艺术家",
        ["back"] = "返回",
        ["play_all"] = "播放全部",
        ["add_all_to_queue"] = "全部加入队列",
        ["album_summary"] = "{0} 首 · {1}",
        ["artist_summary"] = "{0} 首 · {1} 张专辑",
        ["lyrics"] = "歌词",
        ["lyrics_empty"] = "暂无歌词",
        ["sort"] = "排序",
        ["sort_title"] = "标题",
        ["sort_artist"] = "艺术家",
        ["smart_all"] = "全部曲目",
        ["smart_recent"] = "最近添加",
        ["smart_never"] = "从未播放",
        ["smart_highres"] = "高解析",
        ["smart_lossless"] = "无损",
        ["sort_album"] = "专辑",
        ["sort_duration"] = "时长",
        ["filter_label"] = "筛选：{0}",
        ["clear_filter"] = "清除筛选",
        ["settings"] = "设置",
        ["theme"] = "主题",
        ["theme_system"] = "跟随系统",
        ["theme_light"] = "浅色",
        ["theme_dark"] = "深色",
        ["language"] = "语言",
        ["output_device"] = "输出设备",
        ["output_device_default"] = "跟随系统默认",
        ["output_device_flag"] = "{0}（默认）",
        ["output_device_none"] = "未检测到音频输出设备",
        ["equalizer"] = "均衡器（dB）",
        ["equalizer_reset"] = "重置均衡器",
        ["lang_zh"] = "中文",
        ["lang_en"] = "English",
        ["mode_sequential"] = "顺序播放",
        ["mode_one"] = "单曲循环",
        ["mode_all"] = "列表循环",
        ["mode_shuffle"] = "随机播放",
        ["not_playing"] = "未在播放",
        ["track_count"] = "{0} 首",
        ["unknown_artist"] = "未知艺术家",
        ["status_loading"] = "正在读取媒体库…",
        ["status_ready"] = "就绪",
        ["status_empty"] = "还没有曲目，先选择一个文件夹扫描",
        ["status_scanning"] = "正在扫描…",
        ["status_scan_done"] = "扫描完成：新增 {0}，更新 {1}，跳过 {2}，缺失 {3}",
        ["status_scan_failed"] = "扫描失败：{0}",
        ["status_scanning_count"] = "正在扫描… 已检查 {0} 个文件",
        ["status_scanning_progress"] = "正在扫描… {0} / {1} 个文件",
        ["status_scan_cancelled"] = "扫描已取消",
        ["status_remove_failed"] = "从库移除失败：{0}",
        ["status_removed"] = "已从媒体库移除 {0} 首",
        ["cancel_scan"] = "取消扫描",
        ["play_selected"] = "播放所选",
        ["play_next"] = "下一首播放",
        ["add_to_queue"] = "加入队列",
        ["next_track_label"] = "下一首：{0}",
        ["status_queued"] = "已加入队列：{0} 首",
        ["status_play_next"] = "已安排下一首：{0} 首",
        ["lookup_metadata"] = "在线修订元数据",
        ["metadata_lookup_title"] = "MusicBrainz 候选",
        ["metadata_lookup_failed"] = "在线查询失败：{0}",
        ["metadata_no_match"] = "没有找到匹配的元数据",
        ["metadata_apply"] = "应用",
        ["metadata_cancel"] = "取消",
        ["metadata_applied"] = "已更新元数据：{0}",
        ["metadata_source"] = "来源：MusicBrainz",
        ["reveal_in_explorer"] = "在资源管理器中显示",
        ["copy_path"] = "复制文件路径",
        ["status_copied"] = "已复制 {0} 条路径",
        ["properties"] = "属性",
        ["properties_title"] = "曲目信息",
        ["info_container"] = "容器",
        ["info_codec"] = "编码",
        ["info_sample_rate"] = "采样率",
        ["info_channels"] = "声道",
        ["info_bit_depth"] = "位深",
        ["info_bit_rate"] = "码率",
        ["info_duration"] = "时长",
        ["info_file_size"] = "文件大小",
        ["info_path"] = "路径",
        ["info_unavailable"] = "无法读取该文件的技术信息",
        ["info_unknown"] = "未知",
        ["channels_mono"] = "单声道",
        ["channels_stereo"] = "立体声",
        ["channels_count"] = "{0} 声道",
        ["close"] = "关闭",
        ["remove_from_library"] = "从库移除",
        ["status_init_failed"] = "初始化失败：{0}",
        ["status_abi_mismatch"] = "核心 ABI 不匹配：{0}，需要 {1}",
        ["status_device_lost"] = "音频设备已断开，正在尝试恢复…",
        ["status_device_reopened"] = "音频设备已恢复",
        ["status_play_failed"] = "播放失败：{0}",
        ["show_main"] = "显示主窗口",
        ["play_pause"] = "播放或暂停",
        ["next_track"] = "下一首",
        ["previous_track"] = "上一首",
        ["exit_app"] = "退出",
        ["now_playing"] = "正在播放",
        ["volume"] = "音量",
        ["mute"] = "静音",
        ["unmute"] = "取消静音",
        ["play_mode"] = "播放模式",
        ["seek"] = "播放进度"
    };

    private static readonly Dictionary<string, string> English = new()
    {
        ["scan"] = "Scan",
        ["scan_add_folder"] = "Add folder and scan…",
        ["scan_rescan_all"] = "Rescan all locations ({0})",
        ["scan_rescan_root"] = "Rescan: {0}",
        ["scan_roots"] = "Scan locations",
        ["scan_add_root"] = "Add folder",
        ["scan_excludes"] = "Excluded names",
        ["scan_excludes_hint"] = "One per line, matched against directory or file names; * and ? are supported",
        ["remove"] = "Remove",
        ["scan_none"] = "No scan location yet",
        ["search"] = "Search",
        ["search_placeholder"] = "Search title, artist or album",
        ["tracks"] = "Tracks",
        ["albums"] = "Albums",
        ["artists"] = "Artists",
        ["back"] = "Back",
        ["play_all"] = "Play all",
        ["add_all_to_queue"] = "Add all to queue",
        ["album_summary"] = "{0} tracks · {1}",
        ["artist_summary"] = "{0} tracks · {1} albums",
        ["lyrics"] = "Lyrics",
        ["lyrics_empty"] = "No lyrics",
        ["sort"] = "Sort",
        ["sort_title"] = "Title",
        ["sort_artist"] = "Artist",
        ["smart_all"] = "All tracks",
        ["smart_recent"] = "Recently added",
        ["smart_never"] = "Never played",
        ["smart_highres"] = "High resolution",
        ["smart_lossless"] = "Lossless",
        ["sort_album"] = "Album",
        ["sort_duration"] = "Duration",
        ["filter_label"] = "Filter: {0}",
        ["clear_filter"] = "Clear filter",
        ["settings"] = "Settings",
        ["theme"] = "Theme",
        ["theme_system"] = "Use system",
        ["theme_light"] = "Light",
        ["theme_dark"] = "Dark",
        ["language"] = "Language",
        ["output_device"] = "Output device",
        ["output_device_default"] = "Follow system default",
        ["output_device_flag"] = "{0} (default)",
        ["output_device_none"] = "No audio output device found",
        ["equalizer"] = "Equalizer (dB)",
        ["equalizer_reset"] = "Reset equalizer",
        ["lang_zh"] = "中文",
        ["lang_en"] = "English",
        ["mode_sequential"] = "Sequential",
        ["mode_one"] = "Repeat one",
        ["mode_all"] = "Repeat all",
        ["mode_shuffle"] = "Shuffle",
        ["not_playing"] = "Nothing playing",
        ["track_count"] = "{0} tracks",
        ["unknown_artist"] = "Unknown artist",
        ["status_loading"] = "Loading the library…",
        ["status_ready"] = "Ready",
        ["status_empty"] = "No tracks yet. Choose a folder to scan.",
        ["status_scanning"] = "Scanning…",
        ["status_scan_done"] = "Scan finished: {0} added, {1} updated, {2} skipped, {3} missing",
        ["status_scan_failed"] = "Scan failed: {0}",
        ["status_scanning_count"] = "Scanning… {0} files checked",
        ["status_scanning_progress"] = "Scanning… {0} of {1} files",
        ["status_scan_cancelled"] = "Scan cancelled",
        ["status_remove_failed"] = "Remove from library failed: {0}",
        ["status_removed"] = "Removed {0} tracks from the library",
        ["cancel_scan"] = "Cancel scan",
        ["play_selected"] = "Play selected",
        ["play_next"] = "Play next",
        ["add_to_queue"] = "Add to queue",
        ["next_track_label"] = "Next: {0}",
        ["status_queued"] = "Added {0} tracks to the queue",
        ["status_play_next"] = "Queued {0} tracks to play next",
        ["lookup_metadata"] = "Look up metadata online",
        ["metadata_lookup_title"] = "MusicBrainz candidates",
        ["metadata_lookup_failed"] = "Online lookup failed: {0}",
        ["metadata_no_match"] = "No matching metadata found",
        ["metadata_apply"] = "Apply",
        ["metadata_cancel"] = "Cancel",
        ["metadata_applied"] = "Metadata updated: {0}",
        ["metadata_source"] = "Source: MusicBrainz",
        ["reveal_in_explorer"] = "Show in Explorer",
        ["copy_path"] = "Copy file path",
        ["status_copied"] = "Copied {0} paths",
        ["properties"] = "Properties",
        ["properties_title"] = "Track information",
        ["info_container"] = "Container",
        ["info_codec"] = "Codec",
        ["info_sample_rate"] = "Sample rate",
        ["info_channels"] = "Channels",
        ["info_bit_depth"] = "Bit depth",
        ["info_bit_rate"] = "Bit rate",
        ["info_duration"] = "Duration",
        ["info_file_size"] = "File size",
        ["info_path"] = "Path",
        ["info_unavailable"] = "No technical information available for this file",
        ["info_unknown"] = "Unknown",
        ["channels_mono"] = "Mono",
        ["channels_stereo"] = "Stereo",
        ["channels_count"] = "{0} channels",
        ["close"] = "Close",
        ["remove_from_library"] = "Remove from library",
        ["status_init_failed"] = "Initialization failed: {0}",
        ["status_abi_mismatch"] = "Core ABI mismatch: {0}, expected {1}",
        ["status_device_lost"] = "Audio device lost, trying to recover…",
        ["status_device_reopened"] = "Audio device restored",
        ["status_play_failed"] = "Playback failed: {0}",
        ["show_main"] = "Show main window",
        ["play_pause"] = "Play or pause",
        ["next_track"] = "Next track",
        ["previous_track"] = "Previous track",
        ["exit_app"] = "Exit",
        ["now_playing"] = "Now playing",
        ["volume"] = "Volume",
        ["mute"] = "Mute",
        ["unmute"] = "Unmute",
        ["play_mode"] = "Play mode",
        ["seek"] = "Playback position"
    };

    private LocalizationService() { }

    public static LocalizationService Instance { get; } = new();

    /// <summary>Exposed so tools/shell-tests can compare the two tables without
    /// a window; not part of the app's runtime surface.</summary>
    internal static IReadOnlyDictionary<string, string> TableFor(string language) =>
        language == "en" ? English : Chinese;

    public string Language { get; private set; } = "zh";

    public event Action? LanguageChanged;

    public void SetLanguage(string language, bool notify = true)
    {
        Language = language is "en" ? "en" : "zh";
        if (notify)
        {
            LanguageChanged?.Invoke();
        }
    }

    public string T(string key)
    {
        var table = Language == "en" ? English : Chinese;
        return table.TryGetValue(key, out var value)
            ? value
            : (Chinese.TryGetValue(key, out var fallback) ? fallback : key);
    }

    public string T(string key, params object[] arguments)
    {
        try
        {
            return string.Format(T(key), arguments);
        }
        catch
        {
            return T(key);
        }
    }
}
