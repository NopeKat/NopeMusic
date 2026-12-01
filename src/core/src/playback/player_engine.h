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

  nopemusic_status SetSource(const char* path_utf8);
  nopemusic_status SetQueue(const char* const* paths, std::size_t count);
  nopemusic_status AppendToQueue(const char* const* paths, std::size_t count);
  nopemusic_status InsertNext(const char* const* paths, std::size_t count);
  nopemusic_status ClearQueue();

  nopemusic_status Play();
  nopemusic_status Pause();
  nopemusic_status Stop();
  nopemusic_status Next();
  nopemusic_status Previous();
  nopemusic_status Seek(std::int64_t position_ms);

  nopemusic_status SetEqualizer(const float* gains_db, std::size_t count);

  nopemusic_status SetRepeatMode(int mode);
  int repeat_mode() const;
  nopemusic_status SetVolume(int volume);
  int volume() const;
  nopemusic_status SetMuted(bool muted);
  bool muted() const;

  // Pins the render endpoint by its platform id; an empty string follows the
  // system default again. Takes effect immediately: the output is reopened and
  // playback resumes at the current position.
  nopemusic_status SetOutputDevice(const char* device_id_utf8);
  std::string output_device() const;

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
