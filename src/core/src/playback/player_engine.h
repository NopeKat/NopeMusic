#pragma once

#include <memory>

#include "status.h"

namespace nope::music {

// Owns the playback resources behind a player handle: the decoded source, the
// platform output and the thread feeding it. State transitions stay in
// PlaybackStateMachine; this class only starts and stops audio.
class PlayerEngine {
 public:
  PlayerEngine();
  ~PlayerEngine();

  PlayerEngine(const PlayerEngine&) = delete;
  PlayerEngine& operator=(const PlayerEngine&) = delete;

  bool has_source() const;

  nope_music_status SetSource(const char* path_utf8);
  nope_music_status Play();
  nope_music_status Pause();
  nope_music_status Stop();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace nope::music
