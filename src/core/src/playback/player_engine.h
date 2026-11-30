#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

#include "audio/output.h"
#include "status.h"

namespace nope::music {

class AudioOutput;

// Creates an opened output for the device format hinted by the engine. Tests
// inject a fake; the default factory tries WASAPI and falls back to NullOutput.
using OutputFactory = std::function<std::unique_ptr<AudioOutput>(
    const OutputFormat& format)>;

// Owns the playback resources behind a player handle: the queue, the platform
// output and the thread that decodes and feeds it. State transitions stay in
// PlaybackStateMachine; this class only moves audio.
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

  // True when the queue reached its end and audio stopped on its own.
  bool finished() const;
  bool using_device() const;
  std::uint64_t underrun_count() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nope::music
