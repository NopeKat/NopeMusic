#pragma once

#include <stddef.h>
#include <stdint.h>

#include "status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nope_music_player nope_music_player;

typedef enum nope_music_playback_state {
  NOPE_MUSIC_PLAYBACK_STOPPED = 0,
  NOPE_MUSIC_PLAYBACK_PLAYING = 1,
  NOPE_MUSIC_PLAYBACK_PAUSED = 2
} nope_music_playback_state;

nope_music_player* nope_music_player_open(void);
void nope_music_player_close(nope_music_player* player);

// Loads and decodes a file so the next play() reaches the output device. Only
// valid while stopped; the call blocks until decoding finishes.
nope_music_status nope_music_player_set_source(nope_music_player* player,
                                               const char* path_utf8);

// Replaces the queue. Only valid while stopped. Playback advances through the
// queue without stopping the output, so adjacent files are gapless at the
// buffer level.
nope_music_status nope_music_player_set_queue(nope_music_player* player,
                                              const char* const* paths,
                                              size_t count);
nope_music_status nope_music_player_clear_queue(nope_music_player* player);

// Skips to the next queued track; valid while playing or paused.
nope_music_status nope_music_player_next(nope_music_player* player);

nope_music_status nope_music_player_play(nope_music_player* player);
nope_music_status nope_music_player_pause(nope_music_player* player);
nope_music_status nope_music_player_stop(nope_music_player* player);

// Size of the current output's ring underruns and whether a real device is in
// use (false means the headless fallback is active).
nope_music_status nope_music_player_underrun_count(const nope_music_player* player,
                                                   uint64_t* out_count);
nope_music_status nope_music_player_has_device(const nope_music_player* player,
                                               int* out_has_device);

// Returns STOPPED once the queue has played to its end.
nope_music_playback_state nope_music_player_state(const nope_music_player* player);

#ifdef __cplusplus
}
#endif
