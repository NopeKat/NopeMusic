#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "status.h"

namespace nope::music {

class Database;

struct ScanTotals {
  std::uint64_t added = 0;
  std::uint64_t updated = 0;
  std::uint64_t skipped = 0;
  std::uint64_t missing = 0;
};

struct TrackRow {
  std::uint64_t id = 0;
  std::int64_t duration_ms = 0;
  int track_no = 0;
  int disc_no = 0;
  int year = 0;
  int sample_rate = 0;
  int bits_per_sample = 0;
  std::int64_t play_count = 0;
  std::int64_t last_played_at = 0;
  std::int64_t added_at = 0;
  std::uint64_t cover_id = 0;
  std::string title;
  std::string artist;
  std::string album;
  std::string path;
  std::string cover_file;
};

struct AlbumRow {
  std::uint64_t id = 0;
  std::int64_t year = 0;
  std::uint64_t cover_id = 0;
  std::uint64_t track_count = 0;
  std::string name;
  std::string album_artist;
  std::string cover_file;
};

struct ArtistRow {
  std::uint64_t id = 0;
  std::uint64_t track_count = 0;
  std::string name;
};

// SQLite-backed media library. Scan() is synchronous and runs the increments
// described in CRAFTS.md 6.2: size+mtime unchanged means skipped, absent files
// are flagged missing instead of deleted.
class Library {
 public:
  ~Library();

  Library(const Library&) = delete;
  Library& operator=(const Library&) = delete;

  static nopemusic_status Open(const char* database_path_utf8,
                                std::unique_ptr<Library>* out);

  // Optional cache directory for extracted cover art. When unset, scanning
  // still indexes tracks but leaves cover_id empty.
  void SetCacheDir(const char* cache_dir_utf8);

  using ScanProgressSink =
      std::function<void(std::uint64_t scanned, const std::string& path)>;

  void SetScanProgressSink(ScanProgressSink sink);
  // Wildcards matched case-insensitively against the file or directory name of
  // every entry below the scan root. A matching directory is not descended
  // into, so "cache" or "*.bak" keeps those trees and files out of the index.
  void SetScanExcludes(std::vector<std::string> patterns);
  void CancelScan();
  nopemusic_status RemoveTrack(std::uint64_t track_id);
  // Bumps the play counter and stamps the time; called once when a track
  // actually starts playing, not when it is queued.
  nopemusic_status MarkPlayed(std::uint64_t track_id);
  nopemusic_status UpdateTrackMetadata(std::uint64_t track_id,
                                       const std::string& title,
                                       const std::string& artist,
                                       const std::string& album, int year);

  nopemusic_status Scan(const char* root_utf8, ScanTotals* totals);

  std::uint64_t TrackCount() const;
  std::uint64_t AlbumCount() const;
  std::uint64_t ArtistCount() const;

  nopemusic_status QueryTracks(std::uint64_t offset, std::uint32_t limit,
                                std::vector<TrackRow>* out) const;
  nopemusic_status QueryAlbums(std::uint64_t offset, std::uint32_t limit,
                                std::vector<AlbumRow>* out) const;
  nopemusic_status QueryArtists(std::uint64_t offset, std::uint32_t limit,
                                 std::vector<ArtistRow>* out) const;

 private:
  explicit Library(std::unique_ptr<Database> database);

  std::string CoverPath(const std::string& file_name) const;
  bool RefreshAggregates();
  void CleanupCoverCache();

  std::unique_ptr<Database> database_;
  std::string cache_dir_;

  std::mutex progress_mutex_;
  ScanProgressSink progress_sink_;
  std::mutex exclude_mutex_;
  std::vector<std::string> exclude_patterns_;
  std::atomic<bool> scan_active_{false};
  std::atomic<bool> cancel_requested_{false};
};

}  // namespace nope::music
