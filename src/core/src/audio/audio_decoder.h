#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "status.h"

namespace nope::music {

struct DecodedAudio {
  std::vector<float> samples;
  int sample_rate = 0;
  int channel_count = 0;
  std::int64_t duration_ms = 0;
  std::string codec_name;
};

class AudioDecoder {
 public:
  AudioDecoder();
  ~AudioDecoder();

  AudioDecoder(const AudioDecoder&) = delete;
  AudioDecoder& operator=(const AudioDecoder&) = delete;

  nope_music_status DecodeFile(const char* path, DecodedAudio* output);
  const std::string& LastError() const;

 private:
  struct Impl;
  Impl* impl_;
};

}  // namespace nope::music
