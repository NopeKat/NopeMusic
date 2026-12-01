#include "player.h"

#include <cstring>
#include <new>
#include <string>
#include <vector>

#include "audio/audio_devices.h"
#include "playback/playback_state.h"
#include "playback/player_engine.h"
#include "status.h"
#include "version.h"

namespace {

struct CallbackState {
  nopemusic_event_callback callback = nullptr;
  void* user_data = nullptr;
};

}  // namespace

// Callback state is declared before the engine so it outlives the dispatcher
// thread that dereferences it during shutdown.
struct nopemusic_player {
  CallbackState events;
  nope::music::PlaybackStateMachine machine;
  nope::music::PlayerEngine engine;
};

extern "C" int nopemusic_abi_version(void) {
  return NOPEMUSIC_ABI_VERSION_ITERATION;
}

extern "C" const char* nopemusic_abi_version_string(void) {
  return NOPEMUSIC_ABI_VERSION_STRING;
}

extern "C" const char* nopemusic_version_string(void) {
  return NOPEMUSIC_VERSION_STRING;
}

extern "C" nopemusic_player* nopemusic_player_open(void) {
  auto* player = new (std::nothrow) nopemusic_player();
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

extern "C" void nopemusic_player_close(nopemusic_player* player) {
  delete player;
}

extern "C" nopemusic_status nopemusic_player_set_event_callback(
    nopemusic_player* player, nopemusic_event_callback callback,
    void* user_data) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  player->events.callback = callback;
  player->events.user_data = user_data;
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_set_source(
    nopemusic_player* player, const char* path_utf8) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (player->engine.finished()) {
    // The queue played out on its own; allow loading a new selection.
    player->machine.Reset();
  }
  if (player->machine.State() != nope::music::PlaybackState::Stopped) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.SetSource(path_utf8);
}

extern "C" nopemusic_status nopemusic_player_set_queue(
    nopemusic_player* player, const char* const* paths, size_t count) {
  if (player == nullptr || paths == nullptr || count == 0) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (player->engine.finished()) {
    player->machine.Reset();
  }
  if (player->machine.State() != nope::music::PlaybackState::Stopped) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.SetQueue(paths, count);
}

extern "C" nopemusic_status nopemusic_player_append_queue(
    nopemusic_player* player, const char* const* paths, size_t count) {
  if (player == nullptr || paths == nullptr || count == 0) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.AppendToQueue(paths, count);
}

extern "C" nopemusic_status nopemusic_player_insert_next(
    nopemusic_player* player, const char* const* paths, size_t count) {
  if (player == nullptr || paths == nullptr || count == 0) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.InsertNext(paths, count);
}

extern "C" nopemusic_status nopemusic_player_clear_queue(
    nopemusic_player* player) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (player->engine.finished()) {
    player->machine.Reset();
  }
  if (player->machine.State() != nope::music::PlaybackState::Stopped) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.ClearQueue();
}

extern "C" nopemusic_status nopemusic_player_next(nopemusic_player* player) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!player->engine.has_source()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.Next();
}

extern "C" nopemusic_status nopemusic_player_previous(
    nopemusic_player* player) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!player->engine.has_source()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.Previous();
}

extern "C" nopemusic_status nopemusic_player_seek(nopemusic_player* player,
                                                    int64_t position_ms) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.Seek(position_ms);
}

