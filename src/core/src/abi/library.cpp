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

struct nope_music_library {
  std::unique_ptr<nope::music::Library> impl;
};

extern "C" nope_music_status nope_music_library_open(
    const char* database_path_utf8, nope_music_library** out_library) {
  if (database_path_utf8 == nullptr || out_library == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_library = nullptr;

  std::unique_ptr<nope::music::Library> library;
  const nope_music_status status =
      nope::music::Library::Open(database_path_utf8, &library);
  if (status != NOPE_MUSIC_OK) {
    return status;
  }

  auto handle = std::make_unique<nope_music_library>();
  handle->impl = std::move(library);
  *out_library = handle.release();
  return NOPE_MUSIC_OK;
}

extern "C" void nope_music_library_close(nope_music_library* library) {
  delete library;
}

extern "C" nope_music_status nope_music_library_set_cache_dir(
    nope_music_library* library, const char* cache_dir_utf8) {
  if (library == nullptr || cache_dir_utf8 == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  library->impl->SetCacheDir(cache_dir_utf8);
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_library_scan(
    nope_music_library* library, const char* root_path_utf8,
    nope_music_scan_result* result) {
  if (library == nullptr || root_path_utf8 == nullptr || result == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }

  nope::music::ScanTotals totals;
  const nope_music_status status = library->impl->Scan(root_path_utf8, &totals);
  if (status != NOPE_MUSIC_OK) {
    return status;
  }

  result->added = totals.added;
  result->updated = totals.updated;
  result->skipped = totals.skipped;
  result->missing = totals.missing;
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_library_set_scan_progress_callback(
    nope_music_library* library, nope_music_scan_progress_callback callback,
    void* user_data) {
  if (library == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (callback == nullptr) {
    library->impl->SetScanProgressSink(nullptr);
    return NOPE_MUSIC_OK;
  }
  library->impl->SetScanProgressSink(
      [callback, user_data](std::uint64_t scanned, const std::string& path) {
        callback(scanned, path.empty() ? nullptr : path.c_str(), user_data);
      });
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_library_cancel_scan(
    nope_music_library* library) {
  if (library == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  library->impl->CancelScan();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_library_remove_track(
    nope_music_library* library, uint64_t track_id) {
  if (library == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  return library->impl->RemoveTrack(track_id);
}

extern "C" nope_music_status nope_music_library_track_count(
    const nope_music_library* library, uint64_t* out_count) {
  if (library == nullptr || out_count == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_count = library->impl->TrackCount();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_library_album_count(
    const nope_music_library* library, uint64_t* out_count) {
  if (library == nullptr || out_count == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_count = library->impl->AlbumCount();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_library_artist_count(
    const nope_music_library* library, uint64_t* out_count) {
  if (library == nullptr || out_count == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_count = library->impl->ArtistCount();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_library_query_tracks(
    const nope_music_library* library, uint64_t offset, uint32_t limit,
    nope_music_track_info* out_tracks, uint32_t capacity,
    uint32_t* out_count) {
  if (library == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!PrepareOutput(out_tracks, capacity, out_count)) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (capacity == 0 || limit == 0) {
    return NOPE_MUSIC_OK;
  }

  std::vector<nope::music::TrackRow> rows;
  const nope_music_status status = library->impl->QueryTracks(offset, limit, &rows);
  if (status != NOPE_MUSIC_OK) {
    return status;
  }

  const uint32_t count =
      std::min<uint32_t>(capacity, static_cast<uint32_t>(rows.size()));
  for (uint32_t i = 0; i < count; ++i) {
    const nope::music::TrackRow& row = rows[i];
    nope_music_track_info& info = out_tracks[i];
    info.id = row.id;
    info.cover_id = row.cover_id;
    info.duration_ms = row.duration_ms;
    info.track_no = row.track_no;
    info.disc_no = row.disc_no;
    info.year = row.year;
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
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_library_query_albums(
    const nope_music_library* library, uint64_t offset, uint32_t limit,
    nope_music_album_info* out_albums, uint32_t capacity,
    uint32_t* out_count) {
  if (library == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!PrepareOutput(out_albums, capacity, out_count)) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (capacity == 0 || limit == 0) {
    return NOPE_MUSIC_OK;
  }

  std::vector<nope::music::AlbumRow> rows;
  const nope_music_status status = library->impl->QueryAlbums(offset, limit, &rows);
  if (status != NOPE_MUSIC_OK) {
    return status;
  }

  const uint32_t count =
      std::min<uint32_t>(capacity, static_cast<uint32_t>(rows.size()));
  for (uint32_t i = 0; i < count; ++i) {
    const nope::music::AlbumRow& row = rows[i];
    nope_music_album_info& info = out_albums[i];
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
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_library_query_artists(
    const nope_music_library* library, uint64_t offset, uint32_t limit,
    nope_music_artist_info* out_artists, uint32_t capacity,
    uint32_t* out_count) {
  if (library == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!PrepareOutput(out_artists, capacity, out_count)) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (capacity == 0 || limit == 0) {
    return NOPE_MUSIC_OK;
  }

  std::vector<nope::music::ArtistRow> rows;
  const nope_music_status status =
      library->impl->QueryArtists(offset, limit, &rows);
  if (status != NOPE_MUSIC_OK) {
    return status;
  }

  const uint32_t count =
      std::min<uint32_t>(capacity, static_cast<uint32_t>(rows.size()));
  for (uint32_t i = 0; i < count; ++i) {
    const nope::music::ArtistRow& row = rows[i];
    nope_music_artist_info& info = out_artists[i];
    info.id = row.id;
    info.track_count = row.track_count;
    CopyText(info.name, sizeof(info.name), row.name, kArtistTruncated,
             &info.flags);
  }
  *out_count = count;
  return NOPE_MUSIC_OK;
}
