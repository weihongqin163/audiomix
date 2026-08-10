# Standalone Audio Mixer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Build a C++11 shared library for Linux and macOS that accepts queued 10 ms `int16_t` PCM blocks and produces caller-allocated, multi-target mix-minus outputs with an adapted WebRTC AGC2 limiter.

**Architecture:** A pure C ABI wraps a C++ `MixerCore`. Each named source owns a preallocated, mutex-protected ring queue; one mix thread locks a stable source snapshot, computes one exact `int64_t` total per 10 ms slice, subtracts each target before nonlinear processing, and advances independent target limiter state. WebRTC limiter math is ported from pinned revision `af93e40ed0e475e23b1daa7545b39200712f2a76` while removing all WebRTC, Abseil, logging, and build dependencies.

**Tech Stack:** C++11, C99-compatible public header, CMake/CTest, pthread-compatible C++ standard synchronization, GCC/Clang/AppleClang, ASan/UBSan/TSan.

---

## File Map

- `CMakeLists.txt`: shared-library, tests, examples, sanitizer, install, and package configuration.
- `cmake/audiomixConfig.cmake.in`: installed CMake package entry point.
- `include/audiomix/audiomix.h`: complete public C ABI and symbol visibility.
- `src/c_api.cc`: opaque handle definition, exception boundary, status strings, and exported forwarding functions.
- `src/mixer_core.h`, `src/mixer_core.cc`: configuration, source/target registries, lifecycle, validation, snapshot locking, mix transaction, and concurrency guard.
- `src/source_queue.h`, `src/source_queue.cc`: fixed-capacity 10 ms PCM ring buffer.
- `src/mix_engine.h`, `src/mix_engine.cc`: exact total-minus-self computation and limiter conversion for one 10 ms slice.
- `third_party/webrtc_limiter/agc2_common.h`: retained limiter constants only.
- `third_party/webrtc_limiter/gain_map_internal.h`: gain-map lookup helper adapted to STL containers.
- `third_party/webrtc_limiter/compute_interpolated_gain_curve.h`, `.cc`: exposes the exact pinned precomputed runtime x/m/q gain-curve tables without porting the upstream test-only generator dependencies.
- `third_party/webrtc_limiter/interpolated_gain_curve.h`, `.cc`: soft-knee lookup and interpolation.
- `third_party/webrtc_limiter/fixed_digital_level_estimator.h`, `.cc`: shared-channel peak envelope and attack/decay state.
- `third_party/webrtc_limiter/limiter.h`, `.cc`: 10 ms stateful limiter over interleaved float PCM.
- `tests/test_harness.h`: dependency-free assertion and test runner helpers.
- `tests/public_header_c_test.c`: proves the installed-style header compiles as C.
- `tests/source_queue_test.cc`: queue splitting, wrap, overflow, and underflow.
- `tests/webrtc_limiter_test.cc`: pinned limiter vectors and state behavior.
- `tests/webrtc_limiter_vectors.h`: numeric outputs generated once from the pinned upstream implementation.
- `tests/mixer_api_test.cc`: public API, mix-minus, duration, transaction, and lifecycle tests.
- `tests/mixer_concurrency_test.cc`: producer/mixer/add/remove synchronization tests.
- `tests/abi_smoke_test.c`: complete C lifecycle against the shared library.
- `tests/install_consumer/CMakeLists.txt`, `tests/install_consumer/main.c`: external installed-package consumer.
- `tests/install_smoke.cmake`: installs and runs the external consumer in a temporary prefix.
- `examples/mix_minus_example.c`: minimal production-style C example.
- `LICENSE.webrtc`: WebRTC BSD license text.
- `NOTICE`: exact upstream revision, source paths, and derived-file boundary.
- `README.md`: build, install, ABI, format, queue, and mix-minus usage.
- `.github/workflows/ci.yml`: Linux GCC/Clang and macOS AppleClang build/test matrix.

## Task 1: Shared-Library Skeleton and Public C ABI

**Files:**
- Create: `CMakeLists.txt`
- Create: `include/audiomix/audiomix.h`
- Create: `src/c_api.cc`
- Create: `tests/test_harness.h`
- Create: `tests/public_header_c_test.c`

- [ ] **Step 1: Write the C header compilation test**

```c
// tests/public_header_c_test.c
#include "audiomix/audiomix.h"

int main(void) {
  am_config_t config = {0};
  config.struct_size = sizeof(config);
  config.sample_rate_hz = 48000;
  config.channels = 2;
  config.max_buffer_duration_ms = 100;
  return AM_STATUS_OK == 0 && config.channels == 2 ? 0 : 1;
}
```

- [ ] **Step 2: Configure once and verify the missing header fails**

Run: `cmake -S . -B build -DAUDIOMIX_BUILD_TESTS=ON`

Expected: configuration or compilation fails because the public header and target do not exist.

- [ ] **Step 3: Add the exact public header**

```c
// include/audiomix/audiomix.h
#ifndef AUDIOMIX_AUDIOMIX_H_
#define AUDIOMIX_AUDIOMIX_H_

#include <stddef.h>
#include <stdint.h>

#if defined(__GNUC__) || defined(__clang__)
#define AM_API __attribute__((visibility("default")))
#else
#define AM_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct am_mixer am_mixer_t;

typedef enum am_status {
  AM_STATUS_OK = 0,
  AM_STATUS_OK_DROPPED_OLD_DATA = 1,
  AM_STATUS_INVALID_ARGUMENT = -1,
  AM_STATUS_UNSUPPORTED_FORMAT = -2,
  AM_STATUS_ALREADY_EXISTS = -3,
  AM_STATUS_SOURCE_NOT_FOUND = -4,
  AM_STATUS_INVALID_FRAME_SIZE = -5,
  AM_STATUS_INVALID_OUTPUT_SIZE = -6,
  AM_STATUS_DUPLICATE_OUTPUT_ID = -7,
  AM_STATUS_BUSY = -8,
  AM_STATUS_OUT_OF_MEMORY = -9,
  AM_STATUS_INTERNAL_ERROR = -10
} am_status_t;

typedef struct am_config {
  size_t struct_size;
  uint32_t sample_rate_hz;
  uint32_t channels;
  uint32_t max_buffer_duration_ms;
} am_config_t;

typedef struct am_mix_output {
  const char* target_source_id;
  int16_t* samples;
  size_t sample_count;
} am_mix_output_t;

AM_API am_status_t am_mixer_create(const am_config_t*, am_mixer_t**);
AM_API void am_mixer_destroy(am_mixer_t*);
AM_API am_status_t am_mixer_add_source(am_mixer_t*, const char*);
AM_API am_status_t am_mixer_push_frame(am_mixer_t*, const char*,
                                       const int16_t*, size_t);
AM_API am_status_t am_mixer_mix(am_mixer_t*, uint32_t,
                                am_mix_output_t*, size_t);
AM_API am_status_t am_mixer_remove_source(am_mixer_t*, const char*);
AM_API am_status_t am_mixer_required_samples(const am_mixer_t*, uint32_t,
                                             size_t*);
AM_API const char* am_status_string(am_status_t);

#ifdef __cplusplus
}
#endif
#endif
```

