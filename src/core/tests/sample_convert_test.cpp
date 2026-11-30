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

int main(int argc, char** argv) {
  NOPE_RUN(argc, argv, "sample_convert_test");
}
