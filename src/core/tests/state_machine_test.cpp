#include "playback/playback_state.h"

#include "test_support.h"

using nope::music::PlaybackState;
using nope::music::PlaybackStateMachine;

namespace {

int StateCode(PlaybackState state) {
  switch (state) {
    case PlaybackState::Stopped:
      return 0;
    case PlaybackState::Playing:
      return 1;
    case PlaybackState::Paused:
      return 2;
    default:
      return -1;
  }
}

}  // namespace

NOPE_TEST(initial_state_is_stopped) {
  PlaybackStateMachine machine;
  NOPE_CHECK_EQ(StateCode(machine.State()), 0);
}

NOPE_TEST(play_and_pause_transitions) {
  PlaybackStateMachine machine;

  NOPE_CHECK(machine.CanPlay());
  NOPE_CHECK(machine.Play());
  NOPE_CHECK_EQ(StateCode(machine.State()), 1);

  NOPE_CHECK(machine.CanPause());
  NOPE_CHECK(machine.Pause());
  NOPE_CHECK_EQ(StateCode(machine.State()), 2);

  NOPE_CHECK(machine.Play());
  NOPE_CHECK_EQ(StateCode(machine.State()), 1);
}

NOPE_TEST(invalid_transitions_are_rejected) {
  PlaybackStateMachine machine;

  // Pausing from Stopped is invalid and must leave the state unchanged.
  NOPE_CHECK(!machine.CanPause());
  NOPE_CHECK(!machine.Pause());
  NOPE_CHECK_EQ(StateCode(machine.State()), 0);

  NOPE_CHECK(machine.Play());
  NOPE_CHECK(!machine.Play());
  NOPE_CHECK_EQ(StateCode(machine.State()), 1);

  NOPE_CHECK(machine.Pause());
  NOPE_CHECK(!machine.Pause());
  NOPE_CHECK_EQ(StateCode(machine.State()), 2);
}

NOPE_TEST(stop_and_reset) {
  PlaybackStateMachine machine;

  NOPE_CHECK(!machine.CanStop());
  NOPE_CHECK(machine.Play());
  NOPE_CHECK(machine.CanStop());
  NOPE_CHECK(machine.Stop());
  NOPE_CHECK_EQ(StateCode(machine.State()), 0);
  NOPE_CHECK(!machine.Stop());

  NOPE_CHECK(machine.Play());
  machine.Reset();
  NOPE_CHECK_EQ(StateCode(machine.State()), 0);
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "state_machine_test");
}
