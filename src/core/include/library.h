#pragma once

#include <stddef.h>
#include <stdint.h>

#include "status.h"

#ifdef __cplusplus
extern "C" {
#endif

#define NOPEMUSIC_TEXT_SHORT 256
#define NOPEMUSIC_TEXT_PATH 1024

typedef struct nopemusic_library nopemusic_library;

typedef struct nopemusic_scan_result {
  uint64_t added;
  uint64_t updated;
  uint64_t skipped;
  uint64_t missing;
} nopemusic_scan_result;

// Set struct_size to sizeof the structure before the call. Flags are set by the
// core; bit 0 path, 1 title, 2 artist, 3 album, 4 cover_file were truncated.
typedef struct nopemusic_track_info {
  uint32_t struct_size;
  uint32_t flags;
  uint64_t id;
  uint64_t cover_id;
  int64_t duration_ms;
  int32_t track_no;
  int32_t disc_no;
  int32_t year;
  char title[NOPEMUSIC_TEXT_SHORT];
  char artist[NOPEMUSIC_TEXT_SHORT];
  char album[NOPEMUSIC_TEXT_SHORT];
  char path[NOPEMUSIC_TEXT_PATH];
  char cover_file[NOPEMUSIC_TEXT_PATH];
  int32_t sample_rate;
  int32_t bits_per_sample;
  int64_t play_count;
  int64_t last_played_at;
  int64_t added_at;
} nopemusic_track_info;

typedef struct nopemusic_album_info {
  uint32_t struct_size;
  uint32_t flags;
  uint64_t id;
  uint64_t cover_id;
  uint64_t track_count;
  int64_t year;
  char name[NOPEMUSIC_TEXT_SHORT];
  char album_artist[NOPEMUSIC_TEXT_SHORT];
  char cover_file[NOPEMUSIC_TEXT_PATH];
} nopemusic_album_info;

typedef struct nopemusic_artist_info {
  uint32_t struct_size;
  uint32_t flags;
  uint64_t id;
  uint64_t track_count;
  char name[NOPEMUSIC_TEXT_SHORT];
} nopemusic_artist_info;

// Opens (and creates when absent) the SQLite media library file.
nopemusic_status nopemusic_library_open(const char* database_path_utf8,
                                          nopemusic_library** out_library);
void nopemusic_library_close(nopemusic_library* library);

// Optional directory for extracted cover art. Must be set before scanning for
// cover_id and cover_file to be populated.
nopemusic_status nopemusic_library_set_cache_dir(
    nopemusic_library* library, const char* cache_dir_utf8);

// Scans a directory synchronously; size and mtime decide whether a track is
// re-read, and vanished files are flagged missing rather than deleted.
nopemusic_status nopemusic_library_scan(nopemusic_library* library,
                                          const char* root_path_utf8,
                                          nopemusic_scan_result* result);

// Optional progress sink invoked while scanning; current_path is only valid
// for the duration of the call. Reported counts are files examined so far.
typedef void (*nopemusic_scan_progress_callback)(
    uint64_t scanned, const char* current_path_utf8, void* user_data);

nopemusic_status nopemusic_library_set_scan_progress_callback(
    nopemusic_library* library, nopemusic_scan_progress_callback callback,
    void* user_data);

// Asks a running scan to stop; it returns NOPEMUSIC_ERROR_CANCELLED after
// rolling back the current batch.
nopemusic_status nopemusic_library_cancel_scan(nopemusic_library* library);

// Wildcard patterns matched case-insensitively against the name of every file
// and directory below a scan root; '*' spans any run and '?' one character. A
// matched directory is pruned instead of being walked. Passing zero patterns
// clears the list. Takes effect for the next scan.
nopemusic_status nopemusic_library_set_scan_excludes(
    nopemusic_library* library, const char* const* patterns, size_t count);

// Removes one indexed track; the file on disk is left untouched.
nopemusic_status nopemusic_library_remove_track(
    nopemusic_library* library, uint64_t track_id);

// Records one play: bumps play_count and stamps last_played_at. Smart lists
// ("never played", "recently played") are built from those two columns.
nopemusic_status nopemusic_library_mark_played(
    nopemusic_library* library, uint64_t track_id);

// Replaces the editable metadata of one indexed track. The next full scan may
// overwrite these values again when the file itself changes.
nopemusic_status nopemusic_library_update_track(
    nopemusic_library* library, uint64_t track_id, const char* title_utf8,
    const char* artist_utf8, const char* album_utf8, int32_t year);

// Counts indexed tracks that are not flagged missing.
nopemusic_status nopemusic_library_track_count(
    const nopemusic_library* library, uint64_t* out_count);
nopemusic_status nopemusic_library_album_count(
    const nopemusic_library* library, uint64_t* out_count);
nopemusic_status nopemusic_library_artist_count(
    const nopemusic_library* library, uint64_t* out_count);

// Index-based pagination. out_count receives the number of rows written.
nopemusic_status nopemusic_library_query_tracks(
    const nopemusic_library* library, uint64_t offset, uint32_t limit,
    nopemusic_track_info* out_tracks, uint32_t capacity, uint32_t* out_count);
nopemusic_status nopemusic_library_query_albums(
    const nopemusic_library* library, uint64_t offset, uint32_t limit,
    nopemusic_album_info* out_albums, uint32_t capacity, uint32_t* out_count);
nopemusic_status nopemusic_library_query_artists(
    const nopemusic_library* library, uint64_t offset, uint32_t limit,
    nopemusic_artist_info* out_artists, uint32_t capacity,
    uint32_t* out_count);

// Reads embedded lyrics for one file. The result is UTF-8 and NUL-terminated
// when capacity is greater than zero. out_length receives the full byte length
// so callers can detect truncation.
nopemusic_status nopemusic_track_lyrics(const char* path_utf8,
                                        char* out_lyrics, uint32_t capacity,
                                        uint32_t* out_length);

// Technical stream parameters of one file, for the shell's properties panel.
// A zero sample rate, channel count, bit depth or bit rate means the decoder
// could not report that value. Flags: bit 0 container, 1 codec were truncated.
typedef struct nopemusic_track_stream {
  uint32_t struct_size;
  uint32_t flags;
  int64_t duration_ms;
  int64_t bit_rate;
  int64_t file_size;
  int32_t sample_rate;
  int32_t channel_count;
  int32_t bits_per_sample;
  char container[NOPEMUSIC_TEXT_SHORT];
  char codec[NOPEMUSIC_TEXT_SHORT];
} nopemusic_track_stream;

nopemusic_status nopemusic_track_read_stream_info(
    const char* path_utf8, nopemusic_track_stream* out_info);

#ifdef __cplusplus
}
#endif
