#ifndef AUDIOMIX_TESTS_TEST_HARNESS_H_
#define AUDIOMIX_TESTS_TEST_HARNESS_H_

#include <cmath>
#include <cstdlib>
#include <iostream>

namespace test_harness {

inline int& Failures() {
  static int value = 0;
  return value;
}

template <typename A, typename B>
void ExpectEq(const A& actual, const B& expected, const char* file, int line) {
  if (!(actual == expected)) {
    ++Failures();
    std::cerr << file << ':' << line << " expected equality\n";
  }
}

inline void ExpectTrue(bool value, const char* file, int line) {
  if (!value) {
    ++Failures();
    std::cerr << file << ':' << line << " expected true\n";
  }
}

inline void ExpectNear(double actual, double expected, double tolerance,
                       const char* file, int line) {
  if (!(std::fabs(actual - expected) <= tolerance)) {
    ++Failures();
    std::cerr << file << ':' << line << " values differ\n";
  }
}

}  // namespace test_harness

#define EXPECT_EQ(expected, actual) \
  test_harness::ExpectEq((actual), (expected), __FILE__, __LINE__)
#define EXPECT_TRUE(value) \
  test_harness::ExpectTrue((value), __FILE__, __LINE__)
#define EXPECT_FALSE(value) EXPECT_TRUE(!(value))
#define EXPECT_NEAR(expected, actual, tolerance) \
  test_harness::ExpectNear((actual), (expected), (tolerance), __FILE__, __LINE__)
#define EXPECT_ALL_EQ(container, expected) do { \
  for (size_t test_i = 0; test_i < (container).size(); ++test_i) \
    EXPECT_EQ((expected), (container)[test_i]); \
} while (0)
#define TEST_MAIN() \
  int main() { RunTests(); return test_harness::Failures() == 0 ? 0 : 1; }

#endif  // AUDIOMIX_TESTS_TEST_HARNESS_H_
