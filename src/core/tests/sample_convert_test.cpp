#include <cstdint>

#include "audio/sample_convert.h"
#include "test_support.h"

NOPE_TEST(clamps_positive_overflow) {
  NOPE_CHECK_EQ(nope::music::FloatToInt16(2.0f), std::int16_t{32767});
}

NOPE_TEST(clamps_negative_overflow) {
  NOPE_CHECK_EQ(nope::music::FloatToInt16(-2.0f), std::int16_t{-32767});
}

NOPE_TEST(preserves_bounds_and_zero) {
  NOPE_CHECK_EQ(nope::music::FloatToInt16(0.0f), std::int16_t{0});
  NOPE_CHECK_EQ(nope::music::FloatToInt16(1.0f), std::int16_t{32767});
  NOPE_CHECK_EQ(nope::music::FloatToInt16(-1.0f), std::int16_t{-32767});
}

NOPE_TEST(int24_clamps_and_preserves_bounds) {
  NOPE_CHECK_EQ(nope::music::FloatToInt24(0.0f), std::int32_t{0});
  NOPE_CHECK_EQ(nope::music::FloatToInt24(1.0f), std::int32_t{8388607});
  NOPE_CHECK_EQ(nope::music::FloatToInt24(-1.0f), std::int32_t{-8388607});
  NOPE_CHECK_EQ(nope::music::FloatToInt24(2.0f), std::int32_t{8388607});
}

NOPE_TEST(int32_clamps_and_preserves_bounds) {
  NOPE_CHECK_EQ(nope::music::FloatToInt32(0.0f), std::int32_t{0});
  NOPE_CHECK_EQ(nope::music::FloatToInt32(1.0f), std::int32_t{2147483647});
  NOPE_CHECK_EQ(nope::music::FloatToInt32(-1.0f), std::int32_t{-2147483647});
  NOPE_CHECK_EQ(nope::music::FloatToInt32(-2.0f), std::int32_t{-2147483647});
}

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "sample_convert_test");
}
