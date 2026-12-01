#include "playback/player_engine.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <mutex>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "audio/equalizer.h"
#include "audio/null_output.h"
#include "util/logging.h"
#ifdef _WIN32
#include "audio/wasapi_output.h"
#endif

#ifdef NOPEMUSIC_WITH_FFMPEG
#include "audio/audio_decoder.h"
#include "audio/resampler.h"
#endif

namespace nope::music {

namespace {

constexpr std::size_t kDecodeChunkFrames = 8192;

std::mt19937& ShuffleEngine() {
  static thread_local std::mt19937 engine(std::random_device{}());
  return engine;
}

std::unique_ptr<AudioOutput> CreateDefaultOutput(const OutputFormat& hint,
                                                 const std::string& device_id) {
#ifdef _WIN32
  {
    auto wasapi = std::make_unique<WasapiOutput>();
    if (!device_id.empty()) {
      wasapi->set_device_id(device_id);
    }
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

// Invokes callbacks from its own thread so playback never blocks on the host.
class EventDispatcher {
 public:
  EventDispatcher() : thread_( &EventDispatcher::Run, this) {}

  ~EventDispatcher() {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stopping_ = true;
    }
    condition_.notify_all();
    if (thread_.joinable()) {
      if (thread_.get_id() == std::this_thread::get_id()) {
        // Callback tried to destroy the player; joining self would deadlock.
        thread_.detach();
      } else {
        thread_.join();
      }
    }
  }

  void SetSink(EventSink sink) {
    std::lock_guard<std::mutex> lock(mutex_);
    sink_ = std::move(sink);
  }

  void Emit(int type, std::string message) {
    {
      std::lock_guard<std::mutex> lock(mutex_);
      if (stopping_) {
        return;
      }
      if (queue_.size() >= 256) {
        queue_.pop_front();
      }
      queue_.emplace_back(type, std::move(message));
    }
    condition_.notify_one();
  }

 private:
  void Run() {
    while (true) {
      std::pair<int, std::string> item;
      EventSink sink;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        condition_.wait(lock, [this] {
          return stopping_ || !queue_.empty();
        });
        if (stopping_ && queue_.empty()) {
          return;
        }
        item = std::move(queue_.front());
        queue_.pop_front();
        sink = sink_;
      }
      if (sink) {
        sink(item.first, item.second);
      }
    }
  }

  std::mutex mutex_;
  std::condition_variable condition_;
  std::deque<std::pair<int, std::string>> queue_;
  bool stopping_ = false;
  EventSink sink_;
  std::thread thread_;
};

}  // namespace

struct PlayerEngine::Impl {
  mutable std::mutex mutex;
  mutable std::mutex output_mutex;
  mutable std::mutex order_mutex;
  mutable std::mutex queue_mutex;
  std::mutex seek_mutex;

  std::vector<std::string> queue;
  std::vector<int> order;
  std::size_t cursor = 0;
  std::vector<int> history;

  OutputFactory factory;
  std::unique_ptr<AudioOutput> output;
  bool output_ready = false;
  std::string device_id;
  std::atomic<bool> device_change{false};

  std::thread producer;
  std::atomic<bool> producer_running{false};
  std::atomic<bool> paused{false};
  std::atomic<bool> stopping{false};
  std::atomic<bool> finished{false};
  std::atomic<bool> manual_next{false};
  std::atomic<bool> manual_previous{false};
  std::atomic<bool> wake{false};
  std::atomic<bool> using_device{false};
  std::atomic<int> repeat{0};
  std::atomic<int> volume{100};
  std::atomic<bool> muted{false};
  std::atomic<int> current_source{0};
  std::atomic<int> source_rate{0};
  std::atomic<int> device_rate{0};
  std::atomic<std::int64_t> duration_ms{0};
  std::atomic<std::int64_t> base_ms{0};
  std::atomic<std::uint64_t> base_frames{0};
  Equalizer equalizer;

  struct SeekRequest {
    bool valid = false;
    int track = -1;
    std::int64_t position_ms = 0;
  };
  SeekRequest seek;

  std::mutex wait_mutex;
  std::condition_variable wait_cv;
  EventDispatcher events;