- [ ] **Step 4: Add the dependency-free C++ test harness**

```cpp
// tests/test_harness.h
#ifndef AUDIOMIX_TESTS_TEST_HARNESS_H_
#define AUDIOMIX_TESTS_TEST_HARNESS_H_
#include <cmath>
#include <cstdlib>
#include <iostream>

namespace test_harness {
inline int& Failures() { static int value = 0; return value; }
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
  if (std::fabs(actual - expected) > tolerance) {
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
#endif
```

Every C++ test file defines `void RunTests()` and ends with `TEST_MAIN()`.

- [ ] **Step 5: Add the initial exception-safe ABI translation unit**

Implement `am_status_string` for every enum value and temporary forwarding stubs returning `AM_STATUS_INTERNAL_ERROR`; define `struct am_mixer { void* implementation; };` only in `src/c_api.cc`. Do not expose C++ types in the header.

```cpp
extern "C" AM_API const char* am_status_string(am_status_t status) {
  switch (status) {
    case AM_STATUS_OK: return "ok";
    case AM_STATUS_OK_DROPPED_OLD_DATA: return "ok: dropped old data";
    case AM_STATUS_INVALID_ARGUMENT: return "invalid argument";
    case AM_STATUS_UNSUPPORTED_FORMAT: return "unsupported format";
    case AM_STATUS_ALREADY_EXISTS: return "already exists";
    case AM_STATUS_SOURCE_NOT_FOUND: return "source not found";
    case AM_STATUS_INVALID_FRAME_SIZE: return "invalid frame size";
    case AM_STATUS_INVALID_OUTPUT_SIZE: return "invalid output size";
    case AM_STATUS_DUPLICATE_OUTPUT_ID: return "duplicate output id";
    case AM_STATUS_BUSY: return "busy";
    case AM_STATUS_OUT_OF_MEMORY: return "out of memory";
    case AM_STATUS_INTERNAL_ERROR: return "internal error";
  }
  return "unknown status";
}
```

- [ ] **Step 6: Add the CMake shared target and C compilation test**

```cmake
cmake_minimum_required(VERSION 3.15)
project(audiomix VERSION 1.0.0 LANGUAGES C CXX)

option(AUDIOMIX_BUILD_TESTS "Build audiomix tests" ON)
set(CMAKE_CXX_STANDARD 11)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(audiomix SHARED src/c_api.cc)
target_include_directories(audiomix PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
  $<INSTALL_INTERFACE:include>)
set_target_properties(audiomix PROPERTIES
  CXX_VISIBILITY_PRESET hidden
  VISIBILITY_INLINES_HIDDEN YES
  VERSION ${PROJECT_VERSION}
  SOVERSION 1)

if(AUDIOMIX_BUILD_TESTS)
  enable_testing()
  function(audiomix_add_cpp_test name)
    add_executable(${name} tests/${name}.cc)
    target_link_libraries(${name} PRIVATE audiomix)
    target_include_directories(${name} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    add_test(NAME ${name} COMMAND ${name})
  endfunction()
  add_executable(public_header_c_test tests/public_header_c_test.c)
  target_link_libraries(public_header_c_test PRIVATE audiomix)
  add_test(NAME public_header_c_test COMMAND public_header_c_test)
endif()
```

- [ ] **Step 7: Build and run the header test**

Run: `cmake -S . -B build -DAUDIOMIX_BUILD_TESTS=ON && cmake --build build --parallel && ctest --test-dir build --output-on-failure`

Expected: `public_header_c_test` passes and the produced library is `.so` on Linux or `.dylib` on macOS.

- [ ] **Step 8: Commit the ABI skeleton**

```bash
git add CMakeLists.txt include/audiomix/audiomix.h src/c_api.cc tests
git commit -m "feat: add shared library C ABI skeleton"
```

## Task 2: Preallocated 10 ms Source Queue

**Files:**
- Create: `src/source_queue.h`
- Create: `src/source_queue.cc`
- Create: `tests/source_queue_test.cc`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write failing queue tests**

Use a four-sample block and three-block capacity. Assert that a two-block push is split correctly, `Peek(0)` and `Peek(1)` retain order, `Consume(1)` advances the head, and pushing three more blocks returns `true` for dropped data while retaining only the newest three blocks.

```cpp
audiomix::SourceQueue queue(4, 3);
const int16_t first[] = {1,1,1,1, 2,2,2,2};
EXPECT_FALSE(queue.Push(first, 8));
EXPECT_EQ(2u, queue.size_blocks());
EXPECT_EQ(1, queue.Peek(0)[0]);
queue.Consume(1);
const int16_t next[] = {3,3,3,3, 4,4,4,4, 5,5,5,5};
EXPECT_TRUE(queue.Push(next, 12));
EXPECT_EQ(3, queue.Peek(0)[0]);
EXPECT_EQ(5, queue.Peek(2)[0]);
```

Register the implementation and test with:

```cmake
target_sources(audiomix PRIVATE src/source_queue.cc)
audiomix_add_cpp_test(source_queue_test)
```

- [ ] **Step 2: Build the test and verify linker failure**

Run: `cmake --build build --target source_queue_test`

Expected: failure because `SourceQueue` is not implemented.

- [ ] **Step 3: Implement the fixed ring queue**

Define this focused interface:

