#pragma once

#include <cstdint>

namespace nope::music {

// Converts a normalized float sample to signed 24-bit PCM with clamping.
// The result carries the 24-bit value in the low three bytes.
inline std::int32_t FloatToInt24(float value) {
  if (value > 1.0f) {
    value = 1.0f;
  } else if (value < -1.0f) {
    value = -1.0f;
  }
  const float scaled = value * 8388607.0f;
  return static_cast<std::int32_t>(scaled >= 0.0f ? scaled + 0.5f
                                                  : scaled - 0.5f);
}

// Converts a normalized float sample to signed 32-bit PCM with clamping.
inline std::int32_t FloatToInt32(float value) {
  if (value > 1.0f) {
    value = 1.0f;
  } else if (value < -1.0f) {
    value = -1.0f;
  }
  const double scaled = static_cast<double>(value) * 2147483647.0;
  return static_cast<std::int32_t>(scaled >= 0.0 ? scaled + 0.5 : scaled - 0.5);
}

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
