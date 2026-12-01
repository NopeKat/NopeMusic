#include "library.h"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include "library/library.h"
#include "status.h"

namespace {

constexpr uint32_t kPathTruncated = 1u << 0;
constexpr uint32_t kTitleTruncated = 1u << 1;
constexpr uint32_t kArtistTruncated = 1u << 2;
constexpr uint32_t kAlbumTruncated = 1u << 3;
constexpr uint32_t kCoverTruncated = 1u << 4;

// Copies UTF-8 text without splitting a code point and records truncation.
void CopyText(char* destination, std::size_t capacity, const std::string& value,
              uint32_t truncation_bit, uint32_t* flags) {
  if (destination == nullptr || capacity == 0) {
    return;
  }
  std::size_t length = std::min(value.size(), capacity - 1);
  while (length > 0 &&
         (static_cast<unsigned char>(value[length]) & 0xC0u) == 0x80u) {
    --length;
  }
  std::memcpy(destination, value.data(), length);
  destination[length] = '\0';
  if (length < value.size()) {
    *flags |= truncation_bit;
  }
}

template <typename T>
bool PrepareOutput(T* destination, uint32_t capacity, uint32_t* out_count) {
  if (out_count == nullptr) {
    return false;
  }
  *out_count = 0;
  if (capacity == 0) {
    return true;
  }
  if (destination == nullptr) {
    return false;
  }
  for (uint32_t i = 0; i < capacity; ++i) {
    if (destination[i].struct_size < sizeof(T)) {
      return false;
    }
    const uint32_t declared = destination[i].struct_size;
    std::memset(&destination[i], 0, sizeof(T));
    destination[i].struct_size = declared > sizeof(T) ? declared
                                                      : static_cast<uint32_t>(sizeof(T));
  }
  return true;
}

}  // namespace

struct nopemusic_library {
  std::unique_ptr<nope::music::Library> impl;
};

