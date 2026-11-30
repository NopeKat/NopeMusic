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
  NOPE_CHECK_EQ(nopemusic_abi_version(), 0);
  NOPE_CHECK(std::strcmp(nopemusic_status_message(
                             NOPEMUSIC_ERROR_CANCELLED),
                         "cancelled") == 0);
  NOPE_CHECK_EQ(nopemusic_abi_version(), NOPEMUSIC_ABI_VERSION_ITERATION);
  NOPE_CHECK(std::strcmp(nopemusic_abi_version_string(),
                         NOPEMUSIC_ABI_VERSION_STRING) == 0);
  NOPE_CHECK(std::strcmp(nopemusic_version_string(),
                         NOPEMUSIC_VERSION_STRING) == 0);
  NOPE_CHECK_EQ(NOPEMUSIC_PLUGIN_VERSION_MAJOR, 0);
  NOPE_CHECK_EQ(NOPEMUSIC_PLUGIN_VERSION_MINOR, 0);
  NOPE_CHECK_EQ(NOPEMUSIC_PLUGIN_VERSION_PATCH, 0);
  NOPE_CHECK_EQ(NOPEMUSIC_PLUGIN_VERSION_ITERATION, 0);
  NOPE_CHECK(std::strcmp(NOPEMUSIC_PLUGIN_VERSION_STRING, "0.0.0.0") == 0);
  NOPE_CHECK(std::strcmp(nopemusic_status_message(NOPEMUSIC_OK), "ok") == 0);
  NOPE_CHECK(std::strcmp(nopemusic_status_message(
                             NOPEMUSIC_ERROR_INVALID_STATE),
                         "invalid state") == 0);
}

NOPE_TEST(player_lifecycle) {
  nopemusic_player* player = nopemusic_player_open();
  NOPE_CHECK(player != nullptr);
  NOPE_CHECK_EQ(nopemusic_player_state(player), NOPEMUSIC_PLAYBACK_STOPPED);

  NOPE_CHECK_EQ(nopemusic_player_play(player), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_state(player), NOPEMUSIC_PLAYBACK_PLAYING);
  NOPE_CHECK_EQ(nopemusic_player_play(player),
                NOPEMUSIC_ERROR_INVALID_STATE);

  NOPE_CHECK_EQ(nopemusic_player_pause(player), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_state(player), NOPEMUSIC_PLAYBACK_PAUSED);

  NOPE_CHECK_EQ(nopemusic_player_stop(player), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_state(player), NOPEMUSIC_PLAYBACK_STOPPED);

  nopemusic_player_close(player);
}

