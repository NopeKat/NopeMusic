#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>
#include <vector>

#include "audio/media_probe.h"
#include "library/cover_cache.h"
#include "test_support.h"

namespace fs = std::filesystem;

#ifndef NOPE_FIXTURE_DIR
#define NOPE_FIXTURE_DIR ""
#endif

namespace {

std::string ToUtf8(const fs::path& path) {
  const std::u8string value = path.u8string();
  return std::string(reinterpret_cast<const char*>(value.data()),
                     value.size());
}

fs::path UniqueDirectory() {
  const auto stamp = std::chrono::duration_cast<std::chrono::microseconds>(
                         std::chrono::steady_clock::now().time_since_epoch())
                         .count();
  std::error_code error;
  return fs::temp_directory_path(error) /
         ("nope-cover-" + std::to_string(stamp));
}

std::vector<char> ReadFile(const fs::path& path) {
  std::ifstream stream(path, std::ios::binary);
  return std::vector<char>(std::istreambuf_iterator<char>(stream),
                           std::istreambuf_iterator<char>());
}

}  // namespace

NOPE_TEST(builds_webp_derivatives) {
  const fs::path fixture =
      fs::path(std::u8string(reinterpret_cast<const char8_t*>(
                   NOPE_FIXTURE_DIR))) /
      "sine_cover.flac";
  nope::music::TrackMetadata metadata;
  NOPE_CHECK(nope::music::ReadTrackMetadata(ToUtf8(fixture).c_str(), &metadata));
  NOPE_CHECK(!metadata.cover.data.empty());

  const fs::path directory = UniqueDirectory();
  std::error_code error;
  fs::create_directories(directory, error);

  nope::music::CachedCover cached;
  NOPE_CHECK(nope::music::BuildCoverCache(
      metadata.cover.data, ToUtf8(directory), "cover", &cached));
  NOPE_CHECK_EQ(cached.file_name, std::string("cover-512.webp"));

  for (const std::string name :
       {std::string("cover-512.webp"), std::string("cover-128.webp")}) {
    const fs::path path = directory / name;
    NOPE_CHECK(fs::exists(path));
    const std::vector<char> bytes = ReadFile(path);
    NOPE_CHECK(bytes.size() > 12);
    NOPE_CHECK(std::memcmp(bytes.data(), "RIFF", 4) == 0);
    NOPE_CHECK(std::memcmp(bytes.data() + 8, "WEBP", 4) == 0);
  }

  fs::remove_all(directory, error);
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "cover_cache_test");
}
