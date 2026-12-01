#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace nope::music {

struct CoverArt {
  std::vector<std::uint8_t> data;
  int width = 0;
  int height = 0;
  std::string extension;
};

struct TrackMetadata {
  std::int64_t duration_ms = 0;
  std::string codec;
  std::string title;
  std::string artist;
  std::string album;
  int track_no = 0;
  int disc_no = 0;
  int year = 0;
  std::string lyrics;
  CoverArt cover;
};

// Reads container/stream metadata without decoding audio, so a full library
// scan stays cheap. Embedded cover art is copied out when present.
bool ReadTrackMetadata(const char* path_utf8, TrackMetadata* out);

}  // namespace nope::music
