#pragma once

#include <cstdint>

namespace nope::music {

// Converts a normalized float sample to signed 16-bit PCM with clamping.
inline std::int16_t FloatToInt16(float value) {
  if (value > 1.0f) {
    value = 1.0f;
  } else if (value < -1.0f) {
    value = -1.0f;
  }
  const float scaled = value * 32767.0f;
  return static_cast<std::int16_t>(scaled >= 0.0f ? scaled + 0.5f
                                                  : scaled - 0.5f);
}

}  // namespace nope::music
