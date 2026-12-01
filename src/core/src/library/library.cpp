#include "library/library.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <unordered_set>

#include "audio/media_probe.h"
#include "library/cover_cache.h"
#include "library/path_key.h"
#include "library/schema.h"
#include "storage/database.h"
#include "util/logging.h"
#include "util/sha256.h"

namespace fs = std::filesystem;

namespace nope::music {

namespace {

constexpr int kCommitEvery = 500;

std::int64_t NowMillis() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

std::u8string ToU8String(const char* text) {
  return std::u8string(reinterpret_cast<const char8_t*>(text),
                       std::strlen(text));
}

std::string ToUtf8(const fs::path& path) {
  const std::u8string value = path.u8string();
  return std::string(reinterpret_cast<const char*>(value.data()),
                     value.size());
}

std::int64_t FileMtimeMillis(const fs::path& path, std::error_code& error) {
  const fs::file_time_type time = fs::last_write_time(path, error);
  if (error) {
    return 0;
  }
  // clock_cast is deterministic across processes; deriving the offset from two
  // now() calls makes the same file report different milliseconds per run and
  // defeats the size+mtime skip.
  const auto system_time =
      std::chrono::clock_cast<std::chrono::system_clock>(time);
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             system_time.time_since_epoch())
      .count();
}

bool IsAudioFile(const fs::path& path) {
  std::string extension = path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char character) {
                   return static_cast<char>(std::tolower(character));
                 });
  return extension == ".mp3" || extension == ".flac" || extension == ".m4a" ||
         extension == ".wav" || extension == ".ogg";
}

std::string TrimTrailingSlashes(std::string value) {
  while (value.size() > 1 && value.back() == '/') {
    value.pop_back();
  }
  return value;
}

// Case-insensitive wildcard match over one path component: '*' spans any run,
// '?' exactly one character. A pattern without wildcards must equal the name.
bool WildcardMatch(const char* pattern, const char* text) {
  const char* star = nullptr;
  const char* resume = nullptr;
  while (*text != '\0') {
    if (*pattern == '?' ||
        (*pattern != '\0' &&
         std::tolower(static_cast<unsigned char>(*pattern)) ==
             std::tolower(static_cast<unsigned char>(*text)))) {
      ++pattern;
      ++text;
    } else if (*pattern == '*') {
      star = pattern++;
      resume = text;
    } else if (star != nullptr) {
      pattern = star + 1;
      text = ++resume;
    } else {
      return false;
    }
  }
  while (*pattern == '*') {
    ++pattern;
  }
  return *pattern == '\0';
}

bool MatchesAnyExclude(const std::vector<std::string>& patterns,
                       const fs::path& path) {
  if (patterns.empty()) {
    return false;
  }
  const std::string name = path.filename().string();
  if (name.empty()) {
    return false;
  }
  for (const std::string& pattern : patterns) {
    if (!pattern.empty() && WildcardMatch(pattern.c_str(), name.c_str())) {
      return true;
    }
  }
  return false;
}

std::string EscapeLike(const std::string& value) {
  std::string escaped;
  escaped.reserve(value.size() * 2);
  for (char character : value) {
    if (character == '\\' || character == '%' || character == '_') {
      escaped.push_back('\\');
    }
    escaped.push_back(character);
  }
  return escaped;
}

}  // namespace

Library::Library(std::unique_ptr<Database> database)
    : database_(std::move(database)) {}

Library::~Library() = default;

