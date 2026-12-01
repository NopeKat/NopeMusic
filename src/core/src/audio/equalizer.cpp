#include "audio/equalizer.h"

#include <algorithm>
#include <cmath>

namespace nope::music {
namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kQ = 1.0f;
constexpr float kMinFrequency = 30.0f;
constexpr std::array<float, Equalizer::kBandCount> kFrequencies = {
    60.0f, 250.0f, 1000.0f, 4000.0f, 12000.0f};

bool NearlyZero(float value) { return std::fabs(value) < 0.01f; }

}  // namespace

float Equalizer::Biquad::Process(float input) {
  const float output = b0 * input + z1;
  z1 = b1 * input - a1 * output + z2;
  z2 = b2 * input - a2 * output;
  return output;
}

void Equalizer::Biquad::Reset() {
  z1 = 0.0f;
  z2 = 0.0f;
}

Equalizer::Equalizer() {
  for (std::size_t i = 0; i < bands_.size(); ++i) {
    bands_[i].frequency = kFrequencies[i];
  }
}

void Equalizer::Configure(int sample_rate, int channel_count) {
  std::lock_guard<std::mutex> lock(mutex_);
  sample_rate_ = sample_rate;
  channel_count_ = std::clamp(channel_count, 0,
                              static_cast<int>(kMaxChannels));
  ResetLocked();
  RebuildLocked();
}

void Equalizer::Reset() {
  std::lock_guard<std::mutex> lock(mutex_);
  ResetLocked();
}

void Equalizer::ResetLocked() {
  for (Band& band : bands_) {
    for (Biquad& filter : band.filters) {
      filter.Reset();
    }
  }
}

void Equalizer::SetGains(const float* gains_db, std::size_t count) {
  std::lock_guard<std::mutex> lock(mutex_);
  for (std::size_t i = 0; i < gains_.size(); ++i) {
    gains_[i] = gains_db != nullptr && i < count
                    ? std::clamp(gains_db[i], -12.0f, 12.0f)
                    : 0.0f;
  }
  RebuildLocked();
}

void Equalizer::RebuildLocked() {
  active_ = false;
  if (sample_rate_ <= 0 || channel_count_ <= 0) {
    return;
  }
  const float nyquist = static_cast<float>(sample_rate_) * 0.5f;
  for (std::size_t i = 0; i < bands_.size(); ++i) {
    Band& band = bands_[i];
    band.gain_db = gains_[i];
    if (NearlyZero(band.gain_db) || band.frequency >= nyquist * 0.9f) {
      for (Biquad& filter : band.filters) {
        filter = Biquad{};
      }
      continue;
    }
    active_ = true;

    const float amplitude = std::pow(10.0f, band.gain_db / 40.0f);
    const float omega = 2.0f * kPi * band.frequency /
                        static_cast<float>(sample_rate_);
    const float alpha = std::sin(omega) / (2.0f * kQ);
    const float cos_omega = std::cos(omega);
    const float a0 = 1.0f + alpha / amplitude;
    const float b0 = (1.0f + alpha * amplitude) / a0;
    const float b1 = (-2.0f * cos_omega) / a0;
    const float b2 = (1.0f - alpha * amplitude) / a0;
    const float a1 = (-2.0f * cos_omega) / a0;
    const float a2 = (1.0f - alpha / amplitude) / a0;

    for (Biquad& filter : band.filters) {
      filter.b0 = b0;
      filter.b1 = b1;
      filter.b2 = b2;
      filter.a1 = a1;
      filter.a2 = a2;
    }
  }
}

void Equalizer::Process(float* interleaved, std::size_t frames) {
  if (interleaved == nullptr || frames == 0) {
    return;
  }
  std::lock_guard<std::mutex> lock(mutex_);
  if (!active_ || channel_count_ <= 0) {
    return;
  }

  for (std::size_t frame = 0; frame < frames; ++frame) {
    const std::size_t base = frame * static_cast<std::size_t>(channel_count_);
    for (int channel = 0; channel < channel_count_; ++channel) {
      float sample = interleaved[base + static_cast<std::size_t>(channel)];
      for (Band& band : bands_) {
        sample = band.filters[static_cast<std::size_t>(channel)].Process(sample);
      }
      interleaved[base + static_cast<std::size_t>(channel)] = sample;
    }
  }
}

}  // namespace nope::music
