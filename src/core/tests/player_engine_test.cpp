#include <chrono>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "audio/audio_decoder.h"
#include "audio/output.h"
#include "playback/player_engine.h"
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

std::string Fixture(const std::string& name) {
  return ToUtf8(fs::path(
                    std::u8string(reinterpret_cast<const char8_t*>(
                        NOPE_FIXTURE_DIR))) /
                name);
}

std::vector<float> DecodeSamples(const std::string& path) {
  nope::music::AudioDecoder decoder;
  nope::music::DecodedAudio audio;
  if (decoder.DecodeFile(path.c_str(), &audio) != NOPE_MUSIC_OK) {
    return {};
  }
  return audio.samples;
}

class FakeOutput final : public nope::music::AudioOutput {
 public:
  FakeOutput(nope::music::OutputFormat format, std::uint64_t lose_after)
      : format_(format), lose_after_(lose_after) {}

  bool Open(const nope::music::OutputFormat& format) override {
    std::lock_guard<std::mutex> lock(mutex_);
    format_ = format;
    return true;
  }

  void Close() override { Stop(); }

  bool Start() override {
    std::lock_guard<std::mutex> lock(mutex_);
    running_ = true;
    return true;
  }

  void Stop() override {
    std::lock_guard<std::mutex> lock(mutex_);
    running_ = false;
  }

  std::size_t Write(const float* frames, std::size_t count) override {
    std::this_thread::sleep_for(std::chrono::microseconds(500));
    std::lock_guard<std::mutex> lock(mutex_);
    if (!running_) {
      return 0;
    }
    if (lose_after_ != 0 && frames_written_ >= lose_after_) {
      device_lost_ = true;
      return 0;
    }
    const std::size_t channels =
        static_cast<std::size_t>(format_.channel_count);
    const std::size_t accepted = count < 1024 ? count : 1024;
    samples_.insert(samples_.end(), frames, frames + accepted * channels);
    frames_written_ += accepted;
    return accepted;
  }

  nope::music::OutputFormat format() const override {
    std::lock_guard<std::mutex> lock(mutex_);
    return format_;
  }

  std::uint64_t frames_played() const override {
    std::lock_guard<std::mutex> lock(mutex_);
    if (format_.channel_count <= 0) {
      return 0;
    }
    return samples_.size() / static_cast<std::size_t>(format_.channel_count);
  }

  std::uint64_t underrun_count() const override { return 0; }

  bool device_lost() const override {
    std::lock_guard<std::mutex> lock(mutex_);
    return device_lost_;
  }

  bool is_device() const override { return true; }

  std::vector<float> samples() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return samples_;
  }

  std::size_t sample_count() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return samples_.size();
  }

 private:
  mutable std::mutex mutex_;
  nope::music::OutputFormat format_;
  std::uint64_t lose_after_;
  bool running_ = false;
  bool device_lost_ = false;
  std::uint64_t frames_written_ = 0;
  std::vector<float> samples_;
};

struct Harness {
  explicit Harness(std::uint64_t lose_after = 0)
      : engine([this, lose_after](const nope::music::OutputFormat& format)
                   -> std::unique_ptr<nope::music::AudioOutput> {
          auto fake = std::make_unique<FakeOutput>(format, lose_after);
          fake->Open(format);
          output = fake.get();
          return fake;
        }) {}

  FakeOutput* output = nullptr;
  nope::music::PlayerEngine engine;
};

bool WaitFinished(nope::music::PlayerEngine& engine, int timeout_ms = 15000) {
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    if (engine.finished()) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return false;
}

}  // namespace

NOPE_TEST(plays_queue_as_one_continuous_stream) {
  const std::string first = Fixture("sine_1s.flac");
  const std::string second = Fixture("sine_1s.wav");
  const char* paths[] = {first.c_str(), second.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 2), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPE_MUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  std::vector<float> expected = DecodeSamples(first);
  const std::vector<float> tail = DecodeSamples(second);
  expected.insert(expected.end(), tail.begin(), tail.end());

  const std::vector<float> actual = harness.output->samples();
  NOPE_CHECK_EQ(actual.size(), expected.size());
  NOPE_CHECK(actual == expected);
}

NOPE_TEST(resamples_mixed_rates_without_stopping) {
  const std::string first = Fixture("sine_1s.flac");
  const std::string second = Fixture("sine_1s_48k.wav");
  const char* paths[] = {first.c_str(), second.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 2), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPE_MUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  const std::size_t frames = harness.output->sample_count() / 2;
  NOPE_CHECK(frames > 80000);
  NOPE_CHECK(frames < 96000);
}

NOPE_TEST(pause_freezes_and_resumes) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPE_MUSIC_OK);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));

  NOPE_CHECK_EQ(harness.engine.Pause(), NOPE_MUSIC_OK);
  const std::size_t frozen = harness.output->sample_count();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  NOPE_CHECK_EQ(harness.output->sample_count(), frozen);

  NOPE_CHECK_EQ(harness.engine.Play(), NOPE_MUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  const std::vector<float> expected = DecodeSamples(track);
  NOPE_CHECK_EQ(harness.output->samples().size(), expected.size());
  NOPE_CHECK(harness.output->samples() == expected);
}

NOPE_TEST(next_skips_to_following_track) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str(), track.c_str(), track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 3), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPE_MUSIC_OK);
  std::this_thread::sleep_for(std::chrono::milliseconds(8));
  NOPE_CHECK_EQ(harness.engine.Next(), NOPE_MUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  const std::size_t frames = harness.output->sample_count() / 2;
  const std::size_t one_track = 44100;
  NOPE_CHECK(frames > 0);
  NOPE_CHECK(frames < 3 * one_track);
}

NOPE_TEST(skips_unreadable_track) {
  const std::string missing = Fixture("no-such-file.flac");
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {missing.c_str(), track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 2), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPE_MUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  NOPE_CHECK(harness.output->samples() == DecodeSamples(track));
}

NOPE_TEST(stops_when_device_is_lost) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness(4096);
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPE_MUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPE_MUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine, 5000));
  NOPE_CHECK(harness.output->device_lost());
  harness.engine.Stop();
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "player_engine_test");
}
