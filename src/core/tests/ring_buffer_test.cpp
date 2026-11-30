#include <algorithm>
#include <atomic>
#include <thread>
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

NOPE_TEST(concurrent_producer_consumer_keeps_order) {
  constexpr int kFrames = 20000;
  nope::music::RingBuffer buffer(64, 1);
  std::atomic<bool> failed{false};
  std::atomic<int> received{0};

  std::thread consumer([&]() {
    std::vector<float> chunk(17);
    while (received.load() < kFrames && !failed.load()) {
      const int remaining = kFrames - received.load();
      const std::size_t want =
          static_cast<std::size_t>(remaining) < chunk.size()
              ? static_cast<std::size_t>(remaining)
              : chunk.size();
      const std::size_t got = buffer.Read(chunk.data(), want);
      for (std::size_t i = 0; i < got; ++i) {
        const int expected = received.load() + static_cast<int>(i);
        if (chunk[i] != static_cast<float>(expected)) {
          failed.store(true);
          break;
        }
      }
      received.fetch_add(static_cast<int>(got));
      if (got == 0) {
        std::this_thread::yield();
      }
    }
  });

  std::thread producer([&]() {
    int written = 0;
    std::vector<float> chunk(13);
    while (written < kFrames && !failed.load()) {
      const int remaining = kFrames - written;
      const std::size_t want =
          static_cast<std::size_t>(remaining) < chunk.size()
              ? static_cast<std::size_t>(remaining)
              : chunk.size();
      for (std::size_t i = 0; i < want; ++i) {
        chunk[i] = static_cast<float>(written + static_cast<int>(i));
      }
      written += static_cast<int>(buffer.Write(chunk.data(), want));
      if (written < kFrames) {
        std::this_thread::yield();
      }
    }
  });

  producer.join();
  consumer.join();

  NOPE_CHECK(!failed.load());
  NOPE_CHECK_EQ(received.load(), kFrames);
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "ring_buffer_test");
}
