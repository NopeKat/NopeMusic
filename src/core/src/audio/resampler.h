#pragma once

#include <cstddef>
#include <vector>

namespace nope::music {

// Converts decoded interleaved float32 PCM into the device format. The
// conversion runs on the feeding thread, never on the audio callback thread.
class AudioResampler {
 public:
  AudioResampler();
  ~AudioResampler();

  AudioResampler(const AudioResampler&) = delete;
  AudioResampler& operator=(const AudioResampler&) = delete;

  bool Configure(int input_rate, int input_channels, int output_rate,
                 int output_channels);
  bool is_configured() const;

  // Appends converted interleaved samples to output.
  void Process(const float* input, std::size_t input_frames,
               std::vector<float>* output);
  void Flush(std::vector<float>* output);

 private:
  struct Impl;
  Impl* impl_;
};

}  // namespace nope::music
