#pragma once

#include <stddef.h>
#include <stdint.h>

#include "status.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct nopemusic_player nopemusic_player;

typedef enum nopemusic_playback_state {
  NOPEMUSIC_PLAYBACK_STOPPED = 0,
  NOPEMUSIC_PLAYBACK_PLAYING = 1,
  NOPEMUSIC_PLAYBACK_PAUSED = 2
} nopemusic_playback_state;

typedef enum nopemusic_repeat_mode {
  NOPEMUSIC_REPEAT_SEQUENTIAL = 0,
  NOPEMUSIC_REPEAT_ONE = 1,
  NOPEMUSIC_REPEAT_ALL = 2,
  NOPEMUSIC_REPEAT_SHUFFLE = 3
} nopemusic_repeat_mode;

typedef enum nopemusic_event_type {
  NOPEMUSIC_EVENT_TRACK_CHANGED = 0,
  NOPEMUSIC_EVENT_QUEUE_FINISHED = 1,
  NOPEMUSIC_EVENT_DEVICE_LOST = 2,
  NOPEMUSIC_EVENT_DEVICE_REOPENED = 3,
  NOPEMUSIC_EVENT_ERROR = 4
} nopemusic_event_type;

// Invoked on the engine's dispatch thread; message is only valid for the
// duration of the call. Callbacks must not call back into the player.
typedef void (*nopemusic_event_callback)(int type, const char* message_utf8,
                                          void* user_data);
nopemusic_status nopemusic_player_set_event_callback(
    nopemusic_player* player, nopemusic_event_callback callback,
    void* user_data);

nopemusic_player* nopemusic_player_open(void);
void nopemusic_player_close(nopemusic_player* player);

// Loads and decodes a file so the next play() reaches the output device. Only
// valid while stopped; the call blocks until decoding finishes.
nopemusic_status nopemusic_player_set_source(nopemusic_player* player,
                                               const char* path_utf8);

// Replaces the queue. Only valid while stopped. Playback advances through the
// queue without stopping the output, so adjacent files are gapless at the
// buffer level.
nopemusic_status nopemusic_player_set_queue(nopemusic_player* player,
                                              const char* const* paths,
                                              size_t count);
// Appends without interrupting playback.
nopemusic_status nopemusic_player_append_queue(nopemusic_player* player,
                                                const char* const* paths,
                                                size_t count);
// Inserts the paths immediately after the current track.
nopemusic_status nopemusic_player_insert_next(nopemusic_player* player,
                                               const char* const* paths,
                                               size_t count);
nopemusic_status nopemusic_player_clear_queue(nopemusic_player* player);

// Skips to the next queued track; valid while playing or paused.
nopemusic_status nopemusic_player_next(nopemusic_player* player);
nopemusic_status nopemusic_player_previous(nopemusic_player* player);

nopemusic_status nopemusic_player_seek(nopemusic_player* player,
                                         int64_t position_ms);
nopemusic_status nopemusic_player_position_ms(const nopemusic_player* player,
                                                int64_t* out_position_ms);
nopemusic_status nopemusic_player_duration_ms(const nopemusic_player* player,
                                                int64_t* out_duration_ms);

// Five peaking bands: 60, 250, 1000, 4000 and 12000 Hz. Gains are in dB,
// clamped to [-12, 12]; an all-zero array bypasses the filters.
nopemusic_status nopemusic_player_set_equalizer(nopemusic_player* player,
                                                  const float* gains_db,
                                                  size_t count);

nopemusic_status nopemusic_player_set_volume(nopemusic_player* player,
                                               int volume);
nopemusic_status nopemusic_player_volume(const nopemusic_player* player,
                                           int* out_volume);
nopemusic_status nopemusic_player_set_muted(nopemusic_player* player,
                                              int muted);
nopemusic_status nopemusic_player_muted(const nopemusic_player* player,
                                          int* out_muted);

nopemusic_status nopemusic_player_set_repeat_mode(
    nopemusic_player* player, nopemusic_repeat_mode mode);
nopemusic_status nopemusic_player_repeat_mode(
    const nopemusic_player* player, nopemusic_repeat_mode* out_mode);

nopemusic_status nopemusic_player_play(nopemusic_player* player);
nopemusic_status nopemusic_player_pause(nopemusic_player* player);
nopemusic_status nopemusic_player_stop(nopemusic_player* player);

// Size of the current output's ring underruns and whether a real device is in
// use (false means the headless fallback is active).
nopemusic_status nopemusic_player_underrun_count(const nopemusic_player* player,
                                                   uint64_t* out_count);
nopemusic_status nopemusic_player_has_device(const nopemusic_player* player,
                                               int* out_has_device);

// Returns STOPPED once the queue has played to its end.
nopemusic_playback_state nopemusic_player_state(const nopemusic_player* player);

#define NOPEMUSIC_DEVICE_ID_LENGTH 1024
#define NOPEMUSIC_DEVICE_NAME_LENGTH 256

// One render endpoint. id is the platform's stable endpoint string and is what
// nopemusic_player_set_output_device expects; name is for display only, and
// flags bit 0 marks a truncated name.
typedef struct nopemusic_audio_device {
  uint32_t struct_size;
  uint32_t flags;
  int32_t is_default;
  char id[NOPEMUSIC_DEVICE_ID_LENGTH];
  char name[NOPEMUSIC_DEVICE_NAME_LENGTH];
} nopemusic_audio_device;

// Enumerates active render endpoints. Index order is stable for one call only;
// pass an empty id to set_output_device to follow the system default again.
uint32_t nopemusic_audio_output_device_count(void);
nopemusic_status nopemusic_audio_output_device_info(
    uint32_t index, nopemusic_audio_device* out_device);

// Pins the output endpoint; the switch happens on the playback thread, and a
// paused or playing queue resumes at the current position. An empty or null
// string restores "follow system default".
nopemusic_status nopemusic_player_set_output_device(
    nopemusic_player* player, const char* device_id_utf8);
nopemusic_status nopemusic_player_output_device(
    const nopemusic_player* player, char* out_device_id, uint32_t capacity,
    uint32_t* out_length);

#ifdef __cplusplus
}
#endif