```cpp
class SourceQueue {
 public:
  SourceQueue(size_t samples_per_block, size_t capacity_blocks);
  bool Push(const int16_t* samples, size_t sample_count);
  const int16_t* Peek(size_t block_offset) const;
  void Consume(size_t block_count);
  size_t size_blocks() const { return size_blocks_; }
 private:
  const size_t samples_per_block_;
  const size_t capacity_blocks_;
  std::vector<int16_t> storage_;
  size_t head_block_;
  size_t size_blocks_;
};
```

`Push` computes incoming block count, skips the oldest part of an oversized incoming batch, drops existing head blocks until the retained data fits, and copies into wrapped slots. It returns `true` when either existing or incoming old blocks were discarded. `Peek` returns null beyond `size_blocks_`; `Consume` clamps to the current size and never allocates.

- [ ] **Step 4: Add wrap, oversized batch, and empty tests**

```cpp
const int16_t oversized[] = {
  6,6,6,6, 7,7,7,7, 8,8,8,8, 9,9,9,9
};
EXPECT_TRUE(queue.Push(oversized, 16));
EXPECT_EQ(7, queue.Peek(0)[0]);
EXPECT_EQ(9, queue.Peek(2)[0]);
queue.Consume(99);
EXPECT_EQ(0u, queue.size_blocks());
EXPECT_TRUE(queue.Peek(0) == NULL);
```

- [ ] **Step 5: Run queue tests under normal and undefined-behavior builds**

Run: `cmake --build build --parallel && ctest --test-dir build -R source_queue --output-on-failure`

Expected: all source queue cases pass.

- [ ] **Step 6: Commit the queue**

```bash
git add CMakeLists.txt src/source_queue.* tests/source_queue_test.cc tests/test_harness.h
git commit -m "feat: add bounded PCM source queue"
```

## Task 3: WebRTC Limiter Gain Curve Port and Attribution

**Files:**
- Create: `third_party/webrtc_limiter/agc2_common.h`
- Create: `third_party/webrtc_limiter/gain_map_internal.h`
- Create: `third_party/webrtc_limiter/compute_interpolated_gain_curve.h`
- Create: `third_party/webrtc_limiter/compute_interpolated_gain_curve.cc`
- Create: `third_party/webrtc_limiter/interpolated_gain_curve.h`
- Create: `third_party/webrtc_limiter/interpolated_gain_curve.cc`
- Create: `LICENSE.webrtc`
- Create: `NOTICE`
- Create: `tests/webrtc_gain_curve_test.cc`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Record exact provenance before copying code**

Write `NOTICE` with revision `af93e40ed0e475e23b1daa7545b39200712f2a76`, the six adapted paths, the official repository URL, and a statement that WebRTC logging/check/view dependencies were removed. Copy the BSD license from that revision into `LICENSE.webrtc`; retain the upstream copyright header in every derived file.

- [ ] **Step 2: Write failing gain-curve behavior tests**

```cpp
audiomix::webrtc_limiter::InterpolatedGainCurve curve;
EXPECT_NEAR(1.0f, curve.LookUpGainToApply(1000.0f), 1e-6f);
float previous_output = 0.0f;
for (int level = 1000; level <= 65536; level += 257) {
  const float output = level * curve.LookUpGainToApply(level);
  EXPECT_TRUE(output >= previous_output);
  EXPECT_TRUE(output <= 32767.0f);
  previous_output = output;
}
EXPECT_TRUE(curve.LookUpGainToApply(65536.0f) < 0.5f);
```

Add the four gain-curve implementation files to `target_sources(audiomix PRIVATE ...)` and register `audiomix_add_cpp_test(webrtc_gain_curve_test)`.

- [ ] **Step 3: Verify the gain-curve test fails**

Run: `cmake --build build --target webrtc_gain_curve_test`

Expected: compile failure because the adapted gain curve does not exist.

- [ ] **Step 4: Port only required constants and gain-map code**

Keep the upstream FloatS16 limits, 10 ms duration, 20 subframes, 480 maximum samples per channel, and interpolation-point counts:

```cpp
static const float kMinFloatS16Value = -32768.0f;
static const float kMaxFloatS16Value = 32767.0f;
static const float kMaxAbsFloatS16Value = 32768.0f;
static const int kFrameDurationMs = 10;
static const int kSubFramesInFrame = 20;
static const int kMaximalNumberOfSamplesPerChannel = 480;
static const int kInterpolatedGainCurveKneePoints = 22;
static const int kInterpolatedGainCurveBeyondKneePoints = 10;
```

At the pinned revision, upstream `compute_interpolated_gain_curve` is a test-only coefficient regenerator that depends on `agc2_testing_common` and `limiter_db_gain_curve`, which are outside the six-file derived boundary recorded in `NOTICE`. Intentionally exclude those dependencies. Adapt `compute_interpolated_gain_curve` within that boundary to expose the exact pinned precomputed runtime x/m/q tables consumed by `InterpolatedGainCurve`, and adapt the runtime lookup into namespace `audiomix::webrtc_limiter`. Replace `rtc::ArrayView`, WebRTC checks, metrics, and data dumpers with `std::array`, bounds established by constructors, and return values. Preserve every table literal and the runtime lookup and interpolation operation order; do not retune the curve.

- [ ] **Step 5: Run gain-curve tests**

Run: `cmake --build build --parallel && ctest --test-dir build -R webrtc_gain_curve --output-on-failure`

Expected: low-level samples remain unity gain, the output curve is monotonic, and high levels remain below FloatS16 maximum.

- [ ] **Step 6: Commit the attributed gain curve**

```bash
git add CMakeLists.txt third_party/webrtc_limiter LICENSE.webrtc NOTICE tests/webrtc_gain_curve_test.cc
git commit -m "feat: port WebRTC limiter gain curve"
```

## Task 4: WebRTC Level Estimator and Stateful Limiter

**Files:**
- Create: `third_party/webrtc_limiter/fixed_digital_level_estimator.h`
- Create: `third_party/webrtc_limiter/fixed_digital_level_estimator.cc`
- Create: `third_party/webrtc_limiter/limiter.h`
- Create: `third_party/webrtc_limiter/limiter.cc`
- Create: `tests/webrtc_limiter_test.cc`
- Create: `tests/webrtc_limiter_vectors.h`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write failing limiter state tests**

