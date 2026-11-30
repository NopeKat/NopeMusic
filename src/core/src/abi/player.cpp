#include "player.h"

#include <new>

#include "status.h"
#include "version.h"
#include "playback/playback_state.h"

struct nope_music_player {
  nope::music::PlaybackStateMachine machine;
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

extern "C" nope_music_status nope_music_player_play(nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->machine.Play() ? NOPE_MUSIC_OK : NOPE_MUSIC_ERROR_INVALID_STATE;
}

extern "C" nope_music_status nope_music_player_pause(nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->machine.Pause() ? NOPE_MUSIC_OK : NOPE_MUSIC_ERROR_INVALID_STATE;
}

extern "C" nope_music_status nope_music_player_stop(nope_music_player* player) {
  if (player == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  return player->machine.Stop() ? NOPE_MUSIC_OK : NOPE_MUSIC_ERROR_INVALID_STATE;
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
