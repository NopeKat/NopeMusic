#pragma once

#include <cstdio>
#include <cstdlib>

#define NOPE_CHECK(condition)                                                  \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #condition); \
      std::abort();                                                            \
    }                                                                          \
  } while (false)

inline int report_test(const char* name) {
  std::printf("PASS %s\n", name);
  return 0;
}
