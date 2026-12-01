#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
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
  if (decoder.DecodeFile(path.c_str(), &audio) != NOPEMUSIC_OK) {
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

  void Flush() override {}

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

class Harness {
 public:
  explicit Harness(std::uint64_t lose_after_first = 0,
                   bool fail_reopen = false)
      : engine([this, lose_after_first, fail_reopen](
                   const nope::music::OutputFormat& format)
                   -> std::unique_ptr<nope::music::AudioOutput> {
          const bool first = !created_.exchange(true);
          if (!first && fail_reopen) {
            return nullptr;
          }
          auto fake = std::make_unique<FakeOutput>(
              format, first ? lose_after_first : 0);
          fake->Open(format);
          std::lock_guard<std::mutex> lock(mutex_);
          outputs_.push_back(fake.get());
          return fake;
        }) {
    engine.SetEventSink([this](int type, const std::string&) {
      std::lock_guard<std::mutex> lock(mutex_);
      events_.push_back(type);
      last_event_thread_ = std::this_thread::get_id();
    });
  }

  FakeOutput* first() {
    std::lock_guard<std::mutex> lock(mutex_);
    return outputs_.empty() ? nullptr : outputs_.front();
  }

  FakeOutput* last() {
    std::lock_guard<std::mutex> lock(mutex_);
    return outputs_.empty() ? nullptr : outputs_.back();
  }

  std::size_t device_count() {
    std::lock_guard<std::mutex> lock(mutex_);
    return outputs_.size();
  }

  std::vector<int> events() {
    std::lock_guard<std::mutex> lock(mutex_);
    return events_;
  }

  std::thread::id event_thread() {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_event_thread_;
  }

  nope::music::PlayerEngine engine;

 private:
  std::mutex mutex_;
  std::vector<FakeOutput*> outputs_;
  std::vector<int> events_;
  std::thread::id last_event_thread_;
  std::atomic<bool> created_{false};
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

bool WaitForPosition(nope::music::PlayerEngine& engine,
                     std::int64_t minimum, int timeout_ms = 3000) {
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    if (engine.PositionMs() >= minimum) {
      return true;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  return false;
}

bool WaitForSamples(FakeOutput* output, std::size_t minimum,
                    int timeout_ms = 5000) {
  const auto deadline = std::chrono::steady_clock::now() +
                        std::chrono::milliseconds(timeout_ms);
  while (std::chrono::steady_clock::now() < deadline) {
    if (output->sample_count() >= minimum) {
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
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 2), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  std::vector<float> expected = DecodeSamples(first);
  const std::vector<float> tail = DecodeSamples(second);
  expected.insert(expected.end(), tail.begin(), tail.end());

  const std::vector<float> actual = harness.first()->samples();
  NOPE_CHECK_EQ(actual.size(), expected.size());
  NOPE_CHECK(actual == expected);
}

NOPE_TEST(append_and_insert_extend_queue_while_playing) {
  const std::string first = Fixture("sine_1s.flac");
  const std::string second = Fixture("sine_1s.wav");
  const std::string third = Fixture("sine_1s.mp3");
  const char* initial[] = {first.c_str()};
  const char* appended[] = {second.c_str()};
  const char* inserted[] = {third.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(initial, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.AppendToQueue(appended, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.InsertNext(inserted, 1), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  // Event dispatch runs on its own thread and can lag the finished flag.
  std::vector<int> events;
  for (int i = 0; i < 200; ++i) {
    events = harness.events();
    if (std::count(events.begin(), events.end(), 0) >= 3) {
      break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }
  const auto tracks = std::count(events.begin(), events.end(), 0);
  NOPE_CHECK_EQ(tracks, 3);
}

NOPE_TEST(resamples_mixed_rates_without_stopping) {
  const std::string first = Fixture("sine_1s.flac");
  const std::string second = Fixture("sine_1s_48k.wav");
  const char* paths[] = {first.c_str(), second.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 2), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  const std::size_t frames = harness.first()->sample_count() / 2;
  NOPE_CHECK(frames > 80000);
  NOPE_CHECK(frames < 96000);
}

NOPE_TEST(pause_freezes_and_resumes) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  std::this_thread::sleep_for(std::chrono::milliseconds(20));

  NOPE_CHECK_EQ(harness.engine.Pause(), NOPEMUSIC_OK);
  const std::size_t frozen = harness.first()->sample_count();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));
  NOPE_CHECK_EQ(harness.first()->sample_count(), frozen);

  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  const std::vector<float> expected = DecodeSamples(track);
  NOPE_CHECK_EQ(harness.first()->samples().size(), expected.size());
  NOPE_CHECK(harness.first()->samples() == expected);
}

NOPE_TEST(next_skips_to_following_track) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str(), track.c_str(), track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 3), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  std::this_thread::sleep_for(std::chrono::milliseconds(8));
  NOPE_CHECK_EQ(harness.engine.Next(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  const std::size_t frames = harness.first()->sample_count() / 2;
  NOPE_CHECK(frames > 0);
  NOPE_CHECK(frames < 3 * 44100);
}

NOPE_TEST(previous_restarts_without_history) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str(), track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 2), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  std::this_thread::sleep_for(std::chrono::milliseconds(10));
  NOPE_CHECK_EQ(harness.engine.Previous(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();
  NOPE_CHECK(harness.first()->sample_count() > 0);
}

NOPE_TEST(skips_unreadable_track) {
  const std::string missing = Fixture("no-such-file.flac");
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {missing.c_str(), track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 2), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  NOPE_CHECK(harness.first()->samples() == DecodeSamples(track));
}

NOPE_TEST(reopens_device_after_loss) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness(4096);
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine, 10000));
  harness.engine.Stop();

  NOPE_CHECK(harness.device_count() >= 2);
  const std::vector<int> events = harness.events();
  NOPE_CHECK(std::find(events.begin(), events.end(), 2) != events.end());
  NOPE_CHECK(std::find(events.begin(), events.end(), 3) != events.end());
}

NOPE_TEST(reports_position_and_duration) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  std::this_thread::sleep_for(std::chrono::milliseconds(60));

  NOPE_CHECK(harness.engine.DurationMs() >= 900);
  const std::int64_t position = harness.engine.PositionMs();
  NOPE_CHECK(position > 0);
  NOPE_CHECK(position <= harness.engine.DurationMs());

  NOPE_CHECK_EQ(harness.engine.Seek(500), NOPEMUSIC_OK);
  NOPE_CHECK(WaitForPosition(harness.engine, 480));

  harness.engine.Stop();
}

NOPE_TEST(seeks_while_paused) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  // Wait for the decoder to open: pausing before the first read leaves a seek
  // request pending behind the paused wait.
  NOPE_CHECK(WaitForPosition(harness.engine, 20));
  NOPE_CHECK_EQ(harness.engine.Pause(), NOPEMUSIC_OK);

  NOPE_CHECK_EQ(harness.engine.Seek(500), NOPEMUSIC_OK);
  NOPE_CHECK(WaitForPosition(harness.engine, 480));

  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();
}