extern "C" nopemusic_status nopemusic_library_open(
    const char* database_path_utf8, nopemusic_library** out_library) {
  if (database_path_utf8 == nullptr || out_library == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_library = nullptr;

  std::unique_ptr<nope::music::Library> library;
  const nopemusic_status status =
      nope::music::Library::Open(database_path_utf8, &library);
  if (status != NOPEMUSIC_OK) {
    return status;
  }

  auto handle = std::make_unique<nopemusic_library>();
  handle->impl = std::move(library);
  *out_library = handle.release();
  return NOPEMUSIC_OK;
}

extern "C" void nopemusic_library_close(nopemusic_library* library) {
  delete library;
}

extern "C" nopemusic_status nopemusic_library_set_cache_dir(
    nopemusic_library* library, const char* cache_dir_utf8) {
  if (library == nullptr || cache_dir_utf8 == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  library->impl->SetCacheDir(cache_dir_utf8);
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_scan(
    nopemusic_library* library, const char* root_path_utf8,
    nopemusic_scan_result* result) {
  if (library == nullptr || root_path_utf8 == nullptr || result == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  nope::music::ScanTotals totals;
  const nopemusic_status status = library->impl->Scan(root_path_utf8, &totals);
  if (status != NOPEMUSIC_OK) {
    return status;
  }

  result->added = totals.added;
  result->updated = totals.updated;
  result->skipped = totals.skipped;
  result->missing = totals.missing;
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_set_scan_progress_callback(
    nopemusic_library* library, nopemusic_scan_progress_callback callback,
    void* user_data) {
  if (library == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (callback == nullptr) {
    library->impl->SetScanProgressSink(nullptr);
    return NOPEMUSIC_OK;
  }
  library->impl->SetScanProgressSink(
      [callback, user_data](std::uint64_t scanned, const std::string& path) {
        callback(scanned, path.empty() ? nullptr : path.c_str(), user_data);
      });
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_cancel_scan(
    nopemusic_library* library) {
  if (library == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  library->impl->CancelScan();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_mark_played(
    nopemusic_library* library, uint64_t track_id) {
  if (library == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return library->impl->MarkPlayed(track_id);
}

extern "C" nopemusic_status nopemusic_library_set_scan_excludes(
    nopemusic_library* library, const char* const* patterns, size_t count) {
  if (library == nullptr || (patterns == nullptr && count > 0)) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  std::vector<std::string> excludes;
  excludes.reserve(count);
  for (size_t i = 0; i < count; ++i) {
    if (patterns[i] != nullptr) {
      excludes.emplace_back(patterns[i]);
    }
  }
  library->impl->SetScanExcludes(std::move(excludes));
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_remove_track(
    nopemusic_library* library, uint64_t track_id) {
  if (library == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return library->impl->RemoveTrack(track_id);
}

extern "C" nopemusic_status nopemusic_library_update_track(
    nopemusic_library* library, uint64_t track_id, const char* title_utf8,
    const char* artist_utf8, const char* album_utf8, int32_t year) {
  if (library == nullptr || title_utf8 == nullptr || artist_utf8 == nullptr ||
      album_utf8 == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return library->impl->UpdateTrackMetadata(
      track_id, title_utf8, artist_utf8, album_utf8, year);
}

extern "C" nopemusic_status nopemusic_library_track_count(
    const nopemusic_library* library, uint64_t* out_count) {
  if (library == nullptr || out_count == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_count = library->impl->TrackCount();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_album_count(
    const nopemusic_library* library, uint64_t* out_count) {
  if (library == nullptr || out_count == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_count = library->impl->AlbumCount();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_artist_count(
    const nopemusic_library* library, uint64_t* out_count) {
  if (library == nullptr || out_count == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_count = library->impl->ArtistCount();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_query_tracks(
    const nopemusic_library* library, uint64_t offset, uint32_t limit,
    nopemusic_track_info* out_tracks, uint32_t capacity,
    uint32_t* out_count) {
  if (library == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!PrepareOutput(out_tracks, capacity, out_count)) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (capacity == 0 || limit == 0) {
    return NOPEMUSIC_OK;
  }

  std::vector<nope::music::TrackRow> rows;
  const nopemusic_status status = library->impl->QueryTracks(offset, limit, &rows);
  if (status != NOPEMUSIC_OK) {
    return status;
  }

  const uint32_t count =
      std::min<uint32_t>(capacity, static_cast<uint32_t>(rows.size()));
  for (uint32_t i = 0; i < count; ++i) {
    const nope::music::TrackRow& row = rows[i];
    nopemusic_track_info& info = out_tracks[i];
    info.id = row.id;
    info.cover_id = row.cover_id;
    info.duration_ms = row.duration_ms;
    info.track_no = row.track_no;
    info.disc_no = row.disc_no;
    info.year = row.year;
    info.sample_rate = row.sample_rate;
    info.bits_per_sample = row.bits_per_sample;
    info.play_count = row.play_count;
    info.last_played_at = row.last_played_at;
    info.added_at = row.added_at;
    CopyText(info.title, sizeof(info.title), row.title, kTitleTruncated,
             &info.flags);
    CopyText(info.artist, sizeof(info.artist), row.artist, kArtistTruncated,
             &info.flags);
    CopyText(info.album, sizeof(info.album), row.album, kAlbumTruncated,
             &info.flags);
    CopyText(info.path, sizeof(info.path), row.path, kPathTruncated,
             &info.flags);
    CopyText(info.cover_file, sizeof(info.cover_file), row.cover_file,
             kCoverTruncated, &info.flags);
  }
  *out_count = count;
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_query_albums(
    const nopemusic_library* library, uint64_t offset, uint32_t limit,
    nopemusic_album_info* out_albums, uint32_t capacity,
    uint32_t* out_count) {
  if (library == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!PrepareOutput(out_albums, capacity, out_count)) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (capacity == 0 || limit == 0) {
    return NOPEMUSIC_OK;
  }

  std::vector<nope::music::AlbumRow> rows;
  const nopemusic_status status = library->impl->QueryAlbums(offset, limit, &rows);
  if (status != NOPEMUSIC_OK) {
    return status;
  }

  const uint32_t count =
      std::min<uint32_t>(capacity, static_cast<uint32_t>(rows.size()));
  for (uint32_t i = 0; i < count; ++i) {
    const nope::music::AlbumRow& row = rows[i];
    nopemusic_album_info& info = out_albums[i];
    info.id = row.id;
    info.cover_id = row.cover_id;
    info.track_count = row.track_count;
    info.year = row.year;
    CopyText(info.name, sizeof(info.name), row.name, kTitleTruncated,
             &info.flags);
    CopyText(info.album_artist, sizeof(info.album_artist), row.album_artist,
             kArtistTruncated, &info.flags);
    CopyText(info.cover_file, sizeof(info.cover_file), row.cover_file,
             kCoverTruncated, &info.flags);
  }
  *out_count = count;
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_library_query_artists(
    const nopemusic_library* library, uint64_t offset, uint32_t limit,
    nopemusic_artist_info* out_artists, uint32_t capacity,
    uint32_t* out_count) {
  if (library == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!PrepareOutput(out_artists, capacity, out_count)) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (capacity == 0 || limit == 0) {
    return NOPEMUSIC_OK;
  }

  std::vector<nope::music::ArtistRow> rows;
  const nopemusic_status status =
      library->impl->QueryArtists(offset, limit, &rows);
  if (status != NOPEMUSIC_OK) {
    return status;
  }

  const uint32_t count =
      std::min<uint32_t>(capacity, static_cast<uint32_t>(rows.size()));
  for (uint32_t i = 0; i < count; ++i) {
    const nope::music::ArtistRow& row = rows[i];
    nopemusic_artist_info& info = out_artists[i];
    info.id = row.id;
    info.track_count = row.track_count;
    CopyText(info.name, sizeof(info.name), row.name, kArtistTruncated,
             &info.flags);
  }
  *out_count = count;
  return NOPEMUSIC_OK;
}
