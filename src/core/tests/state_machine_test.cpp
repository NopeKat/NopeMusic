#include "playback/playback_state.h"

#include "test_support.h"

using nope::music::PlaybackState;
using nope::music::PlaybackStateMachine;

int main() {
  PlaybackStateMachine machine;
  NOPE_CHECK(machine.State() == PlaybackState::Stopped);

  NOPE_CHECK(machine.CanPlay());
  NOPE_CHECK(machine.Play());
  NOPE_CHECK(machine.State() == PlaybackState::Playing);

  NOPE_CHECK(!machine.CanPlay());
  NOPE_CHECK(!machine.Play());
  NOPE_CHECK(machine.State() == PlaybackState::Playing);

  NOPE_CHECK(machine.CanPause());
  NOPE_CHECK(machine.Pause());
  NOPE_CHECK(machine.State() == PlaybackState::Paused);

  NOPE_CHECK(!machine.CanPause());
  NOPE_CHECK(!machine.Pause());

  NOPE_CHECK(machine.Play());
  NOPE_CHECK(machine.State() == PlaybackState::Playing);

  NOPE_CHECK(machine.CanStop());
  NOPE_CHECK(machine.Stop());
  NOPE_CHECK(machine.State() == PlaybackState::Stopped);

  NOPE_CHECK(!machine.CanStop());
  NOPE_CHECK(!machine.Stop());

  machine.Reset();
  NOPE_CHECK(machine.State() == PlaybackState::Stopped);

  return report_test("state_machine_test");
}
