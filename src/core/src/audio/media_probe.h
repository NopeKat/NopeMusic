#pragma once

#include <cstdint>
#include <string>

namespace nope::music {

struct TrackMetadata {
  std::int64_t duration_ms = 0;
  std::string codec;
  std::string title;
  std::string artist;
  std::string album;
  int track_no = 0;
  int disc_no = 0;
  int year = 0;
};

// Reads container/stream metadata without decoding audio, so a full library
// scan stays cheap. Returns false when the file cannot be opened.
bool ReadTrackMetadata(const char* path_utf8, TrackMetadata* out);

}  // namespace nope::music
