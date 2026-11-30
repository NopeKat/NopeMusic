#include "playback_state.h"

namespace nope::music {

PlaybackState PlaybackStateMachine::State() const {
  return state_;
}

bool PlaybackStateMachine::CanPlay() const {
  return state_ != PlaybackState::Playing;
}

bool PlaybackStateMachine::CanPause() const {
  return state_ == PlaybackState::Playing;
}

bool PlaybackStateMachine::CanStop() const {
  return state_ != PlaybackState::Stopped;
}

bool PlaybackStateMachine::Play() {
  if (!CanPlay()) {
    return false;
  }
  state_ = PlaybackState::Playing;
  return true;
}

bool PlaybackStateMachine::Pause() {
  if (!CanPause()) {
    return false;
  }
  state_ = PlaybackState::Paused;
  return true;
}

bool PlaybackStateMachine::Stop() {
  if (!CanStop()) {
    return false;
  }
  state_ = PlaybackState::Stopped;
  return true;
}

void PlaybackStateMachine::Reset() {
  state_ = PlaybackState::Stopped;
}

}  // namespace nope::music