For each supported samples-per-channel value `80, 160, 320, 480`, test silence, a sustained 32768-level float signal, state continuity across six frames, and reset. For stereo, feed left and right at a 2:1 ratio and assert the same applied gain within `1e-6`.

```cpp
Limiter limiter(480);
std::vector<float> frame(480);
for (int i = 0; i < 6; ++i) {
  std::fill(frame.begin(), frame.end(), 32768.0f);
  limiter.Process(&frame[0], 1);
}
for (size_t i = 0; i < frame.size(); ++i) {
  EXPECT_TRUE(frame[i] <= 32767.0f);
  EXPECT_TRUE(frame[i] > 0.9f * 32767.0f);
}
```

Add `fixed_digital_level_estimator.cc` and `limiter.cc` to the shared target and register `audiomix_add_cpp_test(webrtc_limiter_test)`.

- [ ] **Step 2: Verify the limiter test fails**

Run: `cmake --build build --target webrtc_limiter_test`

Expected: compile failure because `Limiter` and `FixedDigitalLevelEstimator` are absent.

- [ ] **Step 3: Port the fixed digital level estimator**

Expose an interleaved input method that computes one envelope over all channels while preserving the pinned instant-attack and decay constant:

```cpp
class FixedDigitalLevelEstimator {
 public:
  explicit FixedDigitalLevelEstimator(size_t samples_per_channel);
  std::array<float, kSubFramesInFrame> ComputeLevel(
      const float* interleaved, size_t channels);
  void Reset();
 private:
  size_t samples_per_channel_;
  size_t samples_per_subframe_;
  float filter_state_level_;
};
```

Use upstream `kDecayFilterConstant = 0.9971259f`, look one subframe ahead for rising envelopes, and share the maximum envelope across channels. Reject constructor values that are zero, above 480, or not exactly divisible into 20 subframes.

- [ ] **Step 4: Port the limiter interpolation loop**

```cpp
class Limiter {
 public:
  explicit Limiter(size_t samples_per_channel);
  void Process(float* interleaved, size_t channels);
  void Reset();
 private:
  InterpolatedGainCurve gain_curve_;
  FixedDigitalLevelEstimator level_estimator_;
  std::array<float, kSubFramesInFrame + 1> scaling_factors_;
  std::array<float, kMaximalNumberOfSamplesPerChannel>
      per_sample_scaling_factors_;
  float last_scaling_factor_;
  size_t samples_per_channel_;
};
```

Preserve upstream subframe gain lookup, interpolation from `last_scaling_factor_`, shared gain application to every channel, and final clamp to `[-32768, 32767]`. Remove only data dumping, histograms, WebRTC views, and runtime-check macros.

- [ ] **Step 5: Add pinned regression vectors**

Before editing namespaces or dependencies, compile the pinned limiter sources in a temporary reference target with only view/logging shims, and print outputs for: silence, constant 32768 input after six adaptation frames, a step from 1000 to 40000, and stereo 20000/10000. Store those exact printed arrays in `tests/webrtc_limiter_vectors.h`, including the revision in its comment. The permanent test feeds the same inputs to the adapted limiter and asserts absolute difference at most `1.0f`; the temporary generator and its shims are not added to the project build or commit.

- [ ] **Step 6: Run limiter tests**

Run: `cmake --build build --parallel && ctest --test-dir build -R webrtc_ --output-on-failure`

Expected: gain curve and limiter tests pass for all four rates and both channel counts.

- [ ] **Step 7: Commit the stateful limiter**

```bash
git add CMakeLists.txt third_party/webrtc_limiter tests/webrtc_limiter_test.cc NOTICE
git commit -m "feat: port WebRTC stateful limiter"
```

## Task 5: Mixer Creation, Format Queries, and Source Lifecycle

**Files:**
- Create: `src/mixer_core.h`
- Create: `src/mixer_core.cc`
- Create: `tests/mixer_api_test.cc`
- Modify: `src/c_api.cc`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write failing public lifecycle tests**

Cover all valid formats, invalid rate/channel/duration, `struct_size`, null output handle, required sample calculations, duplicate add, idempotent remove, empty IDs, and status strings.

```cpp
am_config_t config = {sizeof(am_config_t), 48000, 2, 100};
am_mixer_t* mixer = NULL;
EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
size_t samples = 0;
EXPECT_EQ(AM_STATUS_OK, am_mixer_required_samples(mixer, 40, &samples));
EXPECT_EQ(3840u, samples);
EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "A"));
EXPECT_EQ(AM_STATUS_ALREADY_EXISTS, am_mixer_add_source(mixer, "A"));
EXPECT_EQ(AM_STATUS_OK, am_mixer_remove_source(mixer, "A"));
EXPECT_EQ(AM_STATUS_OK, am_mixer_remove_source(mixer, "A"));
am_mixer_destroy(mixer);
```

Add `src/mixer_core.cc` to the shared target and register `audiomix_add_cpp_test(mixer_api_test)`.

- [ ] **Step 2: Run and confirm forwarding stubs fail assertions**

Run: `cmake --build build --target mixer_api_test && ctest --test-dir build -R mixer_api --output-on-failure`

Expected: assertions fail because the C API still returns internal errors.

- [ ] **Step 3: Define core state and validation**

```cpp
struct MixerConfig {
  size_t sample_rate_hz;
  size_t channels;
  size_t samples_10ms;
  size_t queue_capacity_blocks;
};

struct SourceState {
  SourceState(size_t samples, size_t capacity)
      : active(true), queue(samples, capacity) {}
  bool active;
  std::mutex mutex;
  SourceQueue queue;
};

class MixerCore {
 public:
  explicit MixerCore(const MixerConfig& config);
  am_status_t AddSource(const char* id);
  am_status_t RemoveSource(const char* id);
  am_status_t RequiredSamples(uint32_t duration_ms, size_t* out) const;
 private:
  MixerConfig config_;
  mutable std::mutex registry_mutex_;
  std::map<std::string, std::shared_ptr<SourceState> > sources_;
};
```

Use checked `size_t` multiplication for sample counts. Allocate complete queue storage before inserting a source. Remove under registry-then-source lock order, set `active = false`, and clear the queue by destruction. Task 7 extends the same operation to erase the target limiter once target state exists.

