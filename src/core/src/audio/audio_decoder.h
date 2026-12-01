#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "status.h"

namespace nope::music {

struct AudioInfo {
  int sample_rate = 0;
  int channel_count = 0;
  std::int64_t duration_ms = 0;
  float replaygain_db = 0.0f;
  std::string codec_name;
};

struct DecodedAudio {
  std::vector<float> samples;
  int sample_rate = 0;
  int channel_count = 0;
  std::int64_t duration_ms = 0;
  std::string codec_name;
};

// Streaming decoder. Open() reads container and codec parameters only; Read()
// returns interleaved float32 frames as they are decoded, so playback no longer
// needs the whole file in memory. The stream is drained (decoder flush plus
// resampler tail) before Read reports end of stream.
class AudioDecoder {
 public:
  struct Impl;

  AudioDecoder();
  ~AudioDecoder();

  AudioDecoder(const AudioDecoder&) = delete;
  AudioDecoder& operator=(const AudioDecoder&) = delete;

  nopemusic_status Open(const char* path_utf8, AudioInfo* info);
  // Returns NOPEMUSIC_OK and sets frames_out to zero at end of stream.
  // destination must hold max_frames * channel_count floats.
  nopemusic_status Read(float* destination, std::size_t max_frames,
                         std::size_t* frames_out);
  nopemusic_status Finalize();
  void Close();
  bool is_open() const;

  // Repositions the stream. Samples decoded before the target are dropped, so
  // the next Read starts within one frame of position_ms.
  nopemusic_status Seek(std::int64_t position_ms);

  // Convenience wrapper used by tools and tests: opens, drains and closes.
  nopemusic_status DecodeFile(const char* path_utf8, DecodedAudio* output);

  const std::string& LastError() const;

 private:
  Impl* impl_;
};

}  // namespace nope::music
