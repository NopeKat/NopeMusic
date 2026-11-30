#pragma once

#include <stdint.h>

#include "status.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NOPE_MUSIC_TEXT_SHORT 256
#define NOPE_MUSIC_TEXT_PATH 1024

typedef struct nope_music_library nope_music_library;

typedef struct nope_music_scan_result {
  uint64_t added;
  uint64_t updated;
  uint64_t skipped;
  uint64_t missing;
} nope_music_scan_result;

// Set struct_size to sizeof the structure before the call. Flags are set by the
// core; bit 0 path, 1 title, 2 artist, 3 album, 4 cover_file were truncated.
typedef struct nope_music_track_info {
  uint32_t struct_size;
  uint32_t flags;
  uint64_t id;
  uint64_t cover_id;
  int64_t duration_ms;
  int32_t track_no;
  int32_t disc_no;
  int32_t year;
  char title[NOPE_MUSIC_TEXT_SHORT];
  char artist[NOPE_MUSIC_TEXT_SHORT];
  char album[NOPE_MUSIC_TEXT_SHORT];
  char path[NOPE_MUSIC_TEXT_PATH];
  char cover_file[NOPE_MUSIC_TEXT_PATH];
} nope_music_track_info;

typedef struct nope_music_album_info {
  uint32_t struct_size;
  uint32_t flags;
  uint64_t id;
  uint64_t cover_id;
  uint64_t track_count;
  int64_t year;
  char name[NOPE_MUSIC_TEXT_SHORT];
  char album_artist[NOPE_MUSIC_TEXT_SHORT];
  char cover_file[NOPE_MUSIC_TEXT_PATH];
} nope_music_album_info;

typedef struct nope_music_artist_info {
  uint32_t struct_size;
  uint32_t flags;
  uint64_t id;
  uint64_t track_count;
  char name[NOPE_MUSIC_TEXT_SHORT];
} nope_music_artist_info;

// Opens (and creates when absent) the SQLite media library file.
nope_music_status nope_music_library_open(const char* database_path_utf8,
                                          nope_music_library** out_library);
void nope_music_library_close(nope_music_library* library);

// Optional directory for extracted cover art. Must be set before scanning for
// cover_id and cover_file to be populated.
nope_music_status nope_music_library_set_cache_dir(
    nope_music_library* library, const char* cache_dir_utf8);

// Scans a directory synchronously; size and mtime decide whether a track is
// re-read, and vanished files are flagged missing rather than deleted.
nope_music_status nope_music_library_scan(nope_music_library* library,
                                          const char* root_path_utf8,
                                          nope_music_scan_result* result);

// Optional progress sink invoked while scanning; current_path is only valid
// for the duration of the call. Reported counts are files examined so far.
typedef void (*nope_music_scan_progress_callback)(
    uint64_t scanned, const char* current_path_utf8, void* user_data);

nope_music_status nope_music_library_set_scan_progress_callback(
    nope_music_library* library, nope_music_scan_progress_callback callback,
    void* user_data);

// Asks a running scan to stop; it returns NOPE_MUSIC_ERROR_CANCELLED after
// rolling back the current batch.
nope_music_status nope_music_library_cancel_scan(nope_music_library* library);

// Removes one indexed track; the file on disk is left untouched.
nope_music_status nope_music_library_remove_track(
    nope_music_library* library, uint64_t track_id);

// Counts indexed tracks that are not flagged missing.
nope_music_status nope_music_library_track_count(
    const nope_music_library* library, uint64_t* out_count);
nope_music_status nope_music_library_album_count(
    const nope_music_library* library, uint64_t* out_count);
nope_music_status nope_music_library_artist_count(
    const nope_music_library* library, uint64_t* out_count);

// Index-based pagination. out_count receives the number of rows written.
nope_music_status nope_music_library_query_tracks(
    const nope_music_library* library, uint64_t offset, uint32_t limit,
    nope_music_track_info* out_tracks, uint32_t capacity, uint32_t* out_count);
nope_music_status nope_music_library_query_albums(
    const nope_music_library* library, uint64_t offset, uint32_t limit,
    nope_music_album_info* out_albums, uint32_t capacity, uint32_t* out_count);
nope_music_status nope_music_library_query_artists(
    const nope_music_library* library, uint64_t offset, uint32_t limit,
    nope_music_artist_info* out_artists, uint32_t capacity,
    uint32_t* out_count);

#ifdef __cplusplus
}
#endif