- [ ] **Step 4: Replace create/destroy/query/add/remove stubs**

Define the opaque object as owning `std::unique_ptr<MixerCore>`. Set `*out_mixer = NULL` before validation. Catch `std::bad_alloc` separately and map every other exception to `AM_STATUS_INTERNAL_ERROR`.

- [ ] **Step 5: Run lifecycle tests**

Run: `cmake --build build --parallel && ctest --test-dir build -R 'public_header|mixer_api' --output-on-failure`

Expected: all creation, query, add, remove, and destruction cases pass.

- [ ] **Step 6: Commit lifecycle behavior**

```bash
git add CMakeLists.txt src/c_api.cc src/mixer_core.* tests/mixer_api_test.cc
git commit -m "feat: add mixer configuration and source lifecycle"
```

## Task 6: Multi-block Push and Overflow Status

**Files:**
- Modify: `src/mixer_core.h`
- Modify: `src/mixer_core.cc`
- Modify: `src/c_api.cc`
- Modify: `tests/mixer_api_test.cc`

- [ ] **Step 1: Add failing PushFrame API tests**

Test missing source, null data, zero samples, non-10 ms size, a valid 40 ms batch, and a batch exceeding 100 ms capacity. Assert the two success statuses exactly.

```cpp
std::vector<int16_t> pcm(samples_10ms * 4, 100);
EXPECT_EQ(AM_STATUS_SOURCE_NOT_FOUND,
          am_mixer_push_frame(mixer, "missing", &pcm[0], pcm.size()));
EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "A"));
EXPECT_EQ(AM_STATUS_INVALID_FRAME_SIZE,
          am_mixer_push_frame(mixer, "A", &pcm[0], pcm.size() - 1));
EXPECT_EQ(AM_STATUS_OK,
          am_mixer_push_frame(mixer, "A", &pcm[0], pcm.size()));
```

- [ ] **Step 2: Verify the push stub fails**

Run: `cmake --build build --target mixer_api_test && ctest --test-dir build -R mixer_api --output-on-failure`

Expected: PushFrame assertions fail.

- [ ] **Step 3: Implement `MixerCore::PushFrame`**

Resolve a `shared_ptr<SourceState>` under the registry mutex, release the registry, lock the source, recheck `active`, validate the exact positive multiple of `samples_10ms`, then call `SourceQueue::Push`.

```cpp
return source->queue.Push(samples, sample_count)
    ? AM_STATUS_OK_DROPPED_OLD_DATA
    : AM_STATUS_OK;
```

No data is copied before all validation passes. A source removed between lookup and source-lock acquisition returns `AM_STATUS_SOURCE_NOT_FOUND`.

- [ ] **Step 4: Add oversized-current-batch status coverage**

Push 120 ms into a 100 ms queue and assert the warning. A later mix test will prove that the retained samples are the last 100 ms, not the first.

- [ ] **Step 5: Run queue and API tests**

Run: `cmake --build build --parallel && ctest --test-dir build -R 'source_queue|mixer_api' --output-on-failure`

Expected: all push validation and overflow status tests pass.

- [ ] **Step 6: Commit PushFrame**

```bash
git add src/c_api.cc src/mixer_core.* tests/mixer_api_test.cc
git commit -m "feat: add queued PCM push API"
```

## Task 7: Exact Multi-target Mix-Minus Engine

**Files:**
- Create: `src/mix_engine.h`
- Create: `src/mix_engine.cc`
- Modify: `src/mixer_core.h`
- Modify: `src/mixer_core.cc`
- Modify: `src/c_api.cc`
- Modify: `CMakeLists.txt`
- Modify: `tests/mixer_api_test.cc`

- [ ] **Step 1: Write failing A/B/C/D tests below the limiter knee**

Use constants small enough that limiter gain remains one. Push one 10 ms frame per source with values A=100, B=200, C=-50, D=25. Request targets A, B, and unknown E. Assert each sample equals 175, 75, and 275 respectively.

```cpp
am_mix_output_t outputs[] = {
  {"A", out_a.data(), out_a.size()},
  {"B", out_b.data(), out_b.size()},
  {"E", out_e.data(), out_e.size()}
};
EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, outputs, 3));
EXPECT_ALL_EQ(out_a, 175);
EXPECT_ALL_EQ(out_b, 75);
EXPECT_ALL_EQ(out_e, 275);
```

Add `src/mix_engine.cc` to the shared target. `mixer_api_test` is already registered by Task 5.

- [ ] **Step 2: Verify Mix is still failing**

Run: `cmake --build build --target mixer_api_test && ctest --test-dir build -R mixer_api --output-on-failure`

Expected: mix assertions fail because the exported function is a stub.

- [ ] **Step 3: Implement one-slice exact mixing**

Define a focused engine API:

```cpp
class MixEngine {
 public:
  MixEngine(size_t samples_per_channel, size_t channels);
  void ClearTotal();
  void AddToTotal(const int16_t* interleaved);
  void RenderTarget(const int16_t* self_or_null,
                    webrtc_limiter::Limiter* limiter,
                    int16_t* output);
 private:
  size_t channels_;
  size_t samples_10ms_;
  std::vector<int64_t> total_;
  std::vector<float> limiter_work_;
};
```

`RenderTarget` computes `total_[i] - self[i]` in `int64_t`, casts only that result to float, processes the float work buffer, rounds with `std::lrint`, and saturates to `int16_t`. The target frame pointer must be the same queue slot used by `AddToTotal`.

- [ ] **Step 4: Implement target state and one-mixer guard**

Add `std::map<std::string, std::unique_ptr<Limiter> > limiters_` and `std::atomic<bool> mix_in_progress_`. An RAII guard enters with `compare_exchange_strong(false, true)`; a competing call returns `AM_STATUS_BUSY`, and the guard always stores `false` on exit. Extend `RemoveSource` to erase the limiter map entry even when no source entry exists.

Before locking queues, validate every descriptor and create all missing target limiters. If allocation fails, erase only target states inserted by this call and return without consuming data.

- [ ] **Step 5: Implement registry and source snapshot processing**

Hold the registry mutex and use a non-allocating `AllSourceLock` RAII helper: its constructor walks the ordered source map and manually locks each `SourceState::mutex`; its destructor walks the same still-stable map in reverse and unlocks. Compute one 10 ms total, render every target, and call `Consume(1)` only after every output is complete. Unknown targets use a null self pointer. Empty source queues contribute zero and consume nothing.

