#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace nope::music {

// Single-producer single-consumer ring buffer holding interleaved float PCM.
// Frames are never cleared implicitly; callers decide whether a new track keeps
// the buffered audio (gapless) or clears it.
class RingBuffer {
 public:
  RingBuffer(std::size_t capacity_frames, int channel_count);

  RingBuffer(const RingBuffer&) = delete;
  RingBuffer& operator=(const RingBuffer&) = delete;

  // Copies whole frames. Returns the number of frames actually written.
  std::size_t Write(const float* interleaved, std::size_t frame_count);

  // Copies whole frames. Returns the number of frames actually read.
  std::size_t Read(float* interleaved, std::size_t frame_count);

  std::size_t AvailableToRead() const;
  std::size_t AvailableToWrite() const;

  std::size_t capacity_frames() const { return capacity_frames_; }
  int channel_count() const { return channel_count_; }

  // Only safe when no reader or writer is active.
  void Clear();

  std::uint64_t short_read_count() const { return short_reads_.load(); }
  std::uint64_t short_write_count() const { return short_writes_.load(); }

 private:
  std::size_t Slot(std::size_t frame_index) const {
    return (frame_index % capacity_frames_) * static_cast<std::size_t>(channel_count_);
  }

  void CopyIn(std::size_t frame_index, const float* source, std::size_t frames);
  void CopyOut(std::size_t frame_index, float* destination, std::size_t frames);

  std::size_t capacity_frames_;
  int channel_count_;
  std::vector<float> samples_;
  std::atomic<std::uint64_t> read_frame_;
  std::atomic<std::uint64_t> write_frame_;
  std::atomic<std::uint64_t> short_reads_;
  std::atomic<std::uint64_t> short_writes_;
};

}  // namespace nope::music
