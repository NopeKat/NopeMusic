#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "audio/output.h"
#include "status.h"

namespace nope::music {

class AudioOutput;

// Creates an opened output for the device format hinted by the engine. Tests
// inject a fake; the default factory tries WASAPI and falls back to NullOutput.
using OutputFactory = std::function<std::unique_ptr<AudioOutput>(
    const OutputFormat& format)>;

enum class PlayerEvent {
  kTrackChanged = 0,
  kQueueFinished = 1,
  kDeviceLost = 2,
  kDeviceReopened = 3,
  kError = 4
};

using EventSink = std::function<void(int type, const std::string& message)>;

// Owns the playback resources behind a player handle: the queue and order, the
// platform output, the producer thread and the event dispatcher. State
// transitions stay in PlaybackStateMachine; this class only moves audio.
class PlayerEngine {
 public:
  PlayerEngine();
  explicit PlayerEngine(OutputFactory factory);
  ~PlayerEngine();

  PlayerEngine(const PlayerEngine&) = delete;
  PlayerEngine& operator=(const PlayerEngine&) = delete;

  bool has_source() const;

  nope_music_status SetSource(const char* path_utf8);
  nope_music_status SetQueue(const char* const* paths, std::size_t count);
  nope_music_status ClearQueue();

  nope_music_status Play();
  nope_music_status Pause();
  nope_music_status Stop();
  nope_music_status Next();
  nope_music_status Previous();
  nope_music_status Seek(std::int64_t position_ms);

  nope_music_status SetRepeatMode(int mode);
  int repeat_mode() const;
  nope_music_status SetVolume(int volume);
  int volume() const;
  nope_music_status SetMuted(bool muted);
  bool muted() const;

  std::int64_t PositionMs() const;
  std::int64_t DurationMs() const;

  // True when the queue reached its end and audio stopped on its own.
  bool finished() const;
  bool using_device() const;
  std::uint64_t underrun_count() const;

  void SetEventSink(EventSink sink);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nope::music
