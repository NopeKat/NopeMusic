#pragma once

#include <stdint.h>

#include "status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nope_music_library nope_music_library;

typedef struct nope_music_scan_result {
  uint64_t added;
  uint64_t updated;
  uint64_t skipped;
  uint64_t missing;
} nope_music_scan_result;

// Opens (and creates when absent) the SQLite media library file.
nope_music_status nope_music_library_open(const char* database_path_utf8,
                                          nope_music_library** out_library);
void nope_music_library_close(nope_music_library* library);

// Scans a directory synchronously; size and mtime decide whether a track is
// re-read, and vanished files are flagged missing rather than deleted.
nope_music_status nope_music_library_scan(nope_music_library* library,
                                          const char* root_path_utf8,
                                          nope_music_scan_result* result);

// Counts indexed tracks that are not flagged missing.
nope_music_status nope_music_library_track_count(
    const nope_music_library* library, uint64_t* out_count);

#ifdef __cplusplus
}
#endif