- [ ] **Step 6: Run exact mix-minus tests**

Run: `cmake --build build --parallel && ctest --test-dir build -R mixer_api --output-on-failure`

Expected: A/B/E outputs match exact constants and a second mix produces silence because the source frames were consumed.

- [ ] **Step 7: Commit the mix-minus core**

```bash
git add CMakeLists.txt src/c_api.cc src/mix_engine.* src/mixer_core.* tests/mixer_api_test.cc
git commit -m "feat: add exact multi-target mix-minus"
```

## Task 8: Variable Duration, Snapshot Underflow, and Limiter Integration

**Files:**
- Modify: `src/mixer_core.cc`
- Modify: `src/mix_engine.cc`
- Modify: `tests/mixer_api_test.cc`

- [ ] **Step 1: Write the failing 40 ms uneven-source test**

Push A=20 ms at value 100, B=40 ms at 200, and C=10 ms at 50. Request A and B for 40 ms. Assert 10 ms slices:

```text
A output: 250, 200, 200, 200
B output: 150, 100,   0,   0
```

Run another 10 ms mix and assert silence, proving only real queued blocks were consumed.

- [ ] **Step 2: Run and confirm only the first slice is currently processed**

Run: `cmake --build build --target mixer_api_test && ctest --test-dir build -R mixer_api --output-on-failure`

Expected: the 40 ms slice assertions fail.

- [ ] **Step 3: Loop over fixed snapshot counts**

Compute `requested_blocks = duration_ms / 10` after checked duration validation. With all source locks held, record each queue's starting `size_blocks()` once. For slice `n`, use `Peek(n)` only when `n < starting_size`; write output at `samples + n * samples_10ms`. After all slices, consume `min(starting_size, requested_blocks)` from every source.

- [ ] **Step 4: Verify limiter processing per 10 ms slice**

Push high-level multi-source audio that exceeds int16 range and request 40 ms. Assert every output stays in range, no discontinuity exceeds the pinned limiter vector, and the limiter's state after one 40 ms call equals its state after four 10 ms calls for the same target and samples.

- [ ] **Step 5: Add exact self-cancellation regression**

Push only source A with alternating `32767/-32768` stereo samples. Request target A for every supported rate and assert every output sample is zero. This test must pass through the active limiter, not a special silence shortcut.

- [ ] **Step 6: Run all mixer and limiter tests**

Run: `cmake --build build --parallel && ctest --test-dir build -R 'mixer_api|webrtc_limiter' --output-on-failure`

Expected: duration, underflow, limiter continuity, and exact self-cancellation pass.

- [ ] **Step 7: Commit variable-duration mixing**

```bash
git add src/mixer_core.cc src/mix_engine.cc tests/mixer_api_test.cc
git commit -m "feat: support variable-duration mix snapshots"
```

## Task 9: Transactional Validation and Buffer Safety

**Files:**
- Modify: `src/mixer_core.h`
- Modify: `src/mixer_core.cc`
- Modify: `tests/mixer_api_test.cc`

- [ ] **Step 1: Add failing validation transaction tests**

For each failure, prefill output with `0x1234`, push recognizable input, call invalid `Mix`, assert the output is unchanged, then make a valid call and assert the original input appears. Cover zero/non-multiple duration, zero outputs, null output array, empty ID, null samples, wrong size, duplicate target ID, equal output pointers, partial overlap, and pointer-range overflow.

- [ ] **Step 2: Run and observe the first mutation or missing error**

Run: `cmake --build build --target mixer_api_test && ctest --test-dir build -R mixer_api --output-on-failure`

Expected: one or more validation transaction cases fail.

- [ ] **Step 3: Centralize preflight validation**

Add a `ValidateMixRequest` method that performs checked required-sample arithmetic, validates all strings and pointers, detects duplicate IDs with pairwise string comparison without allocation, and checks pairwise byte ranges using checked `uintptr_t` addition.

```cpp
struct AddressRange { uintptr_t begin; uintptr_t end; };
const uintptr_t bytes = required_samples * sizeof(int16_t);
if (begin > UINTPTR_MAX - bytes) return AM_STATUS_INVALID_ARGUMENT;
```

Return `AM_STATUS_INVALID_OUTPUT_SIZE` only for a nonmatching sample count; use `AM_STATUS_INVALID_ARGUMENT` for null, overlap, duration, ID, and arithmetic errors.

- [ ] **Step 4: Allocate target states transactionally**

Track IDs inserted during preflight in a local vector reserved to `output_count`. If any limiter allocation fails, erase those IDs in reverse insertion order. Do not acquire source queue locks or write output before this completes.

- [ ] **Step 5: Run transaction tests and full suite**

Run: `cmake --build build --parallel && ctest --test-dir build --output-on-failure`

Expected: every invalid request preserves outputs and queued data; all prior tests remain green.

- [ ] **Step 6: Commit validation semantics**

```bash
git add src/mixer_core.* tests/mixer_api_test.cc
git commit -m "feat: make mix validation transactional"
```

## Task 10: Producer, Mix, Add, and Remove Concurrency

**Files:**
- Create: `tests/mixer_concurrency_test.cc`
- Modify: `src/mixer_core.h`
- Modify: `src/mixer_core.cc`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Write deterministic concurrency tests**

Use condition variables in test-owned producer threads to start concurrent pushes. Assert two producers on different sources preserve every accepted block. For one source, assert all blocks are present while allowing either mutex acquisition order. Start a long multi-target mix, race a second mix, and assert exactly one succeeds while the other returns `AM_STATUS_BUSY`.

Register `audiomix_add_cpp_test(mixer_concurrency_test)`.

- [ ] **Step 2: Add remove-versus-late-push test**

Resolve a source in one blocked producer, remove it on another thread, release the producer, and assert the late push returns `AM_STATUS_SOURCE_NOT_FOUND`. Re-add the same string ID and prove the old queue and limiter state are absent.

- [ ] **Step 3: Run tests repeatedly to expose races**

Run: `cmake --build build --target mixer_concurrency_test && for i in 1 2 3 4 5; do ctest --test-dir build -R mixer_concurrency --output-on-failure || exit 1; done`

