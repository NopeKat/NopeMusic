#pragma once

#include <array>
#include <cstddef>
#include <mutex>

namespace nope::music {

// Five-band peaking equalizer running on interleaved float samples. Gains are
// in dB; all-zero gains bypass the filters.
class Equalizer {
 public:
  static constexpr std::size_t kBandCount = 5;
  static constexpr std::size_t kMaxChannels = 8;

  Equalizer();

  void Configure(int sample_rate, int channel_count);
  void Reset();
  void SetGains(const float* gains_db, std::size_t count);
  void Process(float* interleaved, std::size_t frames);

 private:
  struct Biquad {
    float b0 = 1.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;
    float z1 = 0.0f;
    float z2 = 0.0f;

    float Process(float input);
    void Reset();
  };

  struct Band {
    float frequency = 0.0f;
    float gain_db = 0.0f;
    std::array<Biquad, kMaxChannels> filters;
  };

  void ResetLocked();
  void RebuildLocked();

  std::mutex mutex_;
  int sample_rate_ = 0;
  int channel_count_ = 0;
  std::array<Band, kBandCount> bands_;
  std::array<float, kBandCount> gains_{};
  bool active_ = false;
};

}  // namespace nope::music
