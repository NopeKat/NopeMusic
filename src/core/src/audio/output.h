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

  // Returns the number of frames accepted.
  virtual std::size_t Write(const float* interleaved, std::size_t frame_count) = 0;

  virtual OutputFormat format() const = 0;
  virtual std::uint64_t frames_played() const = 0;
  virtual std::uint64_t underrun_count() const = 0;
};

}  // namespace nope::music
