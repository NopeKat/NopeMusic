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
  int sample_rate = 0;
  int bits_per_sample = 0;
  std::string lyrics;
  CoverArt cover;
};

// Technical stream parameters shown in the shell's track properties panel.
// Reading them does not decode audio, so the call stays cheap enough for a
// context menu action.
struct TrackStreamInfo {
  std::string container;
  std::string codec;
  int sample_rate = 0;
  int channel_count = 0;
  int bits_per_sample = 0;
  std::int64_t bit_rate = 0;
  std::int64_t duration_ms = 0;
  std::int64_t file_size = 0;
};

// Reads container/stream metadata without decoding audio, so a full library
// scan stays cheap. Embedded cover art is copied out when present.
bool ReadTrackMetadata(const char* path_utf8, TrackMetadata* out);

// Reads the container name, codec and stream parameters without decoding.
bool ReadTrackStreamInfo(const char* path_utf8, TrackStreamInfo* out);

}  // namespace nope::music
