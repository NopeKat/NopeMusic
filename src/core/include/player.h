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

nope_music_status nope_music_player_play(nope_music_player* player);
nope_music_status nope_music_player_pause(nope_music_player* player);
nope_music_status nope_music_player_stop(nope_music_player* player);

nope_music_playback_state nope_music_player_state(const nope_music_player* player);

#ifdef __cplusplus
}
#endif
