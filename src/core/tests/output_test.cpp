#include <vector>

#include "audio/null_output.h"
#include "test_support.h"

NOPE_TEST(open_keeps_requested_format) {
  nope::music::NullOutput output;
  NOPE_CHECK(output.Open({48000, 2}));
  NOPE_CHECK_EQ(output.format().sample_rate, 48000);
  NOPE_CHECK_EQ(output.format().channel_count, 2);
}

NOPE_TEST(counts_frames_after_start) {
  nope::music::NullOutput output;
  NOPE_CHECK(output.Open({44100, 2}));
  NOPE_CHECK(output.Start());

  const std::vector<float> frames(8, 0.25f);
  NOPE_CHECK_EQ(output.Write(frames.data(), 4), std::size_t{4});
  NOPE_CHECK_EQ(output.frames_played(), 4u);
  NOPE_CHECK_EQ(output.underrun_count(), 0u);
}

NOPE_TEST(ignores_writes_before_start) {
  nope::music::NullOutput output;
  NOPE_CHECK(output.Open({44100, 2}));
  const std::vector<float> frames(4, 0.0f);
  NOPE_CHECK_EQ(output.Write(frames.data(), 2), std::size_t{0});
  NOPE_CHECK_EQ(output.frames_played(), 0u);
}

NOPE_TEST(stop_halts_writes) {
  nope::music::NullOutput output;
  NOPE_CHECK(output.Open({44100, 2}));
  NOPE_CHECK(output.Start());
  const std::vector<float> frames(4, 0.0f);
  NOPE_CHECK_EQ(output.Write(frames.data(), 2), std::size_t{2});

  output.Stop();
  NOPE_CHECK_EQ(output.Write(frames.data(), 2), std::size_t{0});
  NOPE_CHECK_EQ(output.frames_played(), 2u);
}

NOPE_TEST(close_marks_output_closed) {
  nope::music::NullOutput output;
  NOPE_CHECK(output.Open({44100, 1}));
  output.Close();
  NOPE_CHECK(!output.is_open());
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "output_test");
}