NOPE_TEST(applies_volume_to_output) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.SetVolume(50), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  const std::vector<float> expected = DecodeSamples(track);
  const std::vector<float> actual = harness.first()->samples();
  NOPE_CHECK_EQ(actual.size(), expected.size());
  bool matched = actual.size() == expected.size();
  for (std::size_t i = 0; matched && i < actual.size(); ++i) {
    matched = std::fabs(actual[i] - expected[i] * 0.5f) < 1e-5f;
  }
  NOPE_CHECK(matched);
}

NOPE_TEST(repeats_one_track_until_stopped) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.SetRepeatMode(1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);

  const std::size_t one = DecodeSamples(track).size();
  NOPE_CHECK(WaitForSamples(harness.first(), one * 3 / 2, 5000));
  NOPE_CHECK(!harness.engine.finished());
  harness.engine.Stop();
}

NOPE_TEST(repeats_all_tracks_until_stopped) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str(), track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 2), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.SetRepeatMode(2), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);

  const std::size_t one = DecodeSamples(track).size();
  NOPE_CHECK(WaitForSamples(harness.first(), one * 5 / 2, 5000));
  NOPE_CHECK(!harness.engine.finished());
  harness.engine.Stop();
}

NOPE_TEST(shuffle_plays_every_track_once) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str(), track.c_str(), track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 3), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.SetRepeatMode(3), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  NOPE_CHECK_EQ(harness.first()->sample_count(),
                DecodeSamples(track).size() * 3);
}

NOPE_TEST(mute_silences_output) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.SetMuted(true), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  const std::vector<float> actual = harness.first()->samples();
  NOPE_CHECK_EQ(actual.size(), DecodeSamples(track).size());
  bool silent = true;
  for (std::size_t i = 0; silent && i < actual.size(); ++i) {
    silent = std::fabs(actual[i]) < 1e-9f;
  }
  NOPE_CHECK(silent);
}

NOPE_TEST(seek_clamps_to_duration) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitForPosition(harness.engine, 1));

  NOPE_CHECK_EQ(harness.engine.Seek(999999), NOPEMUSIC_OK);
  NOPE_CHECK(WaitForPosition(harness.engine,
                             harness.engine.DurationMs()));
  NOPE_CHECK(harness.engine.PositionMs() <= harness.engine.DurationMs());
  harness.engine.Stop();
}

NOPE_TEST(device_reopen_failure_reports_error) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness(4096, true);
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine, 5000));
  harness.engine.Stop();

  const std::vector<int> events = harness.events();
  NOPE_CHECK(std::find(events.begin(), events.end(), 2) != events.end());
  NOPE_CHECK(std::find(events.begin(), events.end(), 4) != events.end());
}

NOPE_TEST(error_event_on_unreadable_track) {
  const std::string missing = Fixture("no-such-file.flac");
  const char* paths[] = {missing.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine, 5000));
  harness.engine.Stop();

  const std::vector<int> events = harness.events();
  NOPE_CHECK(std::find(events.begin(), events.end(), 4) != events.end());
}

NOPE_TEST(dispatches_events_off_the_caller_thread) {
  const std::string track = Fixture("sine_1s.flac");
  const char* paths[] = {track.c_str()};

  Harness harness;
  NOPE_CHECK_EQ(harness.engine.SetQueue(paths, 1), NOPEMUSIC_OK);
  NOPE_CHECK_EQ(harness.engine.Play(), NOPEMUSIC_OK);
  NOPE_CHECK(WaitFinished(harness.engine));
  harness.engine.Stop();

  const std::vector<int> events = harness.events();
  NOPE_CHECK(std::find(events.begin(), events.end(), 0) != events.end());
  NOPE_CHECK(std::find(events.begin(), events.end(), 1) != events.end());
  NOPE_CHECK(harness.event_thread() != std::this_thread::get_id());
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "player_engine_test");
}
