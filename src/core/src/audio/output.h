#pragma once

#include <cstddef>
#include <cstdint>

namespace nope::music {

struct OutputFormat {
  int sample_rate = 0;
  int channel_count = 0;
};

// Platform audio output. Implementations own their playback thread; Write()
// only buffers frames for that thread, so it never blocks on the device.
class AudioOutput {
 public:
  virtual ~AudioOutput() = default;

  // Opens the device using the given hint. The device may pick a different
  // format in shared mode; read format() afterwards.
  virtual bool Open(const OutputFormat& format) = 0;
  virtual void Close() = 0;

  virtual bool Start() = 0;
  virtual void Stop() = 0;

  // Drops audio queued in the device and the internal ring so playback can
  // continue from a new position. Restarts the device only when it was running.
  virtual void Flush() = 0;

  // Returns the number of frames accepted. Returns 0 when the device is not
  // running or has been invalidated.
  virtual std::size_t Write(const float* interleaved, std::size_t frame_count) = 0;

  virtual OutputFormat format() const = 0;
  virtual std::uint64_t frames_played() const = 0;
  virtual std::uint64_t underrun_count() const = 0;

  // True once the underlying device was lost (unplugged, format change).
  virtual bool device_lost() const = 0;
  // False for the headless fallback used in tests and on failed devices.
  virtual bool is_device() const = 0;
};

}  // namespace nope::music
