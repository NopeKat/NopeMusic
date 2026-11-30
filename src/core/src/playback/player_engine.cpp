#include "playback/player_engine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "audio/null_output.h"
#ifdef _WIN32
#include "audio/wasapi_output.h"
#endif

#ifdef NOPE_MUSIC_WITH_FFMPEG
#include "audio/audio_decoder.h"
#include "audio/resampler.h"
#endif

namespace nope::music {

namespace {

constexpr std::size_t kDecodeChunkFrames = 8192;

std::unique_ptr<AudioOutput> CreateDefaultOutput(const OutputFormat& hint) {
#ifdef _WIN32
  {
    auto wasapi = std::make_unique<WasapiOutput>();
    if (wasapi->Open(hint)) {
      return wasapi;
    }
  }
#endif
  auto fallback = std::make_unique<NullOutput>();
  if (fallback->Open(hint)) {
    return fallback;
  }
  return nullptr;
}

}  // namespace

struct PlayerEngine::Impl {
  std::mutex mutex;
  std::vector<std::string> queue;
  OutputFactory factory;

  std::unique_ptr<AudioOutput> output;
  bool output_ready = false;

  std::thread producer;
  std::atomic<bool> producer_running{false};
  std::atomic<bool> paused{false};
  std::atomic<bool> stopping{false};
  std::atomic<bool> finished{false};
  std::atomic<bool> using_device{false};
  std::atomic<int> current_index{0};
  std::atomic<int> skip_target{-1};

  std::mutex wait_mutex;
  std::condition_variable wait_cv;

  void Notify() { wait_cv.notify_all(); }

  bool WaitIfPaused() {
    if (!paused.load()) {
      return !stopping.load();
    }
    std::unique_lock<std::mutex> lock(wait_mutex);
    wait_cv.wait(lock, [this] {
      return !paused.load() || stopping.load();
    });
    return !stopping.load();
  }

  bool CreateOutput() {
    output.reset();
    output_ready = false;
    using_device.store(false);
    if (queue.empty()) {
      return false;
    }

    OutputFormat hint{44100, 2};
#ifdef NOPE_MUSIC_WITH_FFMPEG
    for (const std::string& path : queue) {
      AudioDecoder decoder;
      AudioInfo info;
      if (decoder.Open(path.c_str(), &info) == NOPE_MUSIC_OK) {
        hint = OutputFormat{info.sample_rate, info.channel_count};
        break;
      }
    }
#endif

    output = factory ? factory(hint) : CreateDefaultOutput(hint);
    if (!output) {
      return false;
    }
    using_device.store(output->is_device());
    output_ready = true;
    return true;
  }

  bool WriteAll(const std::vector<float>& samples) {
    if (samples.empty() || !output) {
      return true;
    }
    const int channels = output->format().channel_count;
    if (channels <= 0) {
      return false;
    }
    const std::size_t channel_count = static_cast<std::size_t>(channels);
    const std::size_t total = samples.size() / channel_count;
    std::size_t offset = 0;

    while (offset < total) {
      if (!WaitIfPaused()) {
        return false;
      }
      if (output->device_lost()) {
        return false;
      }
      const std::size_t written =
          output->Write(samples.data() + offset * channel_count, total - offset);
      if (written == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        continue;
      }
      offset += written;
    }
    return true;
  }

#ifdef NOPE_MUSIC_WITH_FFMPEG
  void ProducerLoop(int start_index) {
    const OutputFormat device = output->format();
    AudioDecoder decoder;
    AudioResampler resampler;
    std::vector<float> source_chunk;
    std::vector<float> converted;

    int index = start_index;
    while (!stopping.load()) {
      if (!WaitIfPaused()) {
        break;
      }

      const int target = skip_target.load();
      if (target >= 0) {
        if (target > index) {
          decoder.Close();
          index = target;
          current_index.store(index);
          continue;
        }
        skip_target.store(-1);
      }

      if (index >= static_cast<int>(queue.size())) {
        break;
      }

      if (!decoder.is_open()) {
        AudioInfo info;
        if (decoder.Open(queue[static_cast<std::size_t>(index)].c_str(),
                         &info) != NOPE_MUSIC_OK) {
          ++index;
          current_index.store(index);
          continue;
        }
        current_index.store(index);
        if (!resampler.Configure(info.sample_rate, info.channel_count,
                                 device.sample_rate, device.channel_count)) {
          decoder.Close();
          ++index;
          current_index.store(index);
          continue;
        }
        source_chunk.assign(
            kDecodeChunkFrames * static_cast<std::size_t>(info.channel_count),
            0.0f);
      }

      std::size_t frames = 0;
      const nope_music_status status = decoder.Read(
          source_chunk.data(), kDecodeChunkFrames, &frames);
      converted.clear();
      if (status != NOPE_MUSIC_OK) {
        decoder.Close();
        ++index;
        current_index.store(index);
        continue;
      }

      if (frames == 0) {
        resampler.Flush(&converted);
        if (!WriteAll(converted)) {
          break;
        }
        decoder.Close();
        ++index;
        current_index.store(index);
        continue;
      }

      resampler.Process(source_chunk.data(), frames, &converted);
      if (!WriteAll(converted)) {
        break;
      }
    }

    if (!stopping.load()) {
      if (output) {
        output->Stop();
      }
      finished.store(true);
    }
    producer_running.store(false);
  }
#else
  void ProducerLoop(int) {}
#endif
};

PlayerEngine::PlayerEngine()
    : impl_(std::make_unique<Impl>()) {}

PlayerEngine::PlayerEngine(OutputFactory factory)
    : impl_(std::make_unique<Impl>()) {
  impl_->factory = std::move(factory);
}

PlayerEngine::~PlayerEngine() {
  Stop();
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->output) {
    impl_->output->Close();
  }
}

