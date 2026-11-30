#include "player.h"

#include <new>

#include "playback/playback_state.h"
#include "playback/player_engine.h"
#include "status.h"
#include "version.h"

struct nope_music_player {
  nope::music::PlaybackStateMachine machine;
  nope::music::PlayerEngine engine;
};

extern "C" int nope_music_abi_version(void) {
  return NOPE_MUSIC_ABI_VERSION;
}

extern "C" const char* nope_music_version_string(void) {
  return NOPE_MUSIC_VERSION_STRING;
}

extern "C" nope_music_player* nope_music_player_open(void) {
  return new (std::nothrow) nope_music_player();
}

extern "C" void nope_music_player_close(nope_music_player* player) {
  delete player;
}

extern "C" nope_music_status nope_music_player_set_source(
    nope_music_player* player, const char* path_utf8) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  if (player->machine.State() != nope::music::PlaybackState::Stopped) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  return player->engine.SetSource(path_utf8);
}

extern "C" nope_music_status nope_music_player_play(nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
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
