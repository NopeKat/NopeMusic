#include <cstring>

#include "player.h"
#include "status.h"
#include "version.h"

#include "test_support.h"

int main() {
  NOPE_CHECK(nope_music_abi_version() == NOPE_MUSIC_ABI_VERSION);
  NOPE_CHECK(std::strcmp(nope_music_version_string(),
                         NOPE_MUSIC_VERSION_STRING) == 0);
  NOPE_CHECK(std::strcmp(nope_music_status_message(NOPE_MUSIC_OK), "ok") == 0);

  nope_music_player* player = nope_music_player_open();
  NOPE_CHECK(player != nullptr);
  NOPE_CHECK(nope_music_player_state(player) == NOPE_MUSIC_PLAYBACK_STOPPED);

  NOPE_CHECK(nope_music_player_play(player) == NOPE_MUSIC_OK);
  NOPE_CHECK(nope_music_player_state(player) == NOPE_MUSIC_PLAYBACK_PLAYING);
  NOPE_CHECK(nope_music_player_play(player) == NOPE_MUSIC_ERROR_INVALID_STATE);

  NOPE_CHECK(nope_music_player_pause(player) == NOPE_MUSIC_OK);
  NOPE_CHECK(nope_music_player_state(player) == NOPE_MUSIC_PLAYBACK_PAUSED);

  NOPE_CHECK(nope_music_player_stop(player) == NOPE_MUSIC_OK);
  NOPE_CHECK(nope_music_player_state(player) == NOPE_MUSIC_PLAYBACK_STOPPED);

  NOPE_CHECK(nope_music_player_play(nullptr) ==
             NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK(nope_music_player_state(nullptr) == NOPE_MUSIC_PLAYBACK_STOPPED);

  nope_music_player_close(player);

  return report_test("abi_test");
}
