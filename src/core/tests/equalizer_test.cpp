#include <cmath>
#include <vector>

#include "audio/equalizer.h"
#include "test_support.h"

namespace {

std::vector<float> Sine(float frequency, int sample_rate, std::size_t frames) {
  std::vector<float> samples(frames * 2);
  for (std::size_t i = 0; i < frames; ++i) {
    const float value = std::sin(
        2.0f * 3.14159265358979323846f * frequency *
        static_cast<float>(i) / static_cast<float>(sample_rate));
    samples[i * 2] = value;
    samples[i * 2 + 1] = value;
  }
  return samples;
}

double Rms(const std::vector<float>& samples) {
  double sum = 0.0;
  for (float sample : samples) {
    sum += static_cast<double>(sample) * sample;
  }
  return std::sqrt(sum / static_cast<double>(samples.size()));
}

}  // namespace

NOPE_TEST(zero_gains_bypass) {
  nope::music::Equalizer equalizer;
  equalizer.Configure(48000, 2);
  const float gains[] = {0, 0, 0, 0, 0};
  equalizer.SetGains(gains, 5);

  auto samples = Sine(1000.0f, 48000, 512);
  const auto original = samples;
  equalizer.Process(samples.data(), 512);
  for (std::size_t i = 0; i < samples.size(); ++i) {
    NOPE_CHECK_EQ(samples[i], original[i]);
  }
}

NOPE_TEST(peaking_band_boosts_its_frequency) {
  nope::music::Equalizer equalizer;
  equalizer.Configure(48000, 2);
  const float gains[] = {0, 0, 6, 0, 0};
  equalizer.SetGains(gains, 5);

  auto samples = Sine(1000.0f, 48000, 4096);
  const double before = Rms(samples);
  equalizer.Process(samples.data(), 4096);
  const double after = Rms(samples);
  NOPE_CHECK(after > before * 1.2);
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "equalizer_test");
}
