#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <string>
#include <system_error>
#include <thread>

#include "library.h"
#include "player.h"
#include "status.h"
#include "version.h"

#include "test_support.h"

#ifndef NOPE_FIXTURE_DIR
#define NOPE_FIXTURE_DIR ""
#endif

NOPE_TEST(version_and_status) {
  NOPE_CHECK_EQ(nope_music_abi_version(), 0);
  NOPE_CHECK(std::strcmp(nope_music_status_message(
                             NOPE_MUSIC_ERROR_CANCELLED),
                         "cancelled") == 0);
  NOPE_CHECK_EQ(nope_music_abi_version(), NOPE_MUSIC_ABI_VERSION_ITERATION);
  NOPE_CHECK(std::strcmp(nope_music_abi_version_string(),
                         NOPE_MUSIC_ABI_VERSION_STRING) == 0);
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
  NOPE_CHECK_EQ(nope_music_player_set_queue(nullptr, nullptr, 0),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_set_queue(player, nullptr, 1),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_clear_queue(nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_next(player), NOPE_MUSIC_ERROR_INVALID_STATE);
  NOPE_CHECK_EQ(nope_music_player_underrun_count(nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_has_device(nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  nope_music_player_close(player);
}

NOPE_TEST(rapid_play_pause_stop_cycles) {
  const std::string path = std::string(NOPE_FIXTURE_DIR) + "/sine_1s.wav";
  NOPE_CHECK(!path.empty());
  nope_music_player* player = nope_music_player_open();
  NOPE_CHECK(player != nullptr);

  for (int i = 0; i < 20; ++i) {
    NOPE_CHECK_EQ(nope_music_player_set_source(player, path.c_str()),
                  NOPE_MUSIC_OK);
    NOPE_CHECK_EQ(nope_music_player_play(player), NOPE_MUSIC_OK);
    NOPE_CHECK_EQ(nope_music_player_pause(player), NOPE_MUSIC_OK);
    NOPE_CHECK_EQ(nope_music_player_play(player), NOPE_MUSIC_OK);
    NOPE_CHECK_EQ(nope_music_player_stop(player), NOPE_MUSIC_OK);
  }

  NOPE_CHECK_EQ(nope_music_player_state(player), NOPE_MUSIC_PLAYBACK_STOPPED);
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
  NOPE_CHECK_EQ(nope_music_library_set_cache_dir(nullptr, "cache"),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_library_cancel_scan(nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_library_remove_track(nullptr, 1),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_library_set_scan_progress_callback(
                    nullptr, nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_library_query_tracks(nullptr, 0, 1, nullptr, 0,
                                                nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);

  nope_music_library_close(library);
  nope_music_library_close(nullptr);

  std::filesystem::remove(database, error);
  std::filesystem::remove("abi-library-test.db-wal", error);
  std::filesystem::remove("abi-library-test.db-shm", error);
}

NOPE_TEST(query_pagination_over_fixtures) {
  const std::string fixtures = NOPE_FIXTURE_DIR;
  NOPE_CHECK(!fixtures.empty());

  const std::filesystem::path database = "abi-query-test.db";
  std::error_code error;
  std::filesystem::remove(database, error);

  nope_music_library* library = nullptr;
  NOPE_CHECK_EQ(nope_music_library_open("abi-query-test.db", &library),
                NOPE_MUSIC_OK);
  NOPE_CHECK(library != nullptr);

  nope_music_scan_result scan{};
  NOPE_CHECK_EQ(nope_music_library_scan(library, fixtures.c_str(), &scan),
                NOPE_MUSIC_OK);
  NOPE_CHECK(scan.added >= 5);

  uint64_t total = 0;
  NOPE_CHECK_EQ(nope_music_library_track_count(library, &total), NOPE_MUSIC_OK);
  NOPE_CHECK(total >= 5);

  nope_music_track_info tracks[2]{};
  tracks[0].struct_size = sizeof(tracks[0]);
  tracks[1].struct_size = sizeof(tracks[1]);
  uint32_t written = 0;
  NOPE_CHECK_EQ(nope_music_library_query_tracks(library, 0, 2, tracks, 2,
                                                &written),
                NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(written, 2u);
  NOPE_CHECK(std::strlen(tracks[0].path) > 0);
  NOPE_CHECK(std::strlen(tracks[0].title) < NOPE_MUSIC_TEXT_SHORT);

  NOPE_CHECK_EQ(nope_music_library_query_tracks(library, 0, 2, tracks, 1,
                                                &written),
                NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(written, 1u);

  NOPE_CHECK_EQ(nope_music_library_query_tracks(library, 500, 2, tracks, 2,
                                                &written),
                NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(written, 0u);

  NOPE_CHECK_EQ(nope_music_library_query_tracks(library, 0, 2, nullptr, 0,
                                                &written),
                NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(written, 0u);

  uint64_t albums = 1;
  uint64_t artists = 1;
  NOPE_CHECK_EQ(nope_music_library_album_count(library, &albums), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_library_artist_count(library, &artists),
                NOPE_MUSIC_OK);

  nope_music_library_close(library);
  std::filesystem::remove(database, error);
  std::filesystem::remove("abi-query-test.db-wal", error);
  std::filesystem::remove("abi-query-test.db-shm", error);
}

namespace {

std::atomic<int> g_event_count{0};

extern "C" void CountEvent(int, const char*, void*) {
  g_event_count.fetch_add(1);
}

}  // namespace

NOPE_TEST(event_callback_is_invoked) {
  const std::string path = std::string(NOPE_FIXTURE_DIR) + "/sine_1s.wav";
  NOPE_CHECK(!path.empty());

  nope_music_player* player = nope_music_player_open();
  NOPE_CHECK(player != nullptr);
  g_event_count.store(0);
  NOPE_CHECK_EQ(nope_music_player_set_event_callback(
                    player, &CountEvent, nullptr),
                NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_set_source(player, path.c_str()),
                NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_play(player), NOPE_MUSIC_OK);

  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (nope_music_player_state(player) != NOPE_MUSIC_PLAYBACK_STOPPED &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }

  NOPE_CHECK(g_event_count.load() > 0);
  NOPE_CHECK_EQ(nope_music_player_set_event_callback(player, nullptr, nullptr),
                NOPE_MUSIC_OK);
  nope_music_player_close(player);
}

NOPE_TEST(set_queue_starts_playback) {
  const std::string first = std::string(NOPE_FIXTURE_DIR) + "/sine_1s.wav";
  const std::string second = std::string(NOPE_FIXTURE_DIR) + "/sine_1s.flac";
  NOPE_CHECK(!first.empty() && !second.empty());
  const char* paths[] = {first.c_str(), second.c_str()};

  nope_music_player* player = nope_music_player_open();
  NOPE_CHECK(player != nullptr);
  NOPE_CHECK_EQ(nope_music_player_set_queue(player, paths, 2), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_play(player), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_stop(player), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_state(player), NOPE_MUSIC_PLAYBACK_STOPPED);
  nope_music_player_close(player);
}

NOPE_TEST(set_source_after_queue_finished) {
  const std::string path = std::string(NOPE_FIXTURE_DIR) + "/sine_1s.wav";
  NOPE_CHECK(!path.empty());

  nope_music_player* player = nope_music_player_open();
  NOPE_CHECK(player != nullptr);
  NOPE_CHECK_EQ(nope_music_player_set_source(player, path.c_str()),
                NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_play(player), NOPE_MUSIC_OK);

  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (nope_music_player_state(player) != NOPE_MUSIC_PLAYBACK_STOPPED &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  NOPE_CHECK_EQ(nope_music_player_state(player), NOPE_MUSIC_PLAYBACK_STOPPED);

  NOPE_CHECK_EQ(nope_music_player_set_source(player, path.c_str()),
                NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_play(player), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_stop(player), NOPE_MUSIC_OK);
  nope_music_player_close(player);
}

NOPE_TEST(playback_controls_and_null_arguments) {
  NOPE_CHECK_EQ(nope_music_player_seek(nullptr, 0),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_position_ms(nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_duration_ms(nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_set_volume(nullptr, 50),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_volume(nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_set_muted(nullptr, 1),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_muted(nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_set_repeat_mode(nullptr,
                                                  NOPE_MUSIC_REPEAT_ALL),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_repeat_mode(nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_previous(nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nope_music_player_set_event_callback(nullptr, nullptr, nullptr),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);

  nope_music_player* player = nope_music_player_open();
  NOPE_CHECK(player != nullptr);

  int volume = 0;
  NOPE_CHECK_EQ(nope_music_player_volume(player, &volume), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(volume, 100);
  NOPE_CHECK_EQ(nope_music_player_set_volume(player, 50), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_volume(player, &volume), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(volume, 50);
  NOPE_CHECK_EQ(nope_music_player_set_volume(player, 101),
                NOPE_MUSIC_ERROR_INVALID_ARGUMENT);

  int muted = 0;
  NOPE_CHECK_EQ(nope_music_player_set_muted(player, 1), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_muted(player, &muted), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(muted, 1);

  nope_music_repeat_mode mode = NOPE_MUSIC_REPEAT_SEQUENTIAL;
  NOPE_CHECK_EQ(nope_music_player_repeat_mode(player, &mode), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(mode, NOPE_MUSIC_REPEAT_SEQUENTIAL);
  NOPE_CHECK_EQ(nope_music_player_set_repeat_mode(player,
                                                  NOPE_MUSIC_REPEAT_SHUFFLE),
                NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(nope_music_player_repeat_mode(player, &mode), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(mode, NOPE_MUSIC_REPEAT_SHUFFLE);

  NOPE_CHECK_EQ(nope_music_player_seek(player, 1000),
                NOPE_MUSIC_ERROR_INVALID_STATE);
  NOPE_CHECK_EQ(nope_music_player_previous(player),
                NOPE_MUSIC_ERROR_INVALID_STATE);
  NOPE_CHECK_EQ(nope_music_player_set_event_callback(player, nullptr, nullptr),
                NOPE_MUSIC_OK);

  nope_music_player_close(player);
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "abi_test");
}