nopemusic_status Library::Open(const char* database_path_utf8,
                                std::unique_ptr<Library>* out) {
  if (database_path_utf8 == nullptr || out == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  std::unique_ptr<Database> database;
  const nopemusic_status opened = Database::Open(database_path_utf8, &database);
  if (opened != NOPEMUSIC_OK) {
    return opened;
  }

  const nopemusic_status schema = InitializeSchema(*database);
  if (schema != NOPEMUSIC_OK) {
    return schema;
  }

  *out = std::unique_ptr<Library>(new Library(std::move(database)));
  return NOPEMUSIC_OK;
}

void Library::SetCacheDir(const char* cache_dir_utf8) {
  if (cache_dir_utf8 == nullptr || cache_dir_utf8[0] == '\0') {
    cache_dir_.clear();
    return;
  }
  std::error_code error;
  const fs::path directory(ToU8String(cache_dir_utf8));
  fs::create_directories(directory, error);
  cache_dir_ = ToUtf8(directory);
}

std::string Library::CoverPath(const std::string& file_name) const {
  if (file_name.empty() || cache_dir_.empty()) {
    return std::string();
  }
  std::string result = cache_dir_;
  if (result.back() != '/' && result.back() != '\\') {
    result += '/';
  }
  result += file_name;
  return result;
}

nopemusic_status Library::Scan(const char* root_utf8, ScanTotals* totals) {
  if (root_utf8 == nullptr || totals == nullptr || root_utf8[0] == '\0') {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  std::error_code error;
  const fs::path root_path(ToU8String(root_utf8));
  if (!fs::is_directory(root_path, error) || error) {
    return NOPEMUSIC_ERROR_IO;
  }

  const std::string root_key = NormalizePathKey(root_utf8);
  if (root_key.empty()) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  const std::int64_t scan_started = NowMillis();
  ScanTotals result;

  scan_active_.store(true);
  cancel_requested_.store(false);
  struct ScanGuard {
    std::atomic<bool>& flag;
    ~ScanGuard() { flag.store(false); }
  } scan_guard{scan_active_};

  ScanProgressSink sink;
  {
    std::lock_guard<std::mutex> lock(progress_mutex_);
    sink = progress_sink_;
  }
  std::vector<std::string> excludes;
  {
    std::lock_guard<std::mutex> lock(exclude_mutex_);
    excludes = exclude_patterns_;
  }

  Statement select(
      *database_,
      "SELECT size, mtime, missing, cover_id FROM tracks WHERE path_key = ?1;");
  Statement touch(*database_,
                  "UPDATE tracks SET last_seen_at = ?1 WHERE path_key = ?2;");
  Statement revive(*database_,
                   "UPDATE tracks SET last_seen_at = ?1, missing = 0 "
                   "WHERE path_key = ?2;");
  Statement update_cover(*database_,
                         "UPDATE tracks SET cover_id = ?1, last_seen_at = ?2 "
                         "WHERE path_key = ?3;");
  Statement cover_insert(
      *database_,
      "INSERT INTO covers(hash, width, height, file) VALUES(?1, ?2, ?3, ?4) "
      "ON CONFLICT(hash) DO UPDATE SET width = excluded.width, "
      "height = excluded.height, file = excluded.file;");
  Statement cover_select(*database_,
                         "SELECT id FROM covers WHERE hash = ?1;");

  auto store_cover = [&](const CoverArt& cover) -> std::uint64_t {
    if (cover.data.empty() || cache_dir_.empty()) {
      return 0;
    }
    const std::string hash =
        Sha256Hex(cover.data.data(), cover.data.size());
    CachedCover cached;
    if (!BuildCoverCache(cover.data, cache_dir_, hash, &cached)) {
      return 0;
    }

    cover_insert.BindText(1, hash);
    cover_insert.BindInt64(2, cached.width);
    cover_insert.BindInt64(3, cached.height);
    cover_insert.BindText(4, cached.file_name);
    const bool inserted = cover_insert.Execute();
    cover_insert.Reset();
    if (!inserted) {
      return 0;
    }

    std::uint64_t cover_id = 0;
    cover_select.BindText(1, hash);
    if (cover_select.Step()) {
      cover_id = static_cast<std::uint64_t>(cover_select.ColumnInt64(0));
    }
    cover_select.Reset();
    return cover_id;
  };
  Statement upsert(
      *database_,
      "INSERT INTO tracks(path_key, size, mtime, duration_ms, codec, title, "
      "artist, album, track_no, disc_no, year, cover_id, missing, "
      "last_seen_at, sample_rate, bits_per_sample, added_at) "
      "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, ?12, 0, ?13, ?14, "
      "?15, ?13) "
      "ON CONFLICT(path_key) DO UPDATE SET "
      "size = excluded.size, mtime = excluded.mtime, "
      "duration_ms = excluded.duration_ms, codec = excluded.codec, "
      "title = excluded.title, artist = excluded.artist, "
      "album = excluded.album, track_no = excluded.track_no, "
      "disc_no = excluded.disc_no, year = excluded.year, "
      "cover_id = excluded.cover_id, missing = 0, "
      "sample_rate = excluded.sample_rate, "
      "bits_per_sample = excluded.bits_per_sample, "
      "last_seen_at = excluded.last_seen_at;");
  if (!select.valid() || !touch.valid() || !revive.valid() ||
      !update_cover.valid() || !cover_insert.valid() || !cover_select.valid() ||
      !upsert.valid()) {
    return NOPEMUSIC_ERROR_IO;
  }

  if (!database_->Exec("BEGIN;")) {
    return NOPEMUSIC_ERROR_IO;
  }

  int processed = 0;
  bool failed = false;

  const fs::directory_options options =
      fs::directory_options::skip_permission_denied;
  fs::recursive_directory_iterator iterator(root_path, options, error);
  if (error) {
    return NOPEMUSIC_ERROR_IO;
  }
  const fs::recursive_directory_iterator end;
  for (; iterator != end; iterator.increment(error)) {
    if (cancel_requested_.load()) {
      database_->Exec("ROLLBACK;");
      Log(LogLevel::kInfo, "library: scan cancelled");
      return NOPEMUSIC_ERROR_CANCELLED;
    }
    const fs::directory_entry& entry = *iterator;
    // Excludes apply to the name of every entry, not only to files: a matched
    // directory is pruned from the walk instead of being filtered file by file.
    if (entry.is_directory(error)) {
      error.clear();
      if (MatchesAnyExclude(excludes, entry.path())) {
        iterator.disable_recursion_pending();
      }
      continue;
    }
    error.clear();
    if (MatchesAnyExclude(excludes, entry.path())) {
      continue;
    }
    if (!entry.is_regular_file(error) || error) {
      error.clear();
      continue;
    }
    if (!IsAudioFile(entry.path())) {
      continue;
    }

    const std::string path_utf8 = ToUtf8(entry.path());
    const std::string path_key = NormalizePathKey(path_utf8);
    if (path_key.empty()) {
      continue;
    }

    const std::uintmax_t size = entry.file_size(error);
    if (error) {
      error.clear();
      continue;
    }
    const std::int64_t mtime = FileMtimeMillis(entry.path(), error);
    if (error) {
      error.clear();
      continue;
    }

    select.BindText(1, path_key);
    const bool exists = select.Step();
    std::int64_t previous_size = 0;
    std::int64_t previous_mtime = 0;
    bool was_missing = false;
    bool cover_checked = false;
    if (exists) {
      previous_size = select.ColumnInt64(0);
      previous_mtime = select.ColumnInt64(1);
      was_missing = select.ColumnInt64(2) != 0;
      cover_checked = !select.ColumnIsNull(3);
    }
    select.Reset();

    const bool unchanged =
        exists && previous_size == static_cast<std::int64_t>(size) &&
        previous_mtime == mtime;

    if (unchanged && !was_missing && cover_checked) {
      touch.BindInt64(1, scan_started);
      touch.BindText(2, path_key);
      failed = !touch.Execute();
      touch.Reset();
      ++result.skipped;
    } else if (unchanged && !was_missing) {
      // Backfill cover art for libraries scanned before covers were supported.
      std::uint64_t cover_id = 0;
      TrackMetadata metadata;
      if (!cache_dir_.empty() &&
          ReadTrackMetadata(path_utf8.c_str(), &metadata)) {
        cover_id = store_cover(metadata.cover);
      }
      update_cover.BindInt64(1, static_cast<std::int64_t>(cover_id));
      update_cover.BindInt64(2, scan_started);
      update_cover.BindText(3, path_key);
      failed = !update_cover.Execute();
      update_cover.Reset();
      ++result.skipped;
    } else if (unchanged) {
      revive.BindInt64(1, scan_started);
      revive.BindText(2, path_key);
      failed = !revive.Execute();
      revive.Reset();
      ++result.updated;
    } else {
      TrackMetadata metadata;
      if (!ReadTrackMetadata(path_utf8.c_str(), &metadata)) {
        metadata = TrackMetadata{};
      }

      const std::uint64_t cover_id = store_cover(metadata.cover);

      upsert.BindText(1, path_key);
      upsert.BindInt64(2, static_cast<std::int64_t>(size));
      upsert.BindInt64(3, mtime);
      upsert.BindInt64(4, metadata.duration_ms);
      upsert.BindText(5, metadata.codec);
      upsert.BindText(6, metadata.title);
      upsert.BindText(7, metadata.artist);
      upsert.BindText(8, metadata.album);
      upsert.BindInt64(9, metadata.track_no);
      upsert.BindInt64(10, metadata.disc_no);
      upsert.BindInt64(11, metadata.year);
      if (cover_id == 0) {
        upsert.BindNull(12);
      } else {
        upsert.BindInt64(12, static_cast<std::int64_t>(cover_id));
      }
      upsert.BindInt64(13, scan_started);
      upsert.BindInt64(14, metadata.sample_rate);
      upsert.BindInt64(15, metadata.bits_per_sample);
      failed = !upsert.Execute();
      upsert.Reset();
      if (exists) {
        ++result.updated;
      } else {
        ++result.added;
      }
    }

    if (failed) {
      break;
    }

    ++processed;
    if (sink && processed % 50 == 0) {
      sink(static_cast<std::uint64_t>(processed), path_utf8);
    }
    if (processed % kCommitEvery == 0) {
      if (!database_->Exec("COMMIT;") || !database_->Exec("BEGIN;")) {
        failed = true;
        break;
      }
    }
  }

  if (failed) {
    database_->Exec("ROLLBACK;");
    return NOPEMUSIC_ERROR_IO;
  }

  if (!database_->Exec("COMMIT;")) {
    database_->Exec("ROLLBACK;");
    return NOPEMUSIC_ERROR_IO;
  }
  if (sink) {
    sink(static_cast<std::uint64_t>(processed), std::string());
  }
  if (cancel_requested_.load()) {
    Log(LogLevel::kInfo, "library: scan cancelled after commit");
    return NOPEMUSIC_ERROR_CANCELLED;
  }

  const std::string pattern =
      EscapeLike(TrimTrailingSlashes(root_key)) + "/%";
  Statement mark(*database_,
                 "UPDATE tracks SET missing = 1 "
                 "WHERE missing = 0 AND last_seen_at < ?1 "
                 "AND path_key LIKE ?2 ESCAPE '\\';");
  if (!mark.valid()) {
    return NOPEMUSIC_ERROR_IO;
  }
  mark.BindInt64(1, scan_started);
  mark.BindText(2, pattern);
  if (!mark.Execute()) {
    return NOPEMUSIC_ERROR_IO;
  }
  result.missing = static_cast<std::uint64_t>(database_->Changes());

  if (!RefreshAggregates()) {
    return NOPEMUSIC_ERROR_IO;
  }
  CleanupCoverCache();

  *totals = result;
  Log(LogLevel::kInfo,
      "library: scan finished, added " + std::to_string(result.added) +
          ", updated " + std::to_string(result.updated) + ", skipped " +
          std::to_string(result.skipped) + ", missing " +
          std::to_string(result.missing));
  return NOPEMUSIC_OK;
}

void Library::CleanupCoverCache() {
  if (cache_dir_.empty()) {
    return;
  }

  Statement statement(*database_, "SELECT file FROM covers;");
  if (!statement.valid()) {
    return;
  }

  std::unordered_set<std::string> referenced;
  while (statement.Step()) {
    const std::string file = statement.ColumnText(0);
    if (file.empty()) {
      continue;
    }
    referenced.insert(file);
    constexpr const char* kSuffix = "-512.webp";
    if (file.size() > std::strlen(kSuffix) &&
        file.compare(file.size() - std::strlen(kSuffix), std::strlen(kSuffix),
                     kSuffix) == 0) {
      referenced.insert(file.substr(0, file.size() - std::strlen(kSuffix)) +
                        "-128.webp");
    }
  }

  std::error_code error;
  const fs::path directory(ToU8String(cache_dir_.c_str()));
  for (const auto& entry : fs::directory_iterator(directory, error)) {
    if (error || !entry.is_regular_file()) {
      continue;
    }
    const std::string name = ToUtf8(entry.path().filename());
    if (referenced.find(name) == referenced.end()) {
      fs::remove(entry.path(), error);
      error.clear();
    }
  }
}

bool Library::RefreshAggregates() {
  return database_->Exec(
             "INSERT INTO artists(name) "
             "SELECT DISTINCT artist FROM tracks "
             "WHERE missing = 0 AND artist <> '' "
             "ON CONFLICT(name) DO NOTHING;") &&
         database_->Exec(
             "INSERT INTO albums(name, album_artist, year, cover_id) "
             "SELECT album, artist, MAX(year), MAX(cover_id) FROM tracks "
             "WHERE missing = 0 AND album <> '' "
             "GROUP BY album, artist "
             "ON CONFLICT(name, album_artist) DO UPDATE SET "
             "year = excluded.year, "
             "cover_id = COALESCE(excluded.cover_id, albums.cover_id);") &&
         database_->Exec(
             "DELETE FROM artists WHERE name NOT IN "
             "(SELECT DISTINCT artist FROM tracks "
             "WHERE missing = 0 AND artist <> '');") &&
         database_->Exec(
             "DELETE FROM albums WHERE NOT EXISTS "
             "(SELECT 1 FROM tracks t WHERE t.missing = 0 "
             "AND t.album = albums.name AND t.artist = albums.album_artist);");
}

void Library::SetScanProgressSink(ScanProgressSink sink) {
  std::lock_guard<std::mutex> lock(progress_mutex_);
  progress_sink_ = std::move(sink);
}

void Library::SetScanExcludes(std::vector<std::string> patterns) {
  std::vector<std::string> cleaned;
  cleaned.reserve(patterns.size());
  for (std::string& pattern : patterns) {
    const auto first = std::find_if_not(
        pattern.begin(), pattern.end(),
        [](unsigned char character) { return std::isspace(character) != 0; });
    const auto last = std::find_if_not(
        pattern.rbegin(), pattern.rend(),
        [](unsigned char character) { return std::isspace(character) != 0; })
                          .base();
    if (first < last) {
      cleaned.emplace_back(first, last);
    }
  }
  std::lock_guard<std::mutex> lock(exclude_mutex_);
  exclude_patterns_ = std::move(cleaned);
}

void Library::CancelScan() {
  if (scan_active_.load()) {
    cancel_requested_.store(true);
  }
}

nopemusic_status Library::MarkPlayed(std::uint64_t track_id) {
  Statement update(
      *database_,
      "UPDATE tracks SET play_count = play_count + 1, last_played_at = ?1 "
      "WHERE id = ?2;");
  if (!update.valid()) {
    return NOPEMUSIC_ERROR_IO;
  }
  update.BindInt64(1, NowMillis());
  update.BindInt64(2, static_cast<std::int64_t>(track_id));
  if (!update.Execute()) {
    Log(LogLevel::kError, "library: mark played failed");
    return NOPEMUSIC_ERROR_IO;
  }
  return NOPEMUSIC_OK;
}

nopemusic_status Library::RemoveTrack(std::uint64_t track_id) {
  Statement remove(*database_, "DELETE FROM tracks WHERE id = ?1;");
  if (!remove.valid()) {
    return NOPEMUSIC_ERROR_IO;
  }
  remove.BindInt64(1, static_cast<std::int64_t>(track_id));
  if (!remove.Execute()) {
    Log(LogLevel::kError, "library: remove track failed");
    return NOPEMUSIC_ERROR_IO;
  }
  if (!RefreshAggregates()) {
    return NOPEMUSIC_ERROR_IO;
  }
  Log(LogLevel::kInfo,
      "library: removed track " + std::to_string(track_id));
  return NOPEMUSIC_OK;
}

nopemusic_status Library::UpdateTrackMetadata(std::uint64_t track_id,
                                               const std::string& title,
                                               const std::string& artist,
                                               const std::string& album,
                                               int year) {
  Statement update(*database_,
                   "UPDATE tracks SET title = ?1, artist = ?2, album = ?3, "
                   "year = ?4 WHERE id = ?5;");
  if (!update.valid()) {
    return NOPEMUSIC_ERROR_IO;
  }
  update.BindText(1, title);
  update.BindText(2, artist);
  update.BindText(3, album);
  update.BindInt64(4, year);
  update.BindInt64(5, static_cast<std::int64_t>(track_id));
  if (!update.Execute()) {
    Log(LogLevel::kError, "library: update track failed");
    return NOPEMUSIC_ERROR_IO;
  }
  if (!RefreshAggregates()) {
    return NOPEMUSIC_ERROR_IO;
  }
  Log(LogLevel::kInfo,
      "library: updated track " + std::to_string(track_id));
  return NOPEMUSIC_OK;
}

std::uint64_t Library::TrackCount() const {
  Statement statement(*database_,
                      "SELECT COUNT(*) FROM tracks WHERE missing = 0;");
  if (!statement.valid() || !statement.Step()) {
    return 0;
  }
  return static_cast<std::uint64_t>(statement.ColumnInt64(0));
}

std::uint64_t Library::AlbumCount() const {
  Statement statement(*database_, "SELECT COUNT(*) FROM albums;");
  if (!statement.valid() || !statement.Step()) {
    return 0;
  }
  return static_cast<std::uint64_t>(statement.ColumnInt64(0));
}

std::uint64_t Library::ArtistCount() const {
  Statement statement(*database_, "SELECT COUNT(*) FROM artists;");
  if (!statement.valid() || !statement.Step()) {
    return 0;
  }
  return static_cast<std::uint64_t>(statement.ColumnInt64(0));
}

nopemusic_status Library::QueryTracks(std::uint64_t offset,
                                       std::uint32_t limit,
                                       std::vector<TrackRow>* out) const {
  if (out == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  out->clear();
  if (limit == 0) {
    return NOPEMUSIC_OK;
  }

  Statement statement(
      *database_,
      "SELECT t.id, t.duration_ms, t.track_no, t.disc_no, t.year, "
      "t.title, t.artist, t.album, t.path_key, t.cover_id, c.file, "
      "t.sample_rate, t.bits_per_sample, t.play_count, t.last_played_at, "
      "t.added_at "
      "FROM tracks t LEFT JOIN covers c ON c.id = t.cover_id "
      "WHERE t.missing = 0 ORDER BY t.path_key LIMIT ?1 OFFSET ?2;");
  if (!statement.valid()) {
    return NOPEMUSIC_ERROR_IO;
  }
  statement.BindInt64(1, static_cast<std::int64_t>(limit));
  statement.BindInt64(2, static_cast<std::int64_t>(offset));

  while (statement.Step()) {
    TrackRow row;
    row.id = static_cast<std::uint64_t>(statement.ColumnInt64(0));
    row.duration_ms = statement.ColumnInt64(1);
    row.track_no = static_cast<int>(statement.ColumnInt64(2));
    row.disc_no = static_cast<int>(statement.ColumnInt64(3));
    row.year = static_cast<int>(statement.ColumnInt64(4));
    row.title = statement.ColumnText(5);
    row.artist = statement.ColumnText(6);
    row.album = statement.ColumnText(7);
    row.path = statement.ColumnText(8);
    row.cover_id = static_cast<std::uint64_t>(statement.ColumnInt64(9));
    row.cover_file = CoverPath(statement.ColumnText(10));
    row.sample_rate = static_cast<int>(statement.ColumnInt64(11));
    row.bits_per_sample = static_cast<int>(statement.ColumnInt64(12));
    row.play_count = statement.ColumnInt64(13);
    row.last_played_at = statement.ColumnInt64(14);
    row.added_at = statement.ColumnInt64(15);
    out->push_back(std::move(row));
    if (out->size() >= limit) {
      break;
    }
  }
  return NOPEMUSIC_OK;
}

nopemusic_status Library::QueryAlbums(std::uint64_t offset,
                                       std::uint32_t limit,
                                       std::vector<AlbumRow>* out) const {
  if (out == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  out->clear();
  if (limit == 0) {
    return NOPEMUSIC_OK;
  }

  Statement statement(
      *database_,
      "SELECT a.id, a.name, a.album_artist, a.year, a.cover_id, c.file, "
      "(SELECT COUNT(*) FROM tracks t WHERE t.missing = 0 "
      "AND t.album = a.name AND t.artist = a.album_artist) "
      "FROM albums a LEFT JOIN covers c ON c.id = a.cover_id "
      "ORDER BY a.name, a.album_artist LIMIT ?1 OFFSET ?2;");
  if (!statement.valid()) {
    return NOPEMUSIC_ERROR_IO;
  }
  statement.BindInt64(1, static_cast<std::int64_t>(limit));
  statement.BindInt64(2, static_cast<std::int64_t>(offset));

  while (statement.Step()) {
    AlbumRow row;
    row.id = static_cast<std::uint64_t>(statement.ColumnInt64(0));
    row.name = statement.ColumnText(1);
    row.album_artist = statement.ColumnText(2);
    row.year = statement.ColumnInt64(3);
    row.cover_id = static_cast<std::uint64_t>(statement.ColumnInt64(4));
    row.cover_file = CoverPath(statement.ColumnText(5));
    row.track_count = static_cast<std::uint64_t>(statement.ColumnInt64(6));
    out->push_back(std::move(row));
    if (out->size() >= limit) {
      break;
    }
  }
  return NOPEMUSIC_OK;
}

nopemusic_status Library::QueryArtists(std::uint64_t offset,
                                        std::uint32_t limit,
                                        std::vector<ArtistRow>* out) const {
  if (out == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  out->clear();
  if (limit == 0) {
    return NOPEMUSIC_OK;
  }

  Statement statement(
      *database_,
      "SELECT a.id, a.name, "
      "(SELECT COUNT(*) FROM tracks t WHERE t.missing = 0 "
      "AND t.artist = a.name) "
      "FROM artists a ORDER BY a.name LIMIT ?1 OFFSET ?2;");
  if (!statement.valid()) {
    return NOPEMUSIC_ERROR_IO;
  }
  statement.BindInt64(1, static_cast<std::int64_t>(limit));
  statement.BindInt64(2, static_cast<std::int64_t>(offset));

  while (statement.Step()) {
    ArtistRow row;
    row.id = static_cast<std::uint64_t>(statement.ColumnInt64(0));
    row.name = statement.ColumnText(1);
    row.track_count = static_cast<std::uint64_t>(statement.ColumnInt64(2));
    out->push_back(std::move(row));
    if (out->size() >= limit) {
      break;
    }
  }
  return NOPEMUSIC_OK;
}

}  // namespace nope::music
