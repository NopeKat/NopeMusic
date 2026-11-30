#include "audio/ring_buffer.h"

#include <algorithm>
#include <cstring>

namespace nope::music {

RingBuffer::RingBuffer(std::size_t capacity_frames, int channel_count)
    : capacity_frames_(capacity_frames == 0 ? 1 : capacity_frames),
      channel_count_(channel_count <= 0 ? 1 : channel_count),
      samples_(capacity_frames_ * static_cast<std::size_t>(channel_count_), 0.0f),
      read_frame_(0),
      write_frame_(0),
      short_reads_(0),
      short_writes_(0) {}

std::size_t RingBuffer::Write(const float* interleaved,
                              std::size_t frame_count) {
  if (interleaved == nullptr || frame_count == 0) {
    return 0;
  }

  const std::uint64_t write = write_frame_.load(std::memory_order_relaxed);
  const std::uint64_t read = read_frame_.load(std::memory_order_acquire);
  const std::size_t used = static_cast<std::size_t>(write - read);
  const std::size_t free_frames = capacity_frames_ - used;
  const std::size_t take = std::min(frame_count, free_frames);

  if (take > 0) {
    CopyIn(static_cast<std::size_t>(write), interleaved, take);
    write_frame_.store(write + take, std::memory_order_release);
  }
  if (take < frame_count) {
    short_writes_.fetch_add(1, std::memory_order_relaxed);
  }
  return take;
}

std::size_t RingBuffer::Read(float* interleaved, std::size_t frame_count) {
  if (interleaved == nullptr || frame_count == 0) {
    return 0;
  }

  const std::uint64_t read = read_frame_.load(std::memory_order_relaxed);
  const std::uint64_t write = write_frame_.load(std::memory_order_acquire);
  const std::size_t available = static_cast<std::size_t>(write - read);
  const std::size_t take = std::min(frame_count, available);

  if (take > 0) {
    CopyOut(static_cast<std::size_t>(read), interleaved, take);
    read_frame_.store(read + take, std::memory_order_release);
  }
  if (take < frame_count) {
    short_reads_.fetch_add(1, std::memory_order_relaxed);
  }
  return take;
}

std::size_t RingBuffer::AvailableToRead() const {
  const std::uint64_t read = read_frame_.load(std::memory_order_relaxed);
  const std::uint64_t write = write_frame_.load(std::memory_order_acquire);
  return static_cast<std::size_t>(write - read);
}

std::size_t RingBuffer::AvailableToWrite() const {
  return capacity_frames_ - AvailableToRead();
}

void RingBuffer::Clear() {
  read_frame_.store(0, std::memory_order_relaxed);
  write_frame_.store(0, std::memory_order_relaxed);
}

void RingBuffer::CopyIn(std::size_t frame_index, const float* source,
                        std::size_t frames) {
  const std::size_t channels = static_cast<std::size_t>(channel_count_);
  const std::size_t first_slot = Slot(frame_index);
  const std::size_t first_frames =
      std::min(frames, capacity_frames_ - frame_index % capacity_frames_);
  std::memcpy(samples_.data() + first_slot, source,
              first_frames * channels * sizeof(float));
  if (first_frames < frames) {
    std::memcpy(samples_.data(), source + first_frames * channels,
                (frames - first_frames) * channels * sizeof(float));
  }
}

void RingBuffer::CopyOut(std::size_t frame_index, float* destination,
                         std::size_t frames) {
  const std::size_t channels = static_cast<std::size_t>(channel_count_);
  const std::size_t first_slot = Slot(frame_index);
  const std::size_t first_frames =
      std::min(frames, capacity_frames_ - frame_index % capacity_frames_);
  std::memcpy(destination, samples_.data() + first_slot,
              first_frames * channels * sizeof(float));
  if (first_frames < frames) {
    std::memcpy(destination + first_frames * channels, samples_.data(),
                (frames - first_frames) * channels * sizeof(float));
  }
}

}  // namespace nope::music
