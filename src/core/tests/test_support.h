#pragma once

#include <cstdio>
#include <cstring>
#include <ostream>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace nope::test {

struct TestCase {
  const char* name;
  void (*func)();
};

inline std::vector<TestCase>& Registry() {
  static std::vector<TestCase> cases;
  return cases;
}

inline int failure_count = 0;

struct Registrar {
  Registrar(const char* name, void (*func)()) {
    Registry().push_back({name, func});
  }
};

template <typename T>
concept Streamable = requires(std::ostream& os, const T& value) {
  os << value;
};

inline std::string ToString(const char* value) {
  return value != nullptr ? std::string(value) : "<null>";
}

inline std::string ToString(char* value) {
  return value != nullptr ? std::string(value) : "<null>";
}

template <typename T>
std::string ToString(const T& value) {
  if constexpr (Streamable<T>) {
    std::ostringstream stream;
    stream << value;
    return stream.str();
  } else if constexpr (std::is_enum_v<T>) {
    return "enum(" + std::to_string(static_cast<long long>(value)) + ")";
  } else {
    return "<unprintable>";
  }
}

inline void Fail(const char* file, int line, const char* expression) {
  std::fprintf(stderr, "  FAIL %s:%d: %s\n", file, line, expression);
  ++failure_count;
}

template <typename A, typename B>
void FailEqual(const char* file, int line, const char* expected_expr,
               const char* actual_expr, const A& expected, const B& actual) {
  std::fprintf(stderr, "  FAIL %s:%d: %s == %s\n", file, line, expected_expr,
               actual_expr);
  std::fprintf(stderr, "        expected: %s\n", ToString(expected).c_str());
  std::fprintf(stderr, "        actual:   %s\n", ToString(actual).c_str());
  ++failure_count;
}

inline int Run(int argc, char** argv, const char* suite) {
  const char* filter = argc == 2 ? argv[1] : nullptr;
  int passed = 0;
  int ran = 0;

  for (const TestCase& test : Registry()) {
    if (filter != nullptr && std::strstr(test.name, filter) == nullptr) {
      continue;
    }
    const int before = failure_count;
    std::printf("RUN  %s::%s\n", suite, test.name);
    test.func();
    ++ran;
    if (failure_count == before) {
      ++passed;
      std::printf("PASS %s::%s\n", suite, test.name);
    } else {
      std::printf("FAIL %s::%s\n", suite, test.name);
    }
  }

  if (filter != nullptr && ran == 0) {
    std::fprintf(stderr, "no test matched filter '%s'\n", filter);
    return 1;
  }

  std::printf("%s: %d/%d passed\n", suite, passed, ran);
  return passed == ran ? 0 : 1;
}

}  // namespace nope::test

// Assertion macros. A failed assertion returns from the current void test case.
#define NOPE_CHECK(condition)                                                 \
  do {                                                                        \
    if (!(condition)) {                                                       \
      nope::test::Fail(__FILE__, __LINE__, #condition);                       \
      return;                                                                 \
    }                                                                         \
  } while (false)

#define NOPE_CHECK_EQ(expected, actual)                                       \
  do {                                                                        \
    const auto& expected_value = (expected);                                  \
    const auto& actual_value = (actual);                                      \
    if (!(expected_value == actual_value)) {                                  \
      nope::test::FailEqual(__FILE__, __LINE__, #expected, #actual,            \
                            expected_value, actual_value);                    \
      return;                                                                 \
    }                                                                         \
  } while (false)

// Defines a test case and registers it. Test functions must return void.
#define NOPE_TEST(name)                                                       \
  void name();                                                                \
  static nope::test::Registrar registrar_##name(#name, &name);                \
  void name()

// Call from main to run registered cases. Pass a short suite name.
// Optional argv[1] filters cases by name.
#define NOPE_RUN(argc, argv, suite_name) \
  return nope::test::Run(argc, argv, suite_name)
