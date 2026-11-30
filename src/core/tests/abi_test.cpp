#include <cstring>
#include <filesystem>
#include <system_error>

#include "library.h"
#include "player.h"
#include "status.h"
#include "version.h"

#include "test_support.h"

NOPE_TEST(version_and_status) {
  NOPE_CHECK_EQ(nope_music_abi_version(), 2);
  NOPE_CHECK_EQ(nope_music_abi_version(), NOPE_MUSIC_ABI_VERSION);
  NOPE_CHECK(std::strcmp(nope_music_version_string(),
                         NOPE_MUSIC_VERSION_STRING) == 0);
  NOPE_CHECK(std::strcmp(nope_music_status_message(NOPE_MUSIC_OK), "ok") == 0);
  NOPE_CHECK(std::strcmp(nope_music_status_message(
                             NOPE_MUSIC_ERROR_INVALID_STATE),
                         "invalid state") == 0);
}

NOPE_TEST(player_lifecycle) {
  nope_music_player* player = nope_music_player_open();
  NOPE_CHECK(player != nullptr);
  NOPE_CHECK_EQ(nope_music_player_state(player), NOPE_MUSIC_PLAYBACK_STOPPED);

  NOPE_CHECK_EQ(nope_music_player_play(player), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_state(player), NOPE_MUSIC_PLAYBACK_PLAYING);
  NOPE_CHECK_EQ(nope_music_player_play(player),
                NOPE_MUSIC_ERROR_INVALID_STATE);

  NOPE_CHECK_EQ(nope_music_player_pause(player), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_state(player), NOPE_MUSIC_PLAYBACK_PAUSED);

  NOPE_CHECK_EQ(nope_music_player_stop(player), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_state(player), NOPE_MUSIC_PLAYBACK_STOPPED);

  nope_music_player_close(player);
}

NOPE_TEST(null_argument_handling) {
  NOPE_CHECK_EQ(nope_music_player_play(nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_pause(nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_stop(nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_state(nullptr), NOPE_MUSIC_PLAYBACK_STOPPED);
}

NOPE_TEST(set_source_rejects_null_argument) {
  nope_music_player* player = nope_music_player_open();
  NOPE_CHECK(player != nullptr);
  NOPE_CHECK_EQ(nope_music_player_set_source(nullptr, "track.wav"),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_set_source(player, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  nope_music_player_close(player);
}

NOPE_TEST(library_lifecycle_and_null_arguments) {
  const std::filesystem::path database = "abi-library-test.db";
  std::error_code error;
  std::filesystem::remove(database, error);

  nope_music_library* library = nullptr;
  NOPE_CHECK_EQ(nope_music_library_open(nullptr, &library),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_library_open("abi-library-test.db", nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_library_scan(nullptr, "root", nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_library_track_count(nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);

  NOPE_CHECK_EQ(nope_music_library_open("abi-library-test.db", &library),
                NOPE_MUSIC_OK);
  NOPE_CHECK(library != nullptr);

  uint64_t count = 1;
  NOPE_CHECK_EQ(nope_music_library_track_count(library, &count), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(count, 0u);

  nope_music_scan_result result{};
  NOPE_CHECK_EQ(nope_music_library_scan(library, "no-such-directory", &result),
                NOPE_MUSIC_ERROR_IO);

  nope_music_library_close(library);
  nope_music_library_close(nullptr);

  std::filesystem::remove(database, error);
  std::filesystem::remove("abi-library-test.db-wal", error);
  std::filesystem::remove("abi-library-test.db-shm", error);
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "abi_test");
}
