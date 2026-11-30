#include "audio/null_output.h"

namespace nope::music {

bool NullOutput::Open(const OutputFormat& format) {
  format_ = format;
  open_.store(true);
  return true;
}

void NullOutput::Close() {
  started_.store(false);
  open_.store(false);
}

bool NullOutput::Start() {
  started_.store(true);
  return true;
}

void NullOutput::Stop() {
  started_.store(false);
}

std::size_t NullOutput::Write(const float* interleaved,
                             std::size_t frame_count) {
  if (interleaved == nullptr || !started_.load()) {
    return 0;
  }
  frames_played_.fetch_add(frame_count);
  return frame_count;
}

}  // namespace nope::music
