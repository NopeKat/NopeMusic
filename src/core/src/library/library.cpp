#include "library/library.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>

#include "audio/media_probe.h"
#include "library/path_key.h"
#include "library/schema.h"
#include "storage/database.h"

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
  const auto converted = std::chrono::time_point_cast<std::chrono::milliseconds>(
      time - fs::file_time_type::clock::now() +
      std::chrono::system_clock::now());
  return converted.time_since_epoch().count();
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

nope_music_status Library::Open(const char* database_path_utf8,
                                std::unique_ptr<Library>* out) {
  if (database_path_utf8 == nullptr || out == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }

  std::unique_ptr<Database> database;
  const nope_music_status opened = Database::Open(database_path_utf8, &database);
  if (opened != NOPE_MUSIC_OK) {
    return opened;
  }

  const nope_music_status schema = InitializeSchema(*database);
  if (schema != NOPE_MUSIC_OK) {
    return schema;
  }

  *out = std::unique_ptr<Library>(new Library(std::move(database)));
  return NOPE_MUSIC_OK;
}

nope_music_status Library::Scan(const char* root_utf8, ScanTotals* totals) {
  if (root_utf8 == nullptr || totals == nullptr || root_utf8[0] == '\0') {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }

  std::error_code error;
  const fs::path root_path(ToU8String(root_utf8));
  if (!fs::is_directory(root_path, error) || error) {
    return NOPE_MUSIC_ERROR_IO;
  }

  const std::string root_key = NormalizePathKey(root_utf8);
  if (root_key.empty()) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }

  const std::int64_t scan_started = NowMillis();
  ScanTotals result;

  Statement select(*database_,
                   "SELECT size, mtime, missing FROM tracks WHERE path_key = ?1;");
  Statement touch(*database_,
                  "UPDATE tracks SET last_seen_at = ?1 WHERE path_key = ?2;");
  Statement revive(*database_,
                   "UPDATE tracks SET last_seen_at = ?1, missing = 0 "
                   "WHERE path_key = ?2;");
  Statement upsert(
      *database_,
      "INSERT INTO tracks(path_key, size, mtime, duration_ms, codec, title, "
      "artist, album, track_no, disc_no, year, missing, last_seen_at) "
      "VALUES(?1, ?2, ?3, ?4, ?5, ?6, ?7, ?8, ?9, ?10, ?11, 0, ?12) "
      "ON CONFLICT(path_key) DO UPDATE SET "
      "size = excluded.size, mtime = excluded.mtime, "
      "duration_ms = excluded.duration_ms, codec = excluded.codec, "
      "title = excluded.title, artist = excluded.artist, "
      "album = excluded.album, track_no = excluded.track_no, "
      "disc_no = excluded.disc_no, year = excluded.year, "
      "missing = 0, last_seen_at = excluded.last_seen_at;");
  if (!select.valid() || !touch.valid() || !revive.valid() ||
      !upsert.valid()) {
    return NOPE_MUSIC_ERROR_IO;
  }

  if (!database_->Exec("BEGIN;")) {
    return NOPE_MUSIC_ERROR_IO;
  }

  int processed = 0;
  bool failed = false;

  const fs::directory_options options =
      fs::directory_options::skip_permission_denied;
  fs::recursive_directory_iterator iterator(root_path, options, error);
  if (error) {
    return NOPE_MUSIC_ERROR_IO;
  }
  const fs::recursive_directory_iterator end;
  for (; iterator != end; iterator.increment(error)) {
    const fs::directory_entry& entry = *iterator;
    if (!entry.is_regular_file(error) || error) {
      error.clear();
      continue;
    }
    if (!IsAudioFile(entry.path())) {
      continue;
    }

    const std::string path_key = NormalizePathKey(ToUtf8(entry.path()));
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
    if (exists) {
      previous_size = select.ColumnInt64(0);
      previous_mtime = select.ColumnInt64(1);
      was_missing = select.ColumnInt64(2) != 0;
    }
    select.Reset();

    const bool unchanged =
        exists && previous_size == static_cast<std::int64_t>(size) &&
        previous_mtime == mtime;

    if (unchanged && !was_missing) {
      touch.BindInt64(1, scan_started);
      touch.BindText(2, path_key);
      failed = !touch.Execute();
      touch.Reset();
      ++result.skipped;
    } else if (unchanged) {
      revive.BindInt64(1, scan_started);
      revive.BindText(2, path_key);
      failed = !revive.Execute();
      revive.Reset();
      ++result.updated;
    } else {
      TrackMetadata metadata;
      if (!ReadTrackMetadata(ToUtf8(entry.path()).c_str(), &metadata)) {
        metadata = TrackMetadata{};
      }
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
      upsert.BindInt64(12, scan_started);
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
    if (processed % kCommitEvery == 0) {
      if (!database_->Exec("COMMIT;") || !database_->Exec("BEGIN;")) {
        failed = true;
        break;
      }
    }
  }

  if (failed) {
    database_->Exec("ROLLBACK;");
    return NOPE_MUSIC_ERROR_IO;
  }

  if (!database_->Exec("COMMIT;")) {
    database_->Exec("ROLLBACK;");
    return NOPE_MUSIC_ERROR_IO;
  }

  const std::string pattern =
      EscapeLike(TrimTrailingSlashes(root_key)) + "/%";
  Statement mark(*database_,
                 "UPDATE tracks SET missing = 1 "
                 "WHERE missing = 0 AND last_seen_at < ?1 "
                 "AND path_key LIKE ?2 ESCAPE '\\';");
  if (!mark.valid()) {
    return NOPE_MUSIC_ERROR_IO;
  }
  mark.BindInt64(1, scan_started);
  mark.BindText(2, pattern);
  if (!mark.Execute()) {
    return NOPE_MUSIC_ERROR_IO;
  }
  result.missing = static_cast<std::uint64_t>(database_->Changes());

  *totals = result;
  return NOPE_MUSIC_OK;
}

std::uint64_t Library::TrackCount() const {
  Statement statement(*database_,
                      "SELECT COUNT(*) FROM tracks WHERE missing = 0;");
  if (!statement.valid() || !statement.Step()) {
    return 0;
  }
  return static_cast<std::uint64_t>(statement.ColumnInt64(0));
}

}  // namespace nope::music
