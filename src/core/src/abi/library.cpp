#include "library.h"

#include <memory>

#include "library/library.h"
#include "status.h"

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

extern "C" nope_music_status nope_music_library_track_count(
    const nope_music_library* library, uint64_t* out_count) {
  if (library == nullptr || out_count == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_count = library->impl->TrackCount();
  return NOPE_MUSIC_OK;
}
