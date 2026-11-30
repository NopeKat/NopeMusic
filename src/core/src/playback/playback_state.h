#pragma once

namespace nope::music {

enum class PlaybackState {
  Stopped,
  Playing,
  Paused
};

class PlaybackStateMachine {
 public:
  PlaybackState State() const;
  bool CanPlay() const;
  bool CanPause() const;
  bool CanStop() const;

  bool Play();
  bool Pause();
  bool Stop();

  void Reset();

 private:
  PlaybackState state_ = PlaybackState::Stopped;
};

}  // namespace nope::music