NOPE_TEST(null_argument_handling) {
  NOPE_CHECK_EQ(nopemusic_player_play(nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_pause(nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_stop(nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_state(nullptr), NOPEMUSIC_PLAYBACK_STOPPED);
}

NOPE_TEST(set_source_rejects_null_argument) {
  nopemusic_player* player = nopemusic_player_open();
  NOPE_CHECK(player != nullptr);
  NOPE_CHECK_EQ(nopemusic_player_set_source(nullptr, "track.wav"),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_set_source(player, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_set_queue(nullptr, nullptr, 0),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_set_queue(player, nullptr, 1),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_clear_queue(nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_next(player), NOPEMUSIC_ERROR_INVALID_STATE);
  NOPE_CHECK_EQ(nopemusic_player_underrun_count(nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_has_device(nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  nopemusic_player_close(player);
}

NOPE_TEST(rapid_play_pause_stop_cycles) {
  const std::string path = std::string(NOPE_FIXTURE_DIR) + "/sine_1s.wav";
  NOPE_CHECK(!path.empty());
  nopemusic_player* player = nopemusic_player_open();
  NOPE_CHECK(player != nullptr);

  for (int i = 0; i < 20; ++i) {
    NOPE_CHECK_EQ(nopemusic_player_set_source(player, path.c_str()),
                  NOPEMUSIC_OK);
    NOPE_CHECK_EQ(nopemusic_player_play(player), NOPEMUSIC_OK);
    NOPE_CHECK_EQ(nopemusic_player_pause(player), NOPEMUSIC_OK);
    NOPE_CHECK_EQ(nopemusic_player_play(player), NOPEMUSIC_OK);
    NOPE_CHECK_EQ(nopemusic_player_stop(player), NOPEMUSIC_OK);
  }

  NOPE_CHECK_EQ(nopemusic_player_state(player), NOPEMUSIC_PLAYBACK_STOPPED);
  nopemusic_player_close(player);
}

NOPE_TEST(library_lifecycle_and_null_arguments) {
  const std::filesystem::path database = "abi-library-test.db";
  std::error_code error;
  std::filesystem::remove(database, error);

  nopemusic_library* library = nullptr;
  NOPE_CHECK_EQ(nopemusic_library_open(nullptr, &library),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_library_open("abi-library-test.db", nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_library_scan(nullptr, "root", nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_library_track_count(nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);

  NOPE_CHECK_EQ(nopemusic_library_open("abi-library-test.db", &library),
                NOPEMUSIC_OK);
  NOPE_CHECK(library != nullptr);

  uint64_t count = 1;
  NOPE_CHECK_EQ(nopemusic_library_track_count(library, &count), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(count, 0u);

  nopemusic_scan_result result{};
  NOPE_CHECK_EQ(nopemusic_library_scan(library, "no-such-directory", &result),
                NOPEMUSIC_ERROR_IO);
  NOPE_CHECK_EQ(nopemusic_library_set_cache_dir(nullptr, "cache"),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_library_cancel_scan(nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_library_remove_track(nullptr, 1),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_library_set_scan_progress_callback(
                    nullptr, nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_library_query_tracks(nullptr, 0, 1, nullptr, 0,
                                                nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);

  nopemusic_library_close(library);
  nopemusic_library_close(nullptr);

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

  nopemusic_library* library = nullptr;
  NOPE_CHECK_EQ(nopemusic_library_open("abi-query-test.db", &library),
                NOPEMUSIC_OK);
  NOPE_CHECK(library != nullptr);

  nopemusic_scan_result scan{};
  NOPE_CHECK_EQ(nopemusic_library_scan(library, fixtures.c_str(), &scan),
                NOPEMUSIC_OK);
  NOPE_CHECK(scan.added >= 5);

  uint64_t total = 0;
  NOPE_CHECK_EQ(nopemusic_library_track_count(library, &total), NOPEMUSIC_OK);
  NOPE_CHECK(total >= 5);

  nopemusic_track_info tracks[2]{};
  tracks[0].struct_size = sizeof(tracks[0]);
  tracks[1].struct_size = sizeof(tracks[1]);
  uint32_t written = 0;
  NOPE_CHECK_EQ(nopemusic_library_query_tracks(library, 0, 2, tracks, 2,
                                                &written),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(written, 2u);
  NOPE_CHECK(std::strlen(tracks[0].path) > 0);
  NOPE_CHECK(std::strlen(tracks[0].title) < NOPEMUSIC_TEXT_SHORT);

  NOPE_CHECK_EQ(nopemusic_library_query_tracks(library, 0, 2, tracks, 1,
                                                &written),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(written, 1u);

  NOPE_CHECK_EQ(nopemusic_library_query_tracks(library, 500, 2, tracks, 2,
                                                &written),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(written, 0u);

  NOPE_CHECK_EQ(nopemusic_library_query_tracks(library, 0, 2, nullptr, 0,
                                                &written),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(written, 0u);

  uint64_t albums = 1;
  uint64_t artists = 1;
  NOPE_CHECK_EQ(nopemusic_library_album_count(library, &albums), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_library_artist_count(library, &artists),
                NOPEMUSIC_OK);

  nopemusic_library_close(library);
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

  nopemusic_player* player = nopemusic_player_open();
  NOPE_CHECK(player != nullptr);
  g_event_count.store(0);
  NOPE_CHECK_EQ(nopemusic_player_set_event_callback(
                    player, &CountEvent, nullptr),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_set_source(player, path.c_str()),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_play(player), NOPEMUSIC_OK);

  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (nopemusic_player_state(player) != NOPEMUSIC_PLAYBACK_STOPPED &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }

  NOPE_CHECK(g_event_count.load() > 0);
  NOPE_CHECK_EQ(nopemusic_player_set_event_callback(player, nullptr, nullptr),
                NOPEMUSIC_OK);
  nopemusic_player_close(player);
}

NOPE_TEST(set_queue_starts_playback) {
  const std::string first = std::string(NOPE_FIXTURE_DIR) + "/sine_1s.wav";
  const std::string second = std::string(NOPE_FIXTURE_DIR) + "/sine_1s.flac";
  NOPE_CHECK(!first.empty() && !second.empty());
  const char* paths[] = {first.c_str(), second.c_str()};

  nopemusic_player* player = nopemusic_player_open();
  NOPE_CHECK(player != nullptr);
  NOPE_CHECK_EQ(nopemusic_player_set_queue(player, paths, 2), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_play(player), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_stop(player), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_state(player), NOPEMUSIC_PLAYBACK_STOPPED);
  nopemusic_player_close(player);
}

NOPE_TEST(set_source_after_queue_finished) {
  const std::string path = std::string(NOPE_FIXTURE_DIR) + "/sine_1s.wav";
  NOPE_CHECK(!path.empty());

  nopemusic_player* player = nopemusic_player_open();
  NOPE_CHECK(player != nullptr);
  NOPE_CHECK_EQ(nopemusic_player_set_source(player, path.c_str()),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_play(player), NOPEMUSIC_OK);

  const auto deadline =
      std::chrono::steady_clock::now() + std::chrono::seconds(10);
  while (nopemusic_player_state(player) != NOPEMUSIC_PLAYBACK_STOPPED &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
  NOPE_CHECK_EQ(nopemusic_player_state(player), NOPEMUSIC_PLAYBACK_STOPPED);

  NOPE_CHECK_EQ(nopemusic_player_set_source(player, path.c_str()),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_play(player), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_stop(player), NOPEMUSIC_OK);
  nopemusic_player_close(player);
}

NOPE_TEST(playback_controls_and_null_arguments) {
  NOPE_CHECK_EQ(nopemusic_player_seek(nullptr, 0),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_position_ms(nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_duration_ms(nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_set_volume(nullptr, 50),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_volume(nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_set_muted(nullptr, 1),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_muted(nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_set_repeat_mode(nullptr,
                                                  NOPEMUSIC_REPEAT_ALL),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_repeat_mode(nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_previous(nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);
  NOPE_CHECK_EQ(nopemusic_player_set_event_callback(nullptr, nullptr, nullptr),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);

  nopemusic_player* player = nopemusic_player_open();
  NOPE_CHECK(player != nullptr);

  int volume = 0;
  NOPE_CHECK_EQ(nopemusic_player_volume(player, &volume), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(volume, 100);
  NOPE_CHECK_EQ(nopemusic_player_set_volume(player, 50), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_volume(player, &volume), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(volume, 50);
  NOPE_CHECK_EQ(nopemusic_player_set_volume(player, 101),
                NOPEMUSIC_ERROR_INVALID_ARGUMENT);

  int muted = 0;
  NOPE_CHECK_EQ(nopemusic_player_set_muted(player, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_muted(player, &muted), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(muted, 1);

  nopemusic_repeat_mode mode = NOPEMUSIC_REPEAT_SEQUENTIAL;
  NOPE_CHECK_EQ(nopemusic_player_repeat_mode(player, &mode), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(mode, NOPEMUSIC_REPEAT_SEQUENTIAL);
  NOPE_CHECK_EQ(nopemusic_player_set_repeat_mode(player,
                                                  NOPEMUSIC_REPEAT_SHUFFLE),
                NOPEMUSIC_OK);
  NOPE_CHECK_EQ(nopemusic_player_repeat_mode(player, &mode), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(mode, NOPEMUSIC_REPEAT_SHUFFLE);

  NOPE_CHECK_EQ(nopemusic_player_seek(player, 1000),
                NOPEMUSIC_ERROR_INVALID_STATE);
  NOPE_CHECK_EQ(nopemusic_player_previous(player),
                NOPEMUSIC_ERROR_INVALID_STATE);
  NOPE_CHECK_EQ(nopemusic_player_set_event_callback(player, nullptr, nullptr),
                NOPEMUSIC_OK);

  nopemusic_player_close(player);
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "abi_test");
}
