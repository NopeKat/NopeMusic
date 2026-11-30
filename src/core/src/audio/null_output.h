#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "audio/output.h"

namespace nope::music {

// Headless output used on platforms without a backend and in tests. Frames are
// counted and discarded, so playback completes as fast as the caller writes.
class NullOutput final : public AudioOutput {
 public:
  bool Open(const OutputFormat& format) override;
  void Close() override;
  bool Start() override;
  void Stop() override;
  void Flush() override {}
  std::size_t Write(const float* interleaved, std::size_t frame_count) override;

  OutputFormat format() const override { return format_; }
  std::uint64_t frames_played() const override { return frames_played_.load(); }
  std::uint64_t underrun_count() const override { return 0; }
  bool device_lost() const override { return false; }
  bool is_device() const override { return false; }

  bool is_open() const { return open_.load(); }

 private:
  OutputFormat format_;
  std::atomic<bool> open_{false};
  std::atomic<bool> started_{false};
  std::atomic<std::uint64_t> frames_played_{0};
};

}  // namespace nope::music