  void Notify() {
    wake.store(true);
    wait_cv.notify_all();
  }

  enum class WaitResult { kContinue, kStopped, kWake };

  // Returns kWake when a request arrived while paused so the caller can return
  // to the loop top and apply it before feeding more audio.
  WaitResult WaitIfPaused() {
    if (!paused.load()) {
      return stopping.load() ? WaitResult::kStopped : WaitResult::kContinue;
    }
    std::unique_lock<std::mutex> lock(wait_mutex);
    wait_cv.wait(lock, [this] {
      return !paused.load() || stopping.load() || wake.load();
    });
    if (stopping.load()) {
      return WaitResult::kStopped;
    }
    if (wake.exchange(false)) {
      return WaitResult::kWake;
    }
    return WaitResult::kContinue;
  }

  OutputFormat DeviceFormat() const {
    std::lock_guard<std::mutex> lock(output_mutex);
    return output ? output->format() : OutputFormat{};
  }

  std::uint64_t DeviceFrames() const {
    std::lock_guard<std::mutex> lock(output_mutex);
    return output ? output->frames_played() : 0;
  }

  bool EnsureOutput(const OutputFormat& hint) {
    std::string requested;
    {
      std::lock_guard<std::mutex> lock(output_mutex);
      requested = device_id;
    }
    std::unique_ptr<AudioOutput> fresh =
        factory ? factory(hint) : CreateDefaultOutput(hint, requested);
    if (!fresh) {
      return false;
    }
    std::lock_guard<std::mutex> lock(output_mutex);
    if (output) {
      output->Close();
    }
    output = std::move(fresh);
    output_ready = true;
    using_device.store(output->is_device());
    device_rate.store(output->format().sample_rate);
    return true;
  }

  // Requires impl->mutex. Rewrites the order starting at start; shuffles the
  // rest when the shuffle mode is active.
  void BuildOrder(std::size_t start) {
    std::lock_guard<std::mutex> lock(order_mutex);
    order.clear();
    for (int i = 0; i < static_cast<int>(queue.size()); ++i) {
      order.push_back(i);
    }
    if (order.empty()) {
      cursor = 0;
      current_source.store(0);
      history.clear();
      return;
    }
    if (start >= order.size()) {
      start = 0;
    }
    const int anchor = order[start];
    if (repeat.load() == static_cast<int>(RepeatModeValue::kShuffle)) {
      std::vector<int> rest;
      for (int value : order) {
        if (value != anchor) {
          rest.push_back(value);
        }
      }
      std::shuffle(rest.begin(), rest.end(), ShuffleEngine());
      order.clear();
      order.push_back(anchor);
      order.insert(order.end(), rest.begin(), rest.end());
    }
    cursor = 0;
    current_source.store(anchor);
    history.clear();
  }

  enum class RepeatModeValue { kSequential = 0, kOne = 1, kAll = 2, kShuffle = 3 };

  void ClearSeek() {
    std::lock_guard<std::mutex> lock(seek_mutex);
    seek.valid = false;
  }

  bool StepForward(bool automatic) {
    std::lock_guard<std::mutex> lock(order_mutex);
    if (order.empty()) {
      return false;
    }
    if (automatic && repeat.load() == 1) {
      return true;
    }
    history.push_back(order[cursor]);
    if (cursor + 1 < order.size()) {
      ++cursor;
    } else if (repeat.load() == 2) {
      cursor = 0;
    } else {
      return false;
    }
    current_source.store(order[cursor]);
    base_ms.store(0);
    duration_ms.store(0);
    return true;
  }

  bool StepBack() {
    std::lock_guard<std::mutex> lock(order_mutex);
    if (order.empty()) {
      return false;
    }
    if (!history.empty()) {
      const int previous = history.back();
      history.pop_back();
      const auto it = std::find(order.begin(), order.end(), previous);
      if (it != order.end()) {
        cursor = static_cast<std::size_t>(it - order.begin());
      }
    } else if (repeat.load() == 2) {
      cursor = order.size() - 1;
    } else {
      // Restart the current track.
      base_ms.store(0);
      duration_ms.store(0);
      return true;
    }
    current_source.store(order[cursor]);
    base_ms.store(0);
    duration_ms.store(0);
    return true;
  }