Expected: tests either fail or hang until lock ordering and active-state checks are complete.

- [ ] **Step 4: Enforce the documented lock and active-state protocol**

Use registry-then-source order for `Mix` and `RemoveSource`. `PushFrame` retains `shared_ptr<SourceState>` under registry lock, releases registry, then locks the source and checks `active`. `RemoveSource` locks registry and source, sets inactive, erases both maps, then unlocks. Never obtain the registry mutex while holding a source mutex.

- [ ] **Step 5: Add sanitizer CMake option**

```cmake
set(AUDIOMIX_SANITIZER "" CACHE STRING "address, undefined, or thread")
if(AUDIOMIX_SANITIZER STREQUAL "thread")
  add_compile_options(-fsanitize=thread -fno-omit-frame-pointer)
  add_link_options(-fsanitize=thread)
elseif(AUDIOMIX_SANITIZER STREQUAL "address")
  add_compile_options(-fsanitize=address -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address)
elseif(AUDIOMIX_SANITIZER STREQUAL "undefined")
  add_compile_options(-fsanitize=undefined -fno-omit-frame-pointer)
  add_link_options(-fsanitize=undefined)
endif()
```

Call `target_compile_options(target PRIVATE ...)` and `target_link_options(target PRIVATE ...)` from an `audiomix_enable_sanitizer(target)` function for `audiomix` and every test executable. `target_link_options` is available with the declared CMake 3.15 minimum.

- [ ] **Step 6: Run ThreadSanitizer on concurrency tests**

Run: `cmake -S . -B build-tsan -DAUDIOMIX_BUILD_TESTS=ON -DAUDIOMIX_SANITIZER=thread && cmake --build build-tsan --parallel && ctest --test-dir build-tsan -R mixer_concurrency --output-on-failure`

Expected: concurrency tests pass with no ThreadSanitizer reports.

- [ ] **Step 7: Commit concurrency guarantees**

```bash
git add CMakeLists.txt src/mixer_core.* tests/mixer_concurrency_test.cc
git commit -m "test: verify mixer concurrency semantics"
```

## Task 11: Complete C ABI Smoke Test and Example

**Files:**
- Create: `tests/abi_smoke_test.c`
- Create: `examples/mix_minus_example.c`
- Modify: `CMakeLists.txt`
- Modify: `src/c_api.cc`

- [ ] **Step 1: Write the complete C-only smoke program**

Create a 16 kHz mono mixer with 100 ms queues, add A/B/C, push 10 ms constant frames, allocate A and B outputs on the C stack, call `am_mixer_mix(..., 10, ..., 2)`, assert A receives B+C and B receives A+C, remove all IDs, and destroy the mixer.

```c
int16_t output_a[160];
int16_t output_b[160];
am_mix_output_t outputs[2] = {
  {"A", output_a, 160},
  {"B", output_b, 160}
};
if (am_mixer_mix(mixer, 10, outputs, 2) != AM_STATUS_OK) return 10;
for (size_t i = 0; i < 160; ++i) {
  if (output_a[i] != 500 || output_b[i] != 400) return 11;
}
```

Register it as a C target:

```cmake
add_executable(abi_smoke_test tests/abi_smoke_test.c)
target_link_libraries(abi_smoke_test PRIVATE audiomix)
add_test(NAME abi_smoke_test COMMAND abi_smoke_test)
```

- [ ] **Step 2: Build with the C compiler and run through CTest**

Run: `cmake --build build --target abi_smoke_test && ctest --test-dir build -R abi_smoke --output-on-failure`

Expected: the C executable links to the shared library and passes.

- [ ] **Step 3: Audit every exported exception boundary**

Refactor `src/c_api.cc` around two local helpers so all returning functions map `std::bad_alloc` and unknown exceptions consistently. `am_mixer_destroy(NULL)` remains a no-op. Verify no exported function exposes `std::string`, STL containers, references, exceptions, or C++ name mangling.

- [ ] **Step 4: Create the user-facing example**

Make `examples/mix_minus_example.c` a readable version of the smoke test that prints target IDs, returned status strings, and the first mixed sample. It must preallocate outputs and check every status, including `AM_STATUS_OK_DROPPED_OLD_DATA` as success.

- [ ] **Step 5: Verify exported symbols**

Linux run: `nm -D --defined-only build/libaudiomix.so | awk '{print $3}'`

macOS run: `nm -gU build/libaudiomix.dylib | awk '{print $3}'`

Expected: project exports are limited to the eight `am_` functions from the public header; C++ implementation symbols are hidden.

- [ ] **Step 6: Commit ABI completion and example**

```bash
git add CMakeLists.txt src/c_api.cc tests/abi_smoke_test.c examples/mix_minus_example.c
git commit -m "feat: complete C ABI and mix-minus example"
```

## Task 12: Installable Shared Library and Package Metadata

**Files:**
- Create: `cmake/audiomixConfig.cmake.in`
- Create: `tests/install_consumer/CMakeLists.txt`
- Create: `tests/install_consumer/main.c`
- Create: `tests/install_smoke.cmake`
- Create: `README.md`
- Modify: `CMakeLists.txt`
- Modify: `NOTICE`

- [ ] **Step 1: Add an install-tree smoke check**

Create `tests/install_consumer/main.c` with the create/destroy and `am_status_string` checks from the ABI smoke test. Its CMake file contains:

```cmake
cmake_minimum_required(VERSION 3.15)
project(audiomix_install_consumer LANGUAGES C)
find_package(audiomix CONFIG REQUIRED)
add_executable(install_consumer main.c)
target_link_libraries(install_consumer PRIVATE audiomix::audiomix)
```

`tests/install_smoke.cmake` removes only its supplied build/prefix directories, runs `cmake --install`, configures the consumer with `-DCMAKE_PREFIX_PATH=<prefix>`, builds it, and executes it. Every `execute_process` checks `RESULT_VARIABLE` and calls `message(FATAL_ERROR ...)` on a nonzero result.

Register it before adding install rules so the red test is observable:

