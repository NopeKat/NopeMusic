#include <string>

#include "library/path_key.h"
#include "test_support.h"

NOPE_TEST(relative_paths_become_absolute) {
  const std::string key = nope::music::NormalizePathKey("music/sample.mp3");
  NOPE_CHECK(!key.empty());
  NOPE_CHECK(key != "music/sample.mp3");
  NOPE_CHECK(key.size() > std::string("music/sample.mp3").size());
  NOPE_CHECK(key.find("music/sample.mp3") != std::string::npos);
}

NOPE_TEST(backslashes_become_slashes) {
  const std::string key =
      nope::music::NormalizePathKey("music\\collection\\sample.flac");
  NOPE_CHECK(key.find('\\') == std::string::npos);
  NOPE_CHECK(key.find("music/collection/sample.flac") != std::string::npos);
}

#ifdef _WIN32
NOPE_TEST(windows_lowercases_the_key) {
  const std::string key = nope::music::NormalizePathKey("Music\\Album\\Track.MP3");
  NOPE_CHECK(key.find("music/album/track.mp3") != std::string::npos);
  NOPE_CHECK(key.find('M') == std::string::npos);
}

NOPE_TEST(unc_paths_keep_the_server_prefix) {
  const std::string key =
      nope::music::NormalizePathKey("\\\\server\\share\\Music\\Track.MP3");
  NOPE_CHECK(key.rfind("//server/share/music/track.mp3", 0) == 0);
}
#endif

NOPE_TEST(empty_input_returns_empty_key) {
  NOPE_CHECK_EQ(nope::music::NormalizePathKey(""), std::string());
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "path_key_test");
}