extern "C" nopemusic_status nopemusic_player_position_ms(
    const nopemusic_player* player, int64_t* out_position_ms) {
  if (player == nullptr || out_position_ms == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_position_ms = player->engine.PositionMs();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_duration_ms(
    const nopemusic_player* player, int64_t* out_duration_ms) {
  if (player == nullptr || out_duration_ms == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_duration_ms = player->engine.DurationMs();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_set_equalizer(
    nopemusic_player* player, const float* gains_db, size_t count) {
  if (player == nullptr || gains_db == nullptr || count == 0) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.SetEqualizer(gains_db, count);
}

extern "C" nopemusic_status nopemusic_player_set_volume(
    nopemusic_player* player, int volume) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.SetVolume(volume);
}

extern "C" nopemusic_status nopemusic_player_volume(
    const nopemusic_player* player, int* out_volume) {
  if (player == nullptr || out_volume == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_volume = player->engine.volume();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_set_muted(
    nopemusic_player* player, int muted) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.SetMuted(muted != 0);
}

extern "C" nopemusic_status nopemusic_player_muted(
    const nopemusic_player* player, int* out_muted) {
  if (player == nullptr || out_muted == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_muted = player->engine.muted() ? 1 : 0;
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_set_repeat_mode(
    nopemusic_player* player, nopemusic_repeat_mode mode) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.SetRepeatMode(static_cast<int>(mode));
}

extern "C" nopemusic_status nopemusic_player_repeat_mode(
    const nopemusic_player* player, nopemusic_repeat_mode* out_mode) {
  if (player == nullptr || out_mode == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_mode = static_cast<nopemusic_repeat_mode>(player->engine.repeat_mode());
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_underrun_count(
    const nopemusic_player* player, uint64_t* out_count) {
  if (player == nullptr || out_count == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_count = player->engine.underrun_count();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_has_device(
    const nopemusic_player* player, int* out_has_device) {
  if (player == nullptr || out_has_device == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  *out_has_device = player->engine.using_device() ? 1 : 0;
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_play(nopemusic_player* player) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (player->engine.finished()) {
    // The queue played out on its own; allow a fresh run from the first track.
    player->machine.Reset();
  }
  if (!player->machine.CanPlay()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  if (player->engine.has_source()) {
    const nopemusic_status status = player->engine.Play();
    if (status != NOPEMUSIC_OK) {
      return status;
    }
  }
  player->machine.Play();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_pause(nopemusic_player* player) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!player->machine.CanPause()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  if (player->engine.has_source()) {
    const nopemusic_status status = player->engine.Pause();
    if (status != NOPEMUSIC_OK &&
        status != NOPEMUSIC_ERROR_INVALID_STATE) {
      return status;
    }
  }
  player->machine.Pause();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_stop(nopemusic_player* player) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (!player->machine.CanStop()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  if (player->engine.has_source()) {
    const nopemusic_status status = player->engine.Stop();
    if (status != NOPEMUSIC_OK) {
      return status;
    }
  }
  player->machine.Stop();
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_playback_state nopemusic_player_state(
    const nopemusic_player* player) {
  if (player == nullptr) {
    return NOPEMUSIC_PLAYBACK_STOPPED;
  }
  if (player->engine.has_source() && player->engine.finished()) {
    return NOPEMUSIC_PLAYBACK_STOPPED;
  }
  switch (player->machine.State()) {
    case nope::music::PlaybackState::Playing:
      return NOPEMUSIC_PLAYBACK_PLAYING;
    case nope::music::PlaybackState::Paused:
      return NOPEMUSIC_PLAYBACK_PAUSED;
    case nope::music::PlaybackState::Stopped:
    default:
      return NOPEMUSIC_PLAYBACK_STOPPED;
  }
}

namespace {

void CopyDeviceText(char* destination, std::size_t capacity,
                    const std::string& text, uint32_t bit, uint32_t* flags) {
  const std::size_t copy = text.size() < capacity - 1 ? text.size() : capacity - 1;
  if (copy > 0) {
    std::memcpy(destination, text.data(), copy);
  }
  destination[copy] = '\0';
  if (text.size() > copy) {
    *flags |= bit;
  }
}

}  // namespace

extern "C" uint32_t nopemusic_audio_output_device_count(void) {
  return static_cast<uint32_t>(
      nope::music::EnumerateAudioOutputDevices().size());
}

extern "C" nopemusic_status nopemusic_audio_output_device_info(
    uint32_t index, nopemusic_audio_device* out_device) {
  if (out_device == nullptr ||
      out_device->struct_size < sizeof(nopemusic_audio_device)) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  const std::vector<nope::music::AudioDeviceInfo> devices =
      nope::music::EnumerateAudioOutputDevices();
  if (index >= devices.size()) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  const nope::music::AudioDeviceInfo& device = devices[index];
  out_device->flags = 0;
  out_device->is_default = device.is_default ? 1 : 0;
  CopyDeviceText(out_device->id, sizeof(out_device->id), device.id, 1u,
                 &out_device->flags);
  CopyDeviceText(out_device->name, sizeof(out_device->name), device.name, 2u,
                 &out_device->flags);
  return NOPEMUSIC_OK;
}

extern "C" nopemusic_status nopemusic_player_set_output_device(
    nopemusic_player* player, const char* device_id_utf8) {
  if (player == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->engine.SetOutputDevice(device_id_utf8);
}

extern "C" nopemusic_status nopemusic_player_output_device(
    const nopemusic_player* player, char* out_device_id, uint32_t capacity,
    uint32_t* out_length) {
  if (player == nullptr || out_length == nullptr ||
      (out_device_id == nullptr && capacity > 0)) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  const std::string id = player->engine.output_device();
  *out_length = static_cast<uint32_t>(id.size());
  if (capacity == 0) {
    return NOPEMUSIC_OK;
  }
  const std::size_t copy =
      id.size() < capacity - 1 ? id.size() : capacity - 1;
  if (copy > 0) {
    std::memcpy(out_device_id, id.data(), copy);
  }
  out_device_id[copy] = '\0';
  return NOPEMUSIC_OK;
}