bool PlayerEngine::has_source() const { return !impl_->queue.empty(); }

nope_music_status PlayerEngine::SetQueue(const char* const* paths,
                                         std::size_t count) {
  if (paths == nullptr || count == 0) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }

  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->producer_running.load()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
#ifdef NOPE_MUSIC_WITH_FFMPEG
  impl_->queue.clear();
  impl_->queue.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    if (paths[i] == nullptr) {
      return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
    }
    impl_->queue.emplace_back(paths[i]);
  }
  impl_->current_index.store(0);
  impl_->finished.store(false);
  impl_->skip_target.store(-1);
  if (impl_->output) {
    impl_->output->Close();
    impl_->output.reset();
    impl_->output_ready = false;
  }
  return NOPE_MUSIC_OK;
#else
  (void)paths;
  (void)count;
  return NOPE_MUSIC_ERROR_NOT_IMPLEMENTED;
#endif
}

nope_music_status PlayerEngine::SetSource(const char* path_utf8) {
  if (path_utf8 == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }
  const char* paths[] = {path_utf8};
  return SetQueue(paths, 1);
}

nope_music_status PlayerEngine::ClearQueue() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->producer_running.load()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  impl_->queue.clear();
  impl_->current_index.store(0);
  impl_->finished.store(false);
  impl_->skip_target.store(-1);
  if (impl_->output) {
    impl_->output->Close();
    impl_->output.reset();
    impl_->output_ready = false;
  }
  return NOPE_MUSIC_OK;
}

nope_music_status PlayerEngine::Play() {
  std::lock_guard<std::mutex> lock(impl_->mutex);

  if (impl_->producer_running.load()) {
    if (impl_->paused.load()) {
      impl_->paused.store(false);
      if (!impl_->output || !impl_->output->Start()) {
        return NOPE_MUSIC_ERROR_INTERNAL;
      }
      impl_->Notify();
    }
    return NOPE_MUSIC_OK;
  }

  if (impl_->queue.empty()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  if (impl_->producer.joinable()) {
    impl_->producer.join();
  }

  if (impl_->finished.load()) {
    impl_->finished.store(false);
    impl_->current_index.store(0);
  }

  if (!impl_->output_ready && !impl_->CreateOutput()) {
    return NOPE_MUSIC_ERROR_INTERNAL;
  }

  impl_->stopping.store(false);
  impl_->paused.store(false);
  impl_->skip_target.store(-1);

  int start = impl_->current_index.load();
  if (start < 0 || start >= static_cast<int>(impl_->queue.size())) {
    start = 0;
  }

  if (!impl_->output || !impl_->output->Start()) {
    return NOPE_MUSIC_ERROR_INTERNAL;
  }

  impl_->producer_running.store(true);
  impl_->producer = std::thread([this, start]() {
    impl_->ProducerLoop(start);
  });
  return NOPE_MUSIC_OK;
}

nope_music_status PlayerEngine::Pause() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->producer_running.load() || impl_->paused.load()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  impl_->paused.store(true);
  impl_->Notify();
  if (impl_->output) {
    impl_->output->Stop();
  }
  return NOPE_MUSIC_OK;
}

nope_music_status PlayerEngine::Stop() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->stopping.store(true);
  impl_->paused.store(false);
  impl_->skip_target.store(-1);
  impl_->Notify();
  if (impl_->producer.joinable()) {
    impl_->producer.join();
  }
  if (impl_->output) {
    impl_->output->Stop();
  }
  impl_->producer_running.store(false);
  impl_->finished.store(false);
  impl_->current_index.store(0);
  return NOPE_MUSIC_OK;
}

nope_music_status PlayerEngine::Next() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->producer_running.load()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  const int target = impl_->current_index.load() + 1;
  impl_->skip_target.store(
      target >= static_cast<int>(impl_->queue.size())
          ? static_cast<int>(impl_->queue.size())
          : target);
  impl_->Notify();
  return NOPE_MUSIC_OK;
}

bool PlayerEngine::finished() const { return impl_->finished.load(); }

bool PlayerEngine::using_device() const { return impl_->using_device.load(); }

std::uint64_t PlayerEngine::underrun_count() const {
  return impl_->output ? impl_->output->underrun_count() : 0;
}

}  // namespace nope::music
