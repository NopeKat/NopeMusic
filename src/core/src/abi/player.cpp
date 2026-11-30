#include "player.h"

#include <new>
#include <string>

#include "playback/playback_state.h"
#include "playback/player_engine.h"
#include "status.h"
#include "version.h"

namespace {

struct CallbackState {
  nope_music_event_callback callback = nullptr;
  void* user_data = nullptr;
};

}  // namespace

// Callback state is declared before the engine so it outlives the dispatcher
// thread that dereferences it during shutdown.
struct nope_music_player {
  CallbackState events;
  nope::music::PlaybackStateMachine machine;
  nope::music::PlayerEngine engine;
};

extern "C" int nope_music_abi_version(void) {
  return NOPE_MUSIC_ABI_VERSION_ITERATION;
}

extern "C" const char* nope_music_abi_version_string(void) {
  return NOPE_MUSIC_ABI_VERSION_STRING;
}

extern "C" const char* nope_music_version_string(void) {
  return NOPE_MUSIC_VERSION_STRING;
}

extern "C" nope_music_player* nope_music_player_open(void) {
  auto* player = new (std::nothrow) nope_music_player();
  if (player == nullptr) {
    return nullptr;
  }
  CallbackState* state = &player->events;
  player->engine.SetEventSink([state](int type, const std::string& message) {
    if (state->callback != nullptr) {
      state->callback(type, message.c_str(), state->user_data);
    }
  });
  return player;
}

extern "C" void nope_music_player_close(nope_music_player* player) {
  delete player;
}

extern "C" nope_music_status nope_music_player_set_event_callback(
    nope_music_player* player, nope_music_event_callback callback,
    void* user_data) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  player->events.callback = callback;
  player->events.user_data = user_data;
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_set_source(
    nope_music_player* player, const char* path_utf8) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (player->engine.finished()) {
    // The queue played out on its own; allow loading a new selection.
    player->machine.Reset();
  }
  if (player->machine.State() != nope::music::PlaybackState::Stopped) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.SetSource(path_utf8);
}

extern "C" nope_music_status nope_music_player_set_queue(
    nope_music_player* player, const char* const* paths, size_t count) {
  if (player == nullptr || paths == nullptr || count == 0) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (player->engine.finished()) {
    player->machine.Reset();
  }
  if (player->machine.State() != nope::music::PlaybackState::Stopped) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.SetQueue(paths, count);
}

extern "C" nope_music_status nope_music_player_clear_queue(
    nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (player->engine.finished()) {
    player->machine.Reset();
  }
  if (player->machine.State() != nope::music::PlaybackState::Stopped) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.ClearQueue();
}

extern "C" nope_music_status nope_music_player_next(nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!player->engine.has_source()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.Next();
}

extern "C" nope_music_status nope_music_player_previous(
    nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!player->engine.has_source()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.Previous();
}

extern "C" nope_music_status nope_music_player_seek(nope_music_player* player,
                                                    int64_t position_ms) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.Seek(position_ms);
}

extern "C" nope_music_status nope_music_player_position_ms(
    const nope_music_player* player, int64_t* out_position_ms) {
  if (player == nullptr || out_position_ms == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_position_ms = player->engine.PositionMs();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_duration_ms(
    const nope_music_player* player, int64_t* out_duration_ms) {
  if (player == nullptr || out_duration_ms == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_duration_ms = player->engine.DurationMs();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_set_volume(
    nope_music_player* player, int volume) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.SetVolume(volume);
}

extern "C" nope_music_status nope_music_player_volume(
    const nope_music_player* player, int* out_volume) {
  if (player == nullptr || out_volume == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_volume = player->engine.volume();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_set_muted(
    nope_music_player* player, int muted) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.SetMuted(muted != 0);
}

extern "C" nope_music_status nope_music_player_muted(
    const nope_music_player* player, int* out_muted) {
  if (player == nullptr || out_muted == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_muted = player->engine.muted() ? 1 : 0;
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_set_repeat_mode(
    nope_music_player* player, nope_music_repeat_mode mode) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.SetRepeatMode(static_cast<int>(mode));
}

extern "C" nope_music_status nope_music_player_repeat_mode(
    const nope_music_player* player, nope_music_repeat_mode* out_mode) {
  if (player == nullptr || out_mode == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_mode = static_cast<nope_music_repeat_mode>(player->engine.repeat_mode());
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_underrun_count(
    const nope_music_player* player, uint64_t* out_count) {
  if (player == nullptr || out_count == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_count = player->engine.underrun_count();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_has_device(
    const nope_music_player* player, int* out_has_device) {
  if (player == nullptr || out_has_device == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_has_device = player->engine.using_device() ? 1 : 0;
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_play(nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (player->engine.finished()) {
    // The queue played out on its own; allow a fresh run from the first track.
    player->machine.Reset();
  }
  if (!player->machine.CanPlay()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  if (player->engine.has_source()) {
    const nope_music_status status = player->engine.Play();
    if (status != NOPE_MUSIC_OK) {
      return status;
    }
  }
  player->machine.Play();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_pause(nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!player->machine.CanPause()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  if (player->engine.has_source()) {
    const nope_music_status status = player->engine.Pause();
    if (status != NOPE_MUSIC_OK &&
        status != NOPE_MUSIC_ERROR_INVALID_STATE) {
      return status;
    }
  }
  player->machine.Pause();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_status nope_music_player_stop(nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!player->machine.CanStop()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  if (player->engine.has_source()) {
    const nope_music_status status = player->engine.Stop();
    if (status != NOPE_MUSIC_OK) {
      return status;
    }
  }
  player->machine.Stop();
  return NOPE_MUSIC_OK;
}

extern "C" nope_music_playback_state nope_music_player_state(
    const nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_PLAYBACK_STOPPED;
  }
  if (player->engine.has_source() && player->engine.finished()) {
    return NOPE_MUSIC_PLAYBACK_STOPPED;
  }
  switch (player->machine.State()) {
    case nope::music::PlaybackState::Playing:
      return NOPE_MUSIC_PLAYBACK_PLAYING;
    case nope::music::PlaybackState::Paused:
      return NOPE_MUSIC_PLAYBACK_PAUSED;
    case nope::music::PlaybackState::Stopped:
    default:
      return NOPE_MUSIC_PLAYBACK_STOPPED;
  }
}
