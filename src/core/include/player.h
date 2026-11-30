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

nope_music_status nope_music_player_play(nope_music_player* player);
nope_music_status nope_music_player_pause(nope_music_player* player);
nope_music_status nope_music_player_stop(nope_music_player* player);

nope_music_playback_state nope_music_player_state(const nope_music_player* player);

#ifdef __cplusplus
}
#endif
