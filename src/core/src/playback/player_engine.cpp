#include "playback/player_engine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <mutex>
#include <string>
#include <thread>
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

constexpr std::size_t kFeedChunkFrames = 4096;

}  // namespace

struct PlayerEngine::Impl {
  std::mutex mutex;
  std::string path;

  std::vector<float> source_samples;
  int source_rate = 0;
  int source_channels = 0;

  std::vector<float> device_samples;
  int device_rate = 0;
  int device_channels = 0;

  std::unique_ptr<AudioOutput> output;
#ifdef NOPE_MUSIC_WITH_FFMPEG
  AudioResampler resampler;
#endif
  bool prepared = false;

  std::size_t position_frames = 0;
  std::atomic<bool> stop_requested{false};
  std::thread feed_thread;

  std::size_t total_frames() const {
    if (device_channels <= 0) {
      return 0;
    }
    return device_samples.size() / static_cast<std::size_t>(device_channels);
  }

  bool IsFeeding() const { return feed_thread.joinable(); }

  void JoinFeedThread() {
    stop_requested.store(true);
    if (feed_thread.joinable()) {
      feed_thread.join();
    }
  }

  bool PrepareOutput() {
    if (prepared) {
      return true;
    }
    if (source_samples.empty() || source_rate <= 0 || source_channels <= 0) {
      return false;
    }

    const OutputFormat source_format{source_rate, source_channels};
    output.reset();
#ifdef _WIN32
    {
      auto wasapi = std::make_unique<WasapiOutput>();
      if (wasapi->Open(source_format)) {
        output = std::move(wasapi);
      }
    }
#endif
    if (!output) {
      auto fallback = std::make_unique<NullOutput>();
      if (!fallback->Open(source_format)) {
        return false;
      }
      output = std::move(fallback);
    }

    const OutputFormat device_format = output->format();
    if (device_format.sample_rate <= 0 || device_format.channel_count <= 0) {
      output.reset();
      return false;
    }
    device_rate = device_format.sample_rate;
    device_channels = device_format.channel_count;

    device_samples.clear();
    if (device_rate == source_rate &&
        device_channels == source_channels) {
      device_samples = source_samples;
    } else {
#ifdef NOPE_MUSIC_WITH_FFMPEG
      if (!resampler.Configure(source_rate, source_channels, device_rate,
                               device_channels)) {
        output.reset();
        return false;
      }
      const std::size_t channels = static_cast<std::size_t>(source_channels);
      std::size_t offset = 0;
      while (offset < source_samples.size()) {
        const std::size_t frames_left =
            (source_samples.size() - offset) / channels;
        const std::size_t take = std::min(frames_left, kFeedChunkFrames);
        resampler.Process(source_samples.data() + offset, take,
                          &device_samples);
        offset += take * channels;
      }
      resampler.Flush(&device_samples);
#else
      output.reset();
      return false;
#endif
    }

    position_frames = 0;
    prepared = true;
    return true;
  }

  void FeedLoop() {
    const std::size_t channels = static_cast<std::size_t>(device_channels);
    while (!stop_requested.load()) {
      const std::size_t total = total_frames();
      if (position_frames >= total) {
        break;
      }
      const std::size_t chunk =
          std::min(total - position_frames, kFeedChunkFrames);
      const std::size_t written = output->Write(
          device_samples.data() + position_frames * channels, chunk);
      if (written == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        continue;
      }
      position_frames += written;
    }
  }
};

PlayerEngine::PlayerEngine() : impl_(std::make_unique<Impl>()) {}

PlayerEngine::~PlayerEngine() {
  Stop();
  if (impl_->output) {
    impl_->output->Close();
  }
}

bool PlayerEngine::has_source() const { return !impl_->path.empty(); }

nope_music_status PlayerEngine::SetSource(const char* path_utf8) {
  if (path_utf8 == nullptr) {
    return NOPE_MUSIC_ERROR_INVALID_ARGUMENT;
  }

#ifdef NOPE_MUSIC_WITH_FFMPEG
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->IsFeeding()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }

  AudioDecoder decoder;
  DecodedAudio decoded;
  const nope_music_status status = decoder.DecodeFile(path_utf8, &decoded);
  if (status != NOPE_MUSIC_OK) {
    impl_->path.clear();
    impl_->source_samples.clear();
    impl_->prepared = false;
    return status;
  }

  impl_->path = path_utf8;
  impl_->source_samples = std::move(decoded.samples);
  impl_->source_rate = decoded.sample_rate;
  impl_->source_channels = decoded.channel_count;
  impl_->device_samples.clear();
  impl_->prepared = false;
  impl_->position_frames = 0;
  return NOPE_MUSIC_OK;
#else
  (void)path_utf8;
  return NOPE_MUSIC_ERROR_NOT_IMPLEMENTED;
#endif
}

nope_music_status PlayerEngine::Play() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->IsFeeding()) {
    return NOPE_MUSIC_OK;
  }
  if (!impl_->PrepareOutput()) {
    return NOPE_MUSIC_ERROR_INTERNAL;
  }
  if (impl_->position_frames >= impl_->total_frames()) {
    impl_->position_frames = 0;
  }
  if (!impl_->output->Start()) {
    return NOPE_MUSIC_ERROR_INTERNAL;
  }
  impl_->stop_requested.store(false);
  impl_->feed_thread = std::thread([this]() { impl_->FeedLoop(); });
  return NOPE_MUSIC_OK;
}

nope_music_status PlayerEngine::Pause() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->IsFeeding()) {
    return NOPE_MUSIC_ERROR_INVALID_STATE;
  }
  impl_->JoinFeedThread();
  impl_->output->Stop();
  return NOPE_MUSIC_OK;
}

nope_music_status PlayerEngine::Stop() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->JoinFeedThread();
  if (impl_->output) {
    impl_->output->Stop();
  }
  impl_->position_frames = 0;
  return NOPE_MUSIC_OK;
}

}  // namespace nope::music