```cmake
add_test(NAME install_smoke
  COMMAND ${CMAKE_COMMAND}
    -DPROJECT_BINARY_DIR=${CMAKE_BINARY_DIR}
    -DCONSUMER_SOURCE_DIR=${CMAKE_SOURCE_DIR}/tests/install_consumer
    -DSMOKE_ROOT=${CMAKE_BINARY_DIR}/install-smoke
    -P ${CMAKE_SOURCE_DIR}/tests/install_smoke.cmake)
```

- [ ] **Step 2: Verify install smoke fails before rules exist**

Run: `ctest --test-dir build -R install_smoke --output-on-failure`

Expected: failure because no install or package configuration is defined.

- [ ] **Step 3: Add exact install and export rules**

Set `cmake/audiomixConfig.cmake.in` to:

```cmake
@PACKAGE_INIT@
include("${CMAKE_CURRENT_LIST_DIR}/audiomixTargets.cmake")
check_required_components(audiomix)
```

```cmake
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(TARGETS audiomix EXPORT audiomixTargets
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
  INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(FILES LICENSE.webrtc NOTICE DESTINATION ${CMAKE_INSTALL_DATADIR}/audiomix)
install(EXPORT audiomixTargets NAMESPACE audiomix::
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/audiomix)
configure_package_config_file(cmake/audiomixConfig.cmake.in
  ${CMAKE_CURRENT_BINARY_DIR}/audiomixConfig.cmake
  INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/audiomix)
write_basic_package_version_file(
  ${CMAKE_CURRENT_BINARY_DIR}/audiomixConfigVersion.cmake
  VERSION ${PROJECT_VERSION}
  COMPATIBILITY SameMajorVersion)
install(FILES
  ${CMAKE_CURRENT_BINARY_DIR}/audiomixConfig.cmake
  ${CMAKE_CURRENT_BINARY_DIR}/audiomixConfigVersion.cmake
  DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/audiomix)
```

Set macOS `VERSION`/`SOVERSION` and Linux SONAME through the existing target properties.

- [ ] **Step 4: Document the exact contract**

In `README.md`, include build/install commands, supported formats, 10 ms multiples, queue overflow warning semantics, `Mix(40)` buffer sizing, unknown-target full-mix behavior, exact limit-before/subtract ordering, one-mix-thread rule, caller-owned buffers, and license boundary. Reuse the example source rather than inventing a second API spelling.

- [ ] **Step 5: Run build-tree and install-tree tests**

Run: `cmake --build build --parallel && ctest --test-dir build --output-on-failure && cmake --install build --prefix /tmp/audiomix-install-test`

Expected: all tests pass and the prefix contains the public header, one shared library, CMake package files, `LICENSE.webrtc`, and `NOTICE`, with no static archive.

- [ ] **Step 6: Commit packaging and documentation**

```bash
git add CMakeLists.txt cmake README.md NOTICE tests
git commit -m "build: add shared library install package"
```

## Task 13: CI Matrix and Final Verification

**Files:**
- Create: `.github/workflows/ci.yml`
- Modify: `CMakeLists.txt`

- [ ] **Step 1: Add Linux and macOS CI jobs**

Use `ubuntu-latest` with GCC, `ubuntu-latest` with Clang, and `macos-latest` with AppleClang. Each job configures tests, builds, runs CTest, installs to a job-local prefix, and runs the installed consumer test. Add a Linux Clang ThreadSanitizer job for `mixer_concurrency_test`.

```yaml
name: ci
on: [push, pull_request]
jobs:
  build:
    strategy:
      matrix:
        include:
          - os: ubuntu-latest
            cc: gcc
            cxx: g++
          - os: ubuntu-latest
            cc: clang
            cxx: clang++
          - os: macos-latest
            cc: clang
            cxx: clang++
    runs-on: ${{ matrix.os }}
    env:
      CC: ${{ matrix.cc }}
      CXX: ${{ matrix.cxx }}
    steps:
      - uses: actions/checkout@v4
      - run: cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
      - run: cmake --build build --parallel
      - run: ctest --test-dir build --output-on-failure
      - run: cmake --install build --prefix "${{ runner.temp }}/audiomix"

  tsan:
    runs-on: ubuntu-latest
    env:
      CC: clang
      CXX: clang++
    steps:
      - uses: actions/checkout@v4
      - run: cmake -S . -B build-tsan -DAUDIOMIX_SANITIZER=thread
      - run: cmake --build build-tsan --parallel
      - run: ctest --test-dir build-tsan -R mixer_concurrency --output-on-failure
```

- [ ] **Step 2: Run a clean local release build**

Run: `cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DAUDIOMIX_BUILD_TESTS=ON && cmake --build build-release --parallel && ctest --test-dir build-release --output-on-failure`

Expected: all tests pass from a fresh release directory.

- [ ] **Step 3: Run AddressSanitizer and UndefinedBehaviorSanitizer**

Run: `cmake -S . -B build-asan -DAUDIOMIX_SANITIZER=address && cmake --build build-asan --parallel && ctest --test-dir build-asan --output-on-failure`

Run: `cmake -S . -B build-ubsan -DAUDIOMIX_SANITIZER=undefined && cmake --build build-ubsan --parallel && ctest --test-dir build-ubsan --output-on-failure`

Expected: both full suites pass with no sanitizer diagnostics.

- [ ] **Step 4: Verify dependency and symbol boundaries**

Run: `rg -n '#include [<"](api/|rtc_base/|absl/|modules/)' include src third_party`

Expected: no matches; adapted files include only standard library or project-local headers.

Run the platform-appropriate `nm` command from Task 11 and confirm only public `am_` functions are globally exported.

- [ ] **Step 5: Verify repository state and requirements**

Run: `git diff --check && git status --short && ctest --test-dir build-release --output-on-failure`

Expected: no whitespace errors, only intentional uncommitted CI changes before the commit, and all release tests pass.

- [ ] **Step 6: Commit CI and final build adjustments**

```bash
git add .github/workflows/ci.yml CMakeLists.txt
git commit -m "ci: verify audiomix on Linux and macOS"
```

- [ ] **Step 7: Perform final acceptance audit**

Check each of the ten acceptance criteria in `docs/superpowers/specs/2026-08-08-standalone-audio-mixer-design.md` against a passing test or inspection command. Record the exact release, ASan, UBSan, TSan, install-smoke, and symbol-audit commands in the final handoff; do not claim completion if any required platform result is unavailable.
