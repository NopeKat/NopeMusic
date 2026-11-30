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

typedef enum nope_music_repeat_mode {
  NOPE_MUSIC_REPEAT_SEQUENTIAL = 0,
  NOPE_MUSIC_REPEAT_ONE = 1,
  NOPE_MUSIC_REPEAT_ALL = 2,
  NOPE_MUSIC_REPEAT_SHUFFLE = 3
} nope_music_repeat_mode;

typedef enum nope_music_event_type {
  NOPE_MUSIC_EVENT_TRACK_CHANGED = 0,
  NOPE_MUSIC_EVENT_QUEUE_FINISHED = 1,
  NOPE_MUSIC_EVENT_DEVICE_LOST = 2,
  NOPE_MUSIC_EVENT_DEVICE_REOPENED = 3,
  NOPE_MUSIC_EVENT_ERROR = 4
} nope_music_event_type;

// Invoked on the engine's dispatch thread; message is only valid for the
// duration of the call. Callbacks must not call back into the player.
typedef void (*nope_music_event_callback)(int type, const char* message_utf8,
                                          void* user_data);
nope_music_status nope_music_player_set_event_callback(
    nope_music_player* player, nope_music_event_callback callback,
    void* user_data);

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
nope_music_status nope_music_player_previous(nope_music_player* player);

nope_music_status nope_music_player_seek(nope_music_player* player,
                                         int64_t position_ms);
nope_music_status nope_music_player_position_ms(const nope_music_player* player,
                                                int64_t* out_position_ms);
nope_music_status nope_music_player_duration_ms(const nope_music_player* player,
                                                int64_t* out_duration_ms);

nope_music_status nope_music_player_set_volume(nope_music_player* player,
                                               int volume);
nope_music_status nope_music_player_volume(const nope_music_player* player,
                                           int* out_volume);
nope_music_status nope_music_player_set_muted(nope_music_player* player,
                                              int muted);
nope_music_status nope_music_player_muted(const nope_music_player* player,
                                          int* out_muted);

nope_music_status nope_music_player_set_repeat_mode(
    nope_music_player* player, nope_music_repeat_mode mode);
nope_music_status nope_music_player_repeat_mode(
    const nope_music_player* player, nope_music_repeat_mode* out_mode);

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
