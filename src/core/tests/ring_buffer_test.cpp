#include <vector>

#include "audio/ring_buffer.h"
#include "test_support.h"

NOPE_TEST(writes_and_reads_in_order) {
  nope::music::RingBuffer buffer(8, 2);
  const std::vector<float> input = {0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
  NOPE_CHECK_EQ(buffer.Write(input.data(), 3), std::size_t{3});
  NOPE_CHECK_EQ(buffer.AvailableToRead(), std::size_t{3});

  std::vector<float> output(6, -1.0f);
  NOPE_CHECK_EQ(buffer.Read(output.data(), 3), std::size_t{3});
  NOPE_CHECK_EQ(output, input);
  NOPE_CHECK_EQ(buffer.AvailableToRead(), std::size_t{0});
}

NOPE_TEST(wraps_around_capacity) {
  nope::music::RingBuffer buffer(4, 1);
  const std::vector<float> first = {1.0f, 2.0f, 3.0f};
  NOPE_CHECK_EQ(buffer.Write(first.data(), 3), std::size_t{3});

  std::vector<float> sink(3);
  NOPE_CHECK_EQ(buffer.Read(sink.data(), 3), std::size_t{3});

  const std::vector<float> second = {4.0f, 5.0f, 6.0f, 7.0f};
  NOPE_CHECK_EQ(buffer.Write(second.data(), 4), std::size_t{4});

  std::vector<float> output(4, -1.0f);
  NOPE_CHECK_EQ(buffer.Read(output.data(), 4), std::size_t{4});
  NOPE_CHECK_EQ(output, second);
}

NOPE_TEST(short_write_when_full) {
  nope::music::RingBuffer buffer(2, 1);
  const std::vector<float> input = {1.0f, 2.0f, 3.0f};
  NOPE_CHECK_EQ(buffer.Write(input.data(), 3), std::size_t{2});
  NOPE_CHECK_EQ(buffer.short_write_count(), 1u);
  NOPE_CHECK_EQ(buffer.AvailableToWrite(), std::size_t{0});
}

NOPE_TEST(short_read_when_empty) {
  nope::music::RingBuffer buffer(4, 1);
  const std::vector<float> input = {1.0f};
  NOPE_CHECK_EQ(buffer.Write(input.data(), 1), std::size_t{1});

  std::vector<float> output(2, 0.0f);
  NOPE_CHECK_EQ(buffer.Read(output.data(), 2), std::size_t{1});
  NOPE_CHECK_EQ(buffer.short_read_count(), 1u);
  NOPE_CHECK_EQ(output[0], 1.0f);
}

NOPE_TEST(keeps_frames_across_appends) {
  nope::music::RingBuffer buffer(8, 2);
  const std::vector<float> track_a = {0.1f, 0.2f, 0.3f, 0.4f};
  const std::vector<float> track_b = {0.5f, 0.6f, 0.7f, 0.8f};

  NOPE_CHECK_EQ(buffer.Write(track_a.data(), 2), std::size_t{2});
  NOPE_CHECK_EQ(buffer.Write(track_b.data(), 2), std::size_t{2});

  std::vector<float> output(8, 0.0f);
  NOPE_CHECK_EQ(buffer.Read(output.data(), 4), std::size_t{4});
  const std::vector<float> expected = {0.1f, 0.2f, 0.3f, 0.4f,
                                       0.5f, 0.6f, 0.7f, 0.8f};
  NOPE_CHECK_EQ(output, expected);
}

NOPE_TEST(clear_resets_usage) {
  nope::music::RingBuffer buffer(4, 2);
  const std::vector<float> input = {1.0f, 2.0f, 3.0f, 4.0f};
  NOPE_CHECK_EQ(buffer.Write(input.data(), 2), std::size_t{2});
  buffer.Clear();
  NOPE_CHECK_EQ(buffer.AvailableToRead(), std::size_t{0});
  NOPE_CHECK_EQ(buffer.AvailableToWrite(), std::size_t{4});
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "ring_buffer_test");
}