  void ApplyVolume(std::vector<float>* samples) const {
    const int level = volume.load();
    const bool is_muted = muted.load();
    if (level == 100 && !is_muted) {
      return;
    }
    const float gain = is_muted ? 0.0f : static_cast<float>(level) / 100.0f;
    for (float& sample : *samples) {
      sample *= gain;
    }
  }

  enum class WriteResult { kOk, kStopped, kDeviceLost, kInterrupted };

  bool HasPendingRequest() {
    {
      std::lock_guard<std::mutex> lock(seek_mutex);
      if (seek.valid) {
        return true;
      }
    }
    return manual_next.load() || manual_previous.load();
  }

  // offset_io carries partial progress so a pause/resume does not drop the
  // remainder of the current chunk.
  WriteResult WriteAll(const std::vector<float>& samples,
                       std::size_t* offset_io) {
    if (offset_io == nullptr) {
      return WriteResult::kStopped;
    }
    if (samples.empty()) {
      *offset_io = 0;
      return WriteResult::kOk;
    }
    const OutputFormat device = DeviceFormat();
    if (device.channel_count <= 0) {
      return WriteResult::kStopped;
    }
    const std::size_t channels =
        static_cast<std::size_t>(device.channel_count);
    const std::size_t total = samples.size() / channels;
    std::size_t offset = *offset_io;

    while (offset < total) {
      if (stopping.load()) {
        return WriteResult::kStopped;
      }
      if (paused.load()) {
        const WaitResult wait = WaitIfPaused();
        if (wait == WaitResult::kStopped) {
          return WriteResult::kStopped;
        }
        if (wait == WaitResult::kWake) {
          *offset_io = offset;
          return WriteResult::kInterrupted;
        }
        continue;
      }

      std::size_t written = 0;
      bool lost = false;
      {
        std::lock_guard<std::mutex> lock(output_mutex);
        if (!output) {
          return WriteResult::kStopped;
        }
        if (output->device_lost()) {
          return WriteResult::kDeviceLost;
        }
        written = output->Write(samples.data() + offset * channels,
                                total - offset);
        lost = output->device_lost();
      }
      if (written == 0) {
        if (lost) {
          return WriteResult::kDeviceLost;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        continue;
      }
      offset += written;
    }
    *offset_io = offset;
    return WriteResult::kOk;
  }

#ifdef NOPEMUSIC_WITH_FFMPEG
  bool ApplySeekRequest(AudioDecoder* decoder, AudioResampler* resampler,
                        int source_channels) {
    SeekRequest request;
    {
      std::lock_guard<std::mutex> lock(seek_mutex);
      if (!seek.valid) {
        return false;
      }
      request = seek;
      seek.valid = false;
    }
    if (!decoder->is_open() ||
        request.track != current_source.load()) {
      return false;
    }

    const OutputFormat device = DeviceFormat();
    {
      std::lock_guard<std::mutex> lock(output_mutex);
      if (output) {
        output->Flush();
      }
    }
    if (decoder->Seek(request.position_ms) != NOPEMUSIC_OK) {
      Log(LogLevel::kError, "player: seek failed");
      events.Emit(static_cast<int>(PlayerEvent::kError), "seek failed");
      return false;
    }
    if (!resampler->Configure(source_rate.load(), source_channels,
                              device.sample_rate, device.channel_count)) {
      return false;
    }
    base_ms.store(request.position_ms);
    {
      std::lock_guard<std::mutex> lock(output_mutex);
      base_frames.store(output ? output->frames_played() : 0);
    }
    return true;
  }

  bool HandleDeviceLoss(AudioDecoder* decoder, AudioResampler* resampler,
                        int source_channels) {
    Log(LogLevel::kWarn, "player: audio device lost");
    events.Emit(static_cast<int>(PlayerEvent::kDeviceLost), std::string());
    const std::int64_t position = PositionMs();
    const OutputFormat hint{source_rate.load(), source_channels};
    if (!EnsureOutput(hint)) {
      Log(LogLevel::kError, "player: device reopen failed");
      events.Emit(static_cast<int>(PlayerEvent::kError),
                  "device reopen failed");
      return false;
    }

    const OutputFormat device = DeviceFormat();
    if (!resampler->Configure(source_rate.load(), source_channels,
                              device.sample_rate, device.channel_count)) {
      return false;
    }
    if (decoder->Seek(position) != NOPEMUSIC_OK) {
      return false;
    }
    base_ms.store(position);
    {
      std::lock_guard<std::mutex> lock(output_mutex);
      if (!output) {
        return false;
      }
      base_frames.store(output->frames_played());
      device_rate.store(device.sample_rate);
      if (!paused.load() && !output->Start()) {
        return false;
      }
    }
    Log(LogLevel::kInfo, "player: audio device reopened");
    events.Emit(static_cast<int>(PlayerEvent::kDeviceReopened), std::string());
    return true;
  }

  // Switches to the device pinned by SetOutputDevice while audio is running.
  // Runs on the producer thread so the old output is never torn down from
  // another thread while it is being written to.
  bool ApplyDeviceChange(AudioDecoder* decoder, AudioResampler* resampler,
                         int source_channels) {
    const std::int64_t position = PositionMs();
    const int rate = source_rate.load() > 0 ? source_rate.load() : 44100;
    const int channels = source_channels > 0 ? source_channels : 2;
    if (!EnsureOutput(OutputFormat{rate, channels})) {
      Log(LogLevel::kError, "player: output device switch failed");
      events.Emit(static_cast<int>(PlayerEvent::kError),
                  "output device switch failed");
      return false;
    }

    const OutputFormat device = DeviceFormat();
    if (device.channel_count > 0) {
      equalizer.Configure(device.sample_rate, device.channel_count);
    }
    if (!resampler->Configure(rate, channels, device.sample_rate,
                              device.channel_count)) {
      return false;
    }
    if (decoder->is_open() && decoder->Seek(position) != NOPEMUSIC_OK) {
      return false;
    }
    base_ms.store(position);
    {
      std::lock_guard<std::mutex> lock(output_mutex);
      if (!output) {
        return false;
      }
      base_frames.store(output->frames_played());
      device_rate.store(device.sample_rate);
      if (!paused.load() && !output->Start()) {
        return false;
      }
    }
    Log(LogLevel::kInfo, "player: output device switched");
    return true;
  }

  void ProducerLoop() {
    AudioDecoder decoder;
    AudioResampler resampler;
    std::vector<float> source_chunk;
    std::vector<float> converted;
    int source_channels = 0;
    float track_gain = 1.0f;

    while (!stopping.load()) {
      if (device_change.exchange(false)) {
        if (!ApplyDeviceChange(&decoder, &resampler, source_channels)) {
          decoder.Close();
          if (!StepForward(false)) {
            break;
          }
        }
        continue;
      }
      if (manual_previous.exchange(false)) {
        decoder.Close();
        if (!StepBack()) {
          break;
        }
        continue;
      }
      if (manual_next.exchange(false)) {
        decoder.Close();
        if (!StepForward(false)) {
          break;
        }
        continue;
      }

      ApplySeekRequest(&decoder, &resampler, source_channels);

      const WaitResult wait = WaitIfPaused();
      if (wait == WaitResult::kStopped) {
        break;
      }
      if (wait == WaitResult::kWake) {
        continue;
      }

      if (!decoder.is_open()) {
        const int index = current_source.load();
        std::string path;
        {
          std::lock_guard<std::mutex> queue_lock(queue_mutex);
          if (index < 0 || index >= static_cast<int>(queue.size())) {
            break;
          }
          path = queue[static_cast<std::size_t>(index)];
        }
        AudioInfo info;
        if (decoder.Open(path.c_str(), &info) != NOPEMUSIC_OK) {
          events.Emit(static_cast<int>(PlayerEvent::kError), path);
          decoder.Close();
          if (!StepForward(false)) {
            break;
          }
          continue;
        }

        source_rate.store(info.sample_rate);
        source_channels = info.channel_count;
        duration_ms.store(info.duration_ms);
        track_gain = std::pow(10.0f, info.replaygain_db / 20.0f);

        const OutputFormat device = DeviceFormat();
        equalizer.Configure(device.sample_rate, device.channel_count);
        if (!resampler.Configure(info.sample_rate, info.channel_count,
                                 device.sample_rate, device.channel_count)) {
          decoder.Close();
          if (!StepForward(false)) {
            break;
          }
          continue;
        }
        source_chunk.assign(
            kDecodeChunkFrames * static_cast<std::size_t>(info.channel_count),
            0.0f);

        {
          std::lock_guard<std::mutex> lock(output_mutex);
          base_ms.store(0);
          base_frames.store(output ? output->frames_played() : 0);
          device_rate.store(device.sample_rate);
        }
        events.Emit(static_cast<int>(PlayerEvent::kTrackChanged), path);
      }

      std::size_t frames = 0;
      const nopemusic_status status =
          decoder.Read(source_chunk.data(), kDecodeChunkFrames, &frames);
      if (status != NOPEMUSIC_OK) {
        std::string failed_path;
        {
          const int index = current_source.load();
          std::lock_guard<std::mutex> queue_lock(queue_mutex);
          if (index >= 0 && index < static_cast<int>(queue.size())) {
            failed_path = queue[static_cast<std::size_t>(index)];
          }
        }
        events.Emit(static_cast<int>(PlayerEvent::kError), failed_path);
        decoder.Close();
        if (!StepForward(false)) {
          break;
        }
        continue;
      }

      converted.clear();
      const bool at_end = frames == 0;
      if (at_end) {
        resampler.Flush(&converted);
      } else {
        resampler.Process(source_chunk.data(), frames, &converted);
      }
      if (track_gain != 1.0f) {
        for (float& sample : converted) {
          sample *= track_gain;
        }
      }
      const OutputFormat output_format = DeviceFormat();
      if (output_format.channel_count > 0) {
        equalizer.Process(
            converted.data(),
            converted.size() / static_cast<std::size_t>(output_format.channel_count));
      }
      ApplyVolume(&converted);

      std::size_t write_offset = 0;
      bool discard_chunk = false;
      while (true) {
        const WriteResult result = WriteAll(converted, &write_offset);
        if (result == WriteResult::kOk) {
          break;
        }
        if (result == WriteResult::kStopped) {
          discard_chunk = true;
          break;
        }
        if (result == WriteResult::kDeviceLost) {
          if (!HandleDeviceLoss(&decoder, &resampler, source_channels)) {
            discard_chunk = true;
          }
          break;
        }
        // Interrupted: a seek or skip is pending, otherwise the pause ended
        // and the same chunk continues where it stopped.
        if (HasPendingRequest()) {
          break;
        }
      }

      if (discard_chunk) {
        break;
      }
      if (HasPendingRequest()) {
        continue;
      }
      if (at_end) {
        decoder.Close();
        if (!StepForward(true)) {
          break;
        }
      }
    }

    if (!stopping.load()) {
      {
        std::lock_guard<std::mutex> lock(output_mutex);
        if (output) {
          output->Stop();
        }
      }
      finished.store(true);
      Log(LogLevel::kInfo, "player: queue finished");
      events.Emit(static_cast<int>(PlayerEvent::kQueueFinished), std::string());
    }
    producer_running.store(false);
  }
#else
  void ProducerLoop() {}
#endif

  std::int64_t PositionMs() const {
    const int rate = device_rate.load();
    if (rate <= 0) {
      return base_ms.load();
    }
    const std::uint64_t frames = DeviceFrames();
    const std::uint64_t base = base_frames.load();
    const std::uint64_t delta = frames > base ? frames - base : 0;
    std::int64_t position =
        base_ms.load() + static_cast<std::int64_t>(delta) * 1000 / rate;
    const std::int64_t duration = duration_ms.load();
    if (duration > 0 && position > duration) {
      position = duration;
    }
    return position < 0 ? 0 : position;
  }
};

PlayerEngine::PlayerEngine() : impl_(std::make_unique<Impl>()) {}

PlayerEngine::PlayerEngine(OutputFactory factory)
    : impl_(std::make_unique<Impl>()) {
  impl_->factory = std::move(factory);
}

PlayerEngine::~PlayerEngine() {
  Stop();
  std::lock_guard<std::mutex> lock(impl_->output_mutex);
  if (impl_->output) {
    impl_->output->Close();
  }
}

bool PlayerEngine::has_source() const {
  std::lock_guard<std::mutex> lock(impl_->queue_mutex);
  return !impl_->queue.empty();
}

nopemusic_status PlayerEngine::SetQueue(const char* const* paths,
                                         std::size_t count) {
  if (paths == nullptr || count == 0) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->producer_running.load()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
#ifdef NOPEMUSIC_WITH_FFMPEG
  std::lock_guard<std::mutex> queue_lock(impl_->queue_mutex);
  impl_->queue.clear();
  impl_->queue.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    if (paths[i] == nullptr) {
      return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
    }
    impl_->queue.emplace_back(paths[i]);
  }
  impl_->BuildOrder(0);
  impl_->finished.store(false);
  impl_->ClearSeek();
  impl_->base_ms.store(0);
  impl_->duration_ms.store(0);
  if (impl_->output) {
    std::lock_guard<std::mutex> out(impl_->output_mutex);
    impl_->output->Close();
    impl_->output.reset();
    impl_->output_ready = false;
  }
  return NOPEMUSIC_OK;
#else
  (void)paths;
  (void)count;
  return NOPEMUSIC_ERROR_NOT_IMPLEMENTED;
#endif
}

nopemusic_status PlayerEngine::AppendToQueue(const char* const* paths,
                                              std::size_t count) {
  if (paths == nullptr || count == 0) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  std::vector<int> added;
  added.reserve(count);
  {
    std::lock_guard<std::mutex> queue_lock(impl_->queue_mutex);
    for (std::size_t i = 0; i < count; ++i) {
      if (paths[i] == nullptr) {
        return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
      }
      impl_->queue.emplace_back(paths[i]);
      added.push_back(static_cast<int>(impl_->queue.size()) - 1);
    }
  }

  std::lock_guard<std::mutex> order_lock(impl_->order_mutex);
  if (impl_->order.empty()) {
    impl_->order = added;
    impl_->cursor = 0;
    impl_->history.clear();
    impl_->current_source.store(added.front());
  } else {
    impl_->order.insert(impl_->order.end(), added.begin(), added.end());
  }
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::InsertNext(const char* const* paths,
                                           std::size_t count) {
  if (paths == nullptr || count == 0) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }

  std::vector<int> added;
  added.reserve(count);
  {
    std::lock_guard<std::mutex> queue_lock(impl_->queue_mutex);
    for (std::size_t i = 0; i < count; ++i) {
      if (paths[i] == nullptr) {
        return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
      }
      impl_->queue.emplace_back(paths[i]);
      added.push_back(static_cast<int>(impl_->queue.size()) - 1);
    }
  }

  std::lock_guard<std::mutex> order_lock(impl_->order_mutex);
  if (impl_->order.empty()) {
    impl_->order = added;
    impl_->cursor = 0;
    impl_->history.clear();
    impl_->current_source.store(added.front());
  } else {
    if (impl_->cursor >= impl_->order.size()) {
      impl_->cursor = impl_->order.size() - 1;
    }
    impl_->order.insert(impl_->order.begin() +
                            static_cast<std::ptrdiff_t>(impl_->cursor + 1),
                        added.begin(), added.end());
  }
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::SetSource(const char* path_utf8) {
  if (path_utf8 == nullptr) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  const char* paths[] = {path_utf8};
  return SetQueue(paths, 1);
}

nopemusic_status PlayerEngine::ClearQueue() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (impl_->producer_running.load()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  {
    std::lock_guard<std::mutex> queue_lock(impl_->queue_mutex);
    impl_->queue.clear();
  }
  {
    std::lock_guard<std::mutex> order_lock(impl_->order_mutex);
    impl_->order.clear();
    impl_->cursor = 0;
    impl_->history.clear();
  }
  impl_->current_source.store(0);
  impl_->finished.store(false);
  impl_->ClearSeek();
  impl_->base_ms.store(0);
  impl_->duration_ms.store(0);
  if (impl_->output) {
    std::lock_guard<std::mutex> out(impl_->output_mutex);
    impl_->output->Close();
    impl_->output.reset();
    impl_->output_ready = false;
  }
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::Play() {
  std::lock_guard<std::mutex> lock(impl_->mutex);

  if (impl_->producer_running.load()) {
    if (impl_->paused.load()) {
      impl_->paused.store(false);
      {
        std::lock_guard<std::mutex> out(impl_->output_mutex);
        if (!impl_->output || !impl_->output->Start()) {
          return NOPEMUSIC_ERROR_INTERNAL;
        }
      }
      impl_->Notify();
    }
    return NOPEMUSIC_OK;
  }

  std::vector<std::string> queue_snapshot;
  {
    std::lock_guard<std::mutex> queue_lock(impl_->queue_mutex);
    queue_snapshot = impl_->queue;
    if (impl_->finished.load()) {
      impl_->finished.store(false);
      impl_->ClearSeek();
      impl_->BuildOrder(0);
      impl_->base_ms.store(0);
      impl_->duration_ms.store(0);
    }
  }
  if (queue_snapshot.empty()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  if (impl_->producer.joinable()) {
    impl_->producer.join();
  }

#ifdef NOPEMUSIC_WITH_FFMPEG
  if (!impl_->output_ready) {
    OutputFormat hint{44100, 2};
    for (const std::string& path : queue_snapshot) {
      AudioDecoder probe;
      AudioInfo info;
      if (probe.Open(path.c_str(), &info) == NOPEMUSIC_OK) {
        hint = OutputFormat{info.sample_rate, info.channel_count};
        break;
      }
    }
    if (!impl_->EnsureOutput(hint)) {
      return NOPEMUSIC_ERROR_INTERNAL;
    }
  }
#else
  if (!impl_->output_ready) {
    return NOPEMUSIC_ERROR_NOT_IMPLEMENTED;
  }
#endif

  {
    std::lock_guard<std::mutex> out(impl_->output_mutex);
    if (!impl_->output || !impl_->output->Start()) {
      return NOPEMUSIC_ERROR_INTERNAL;
    }
    impl_->base_frames.store(impl_->output->frames_played());
    impl_->device_rate.store(impl_->output->format().sample_rate);
  }

  impl_->stopping.store(false);
  impl_->paused.store(false);
  impl_->manual_next.store(false);
  impl_->manual_previous.store(false);
  impl_->base_ms.store(0);
  impl_->producer_running.store(true);
  impl_->producer = std::thread([this]() { impl_->ProducerLoop(); });
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::Pause() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->producer_running.load() || impl_->paused.load()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  impl_->paused.store(true);
  impl_->Notify();
  {
    std::lock_guard<std::mutex> out(impl_->output_mutex);
    if (impl_->output) {
      impl_->output->Stop();
    }
  }
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::Stop() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->stopping.store(true);
  impl_->paused.store(false);
  impl_->manual_next.store(false);
  impl_->manual_previous.store(false);
  impl_->ClearSeek();
  impl_->Notify();
  if (impl_->producer.joinable()) {
    impl_->producer.join();
  }
  {
    std::lock_guard<std::mutex> out(impl_->output_mutex);
    if (impl_->output) {
      impl_->output->Stop();
    }
  }
  impl_->producer_running.store(false);
  impl_->finished.store(false);
  impl_->base_ms.store(0);
  impl_->duration_ms.store(0);
  if (!impl_->queue.empty()) {
    impl_->BuildOrder(0);
  }
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::Next() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->producer_running.load()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  impl_->ClearSeek();
  impl_->manual_next.store(true);
  impl_->Notify();
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::Previous() {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->producer_running.load()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  impl_->ClearSeek();
  impl_->manual_previous.store(true);
  impl_->Notify();
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::Seek(std::int64_t position_ms) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  if (!impl_->producer_running.load()) {
    return NOPEMUSIC_ERROR_INVALID_STATE;
  }
  if (position_ms < 0) {
    position_ms = 0;
  }
  const std::int64_t duration = impl_->duration_ms.load();
  if (duration > 0 && position_ms > duration) {
    position_ms = duration;
  }
  {
    std::lock_guard<std::mutex> seek_lock(impl_->seek_mutex);
    impl_->seek.valid = true;
    impl_->seek.track = impl_->current_source.load();
    impl_->seek.position_ms = position_ms;
  }
  impl_->Notify();
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::SetEqualizer(const float* gains_db,
                                             std::size_t count) {
  if (gains_db == nullptr || count == 0) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  impl_->equalizer.SetGains(gains_db, count);
  return NOPEMUSIC_OK;
}

nopemusic_status PlayerEngine::SetRepeatMode(int mode) {
  if (mode < 0 || mode > 3) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  std::lock_guard<std::mutex> lock(impl_->mutex);
  impl_->repeat.store(mode);
  {
    std::lock_guard<std::mutex> order_lock(impl_->order_mutex);
    if (!impl_->order.empty()) {
      const int anchor = impl_->order[impl_->cursor];
      std::vector<int> rebuilt;
      for (int i = 0; i < static_cast<int>(impl_->queue.size()); ++i) {
        rebuilt.push_back(i);
      }
      if (mode == static_cast<int>(Impl::RepeatModeValue::kShuffle)) {
        std::vector<int> rest;
        for (int value : rebuilt) {
          if (value != anchor) {
            rest.push_back(value);
          }
        }
        std::shuffle(rest.begin(), rest.end(), ShuffleEngine());
        rebuilt.clear();
        rebuilt.push_back(anchor);
        rebuilt.insert(rebuilt.end(), rest.begin(), rest.end());
        impl_->cursor = 0;
      } else {
        impl_->cursor = static_cast<std::size_t>(anchor);
      }
      impl_->order = std::move(rebuilt);
      impl_->current_source.store(anchor);
      impl_->history.clear();
    }
  }
  return NOPEMUSIC_OK;
}

int PlayerEngine::repeat_mode() const { return impl_->repeat.load(); }

nopemusic_status PlayerEngine::SetVolume(int volume) {
  if (volume < 0 || volume > 100) {
    return NOPEMUSIC_ERROR_INVALID_ARGUMENT;
  }
  impl_->volume.store(volume);
  return NOPEMUSIC_OK;
}

int PlayerEngine::volume() const { return impl_->volume.load(); }

nopemusic_status PlayerEngine::SetMuted(bool muted) {
  impl_->muted.store(muted);
  return NOPEMUSIC_OK;
}

bool PlayerEngine::muted() const { return impl_->muted.load(); }

nopemusic_status PlayerEngine::SetOutputDevice(const char* device_id_utf8) {
  std::lock_guard<std::mutex> lock(impl_->mutex);
  {
    std::lock_guard<std::mutex> out(impl_->output_mutex);
    impl_->device_id = device_id_utf8 != nullptr ? device_id_utf8 : "";
  }

  if (!impl_->producer_running.load()) {
    // Idle: drop the current output so the next Play opens the new device with
    // its own format hint instead of reusing the old endpoint.
    std::lock_guard<std::mutex> out(impl_->output_mutex);
    if (impl_->output) {
      impl_->output->Close();
      impl_->output.reset();
    }
    impl_->output_ready = false;
    return NOPEMUSIC_OK;
  }

  impl_->device_change.store(true);
  impl_->Notify();
  return NOPEMUSIC_OK;
}

std::string PlayerEngine::output_device() const {
  std::lock_guard<std::mutex> lock(impl_->output_mutex);
  return impl_->device_id;
}

std::int64_t PlayerEngine::PositionMs() const { return impl_->PositionMs(); }

std::int64_t PlayerEngine::DurationMs() const {
  return impl_->duration_ms.load();
}

bool PlayerEngine::finished() const { return impl_->finished.load(); }

bool PlayerEngine::using_device() const { return impl_->using_device.load(); }

std::uint64_t PlayerEngine::underrun_count() const {
  std::lock_guard<std::mutex> lock(impl_->output_mutex);
  return impl_->output ? impl_->output->underrun_count() : 0;
}

void PlayerEngine::SetEventSink(EventSink sink) {
  impl_->events.SetSink(std::move(sink));
}

}  // namespace nope::music
