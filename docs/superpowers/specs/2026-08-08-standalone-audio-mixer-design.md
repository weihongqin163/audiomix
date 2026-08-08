# Standalone Audio Mixer Design

## Status

- Date: 2026-08-08
- State: written spec awaiting user review
- Target platforms: Linux and macOS
- Implementation language: C++11
- Public ABI: C

## 1. Purpose

Build a standalone real-time PCM audio mixer inspired by WebRTC AudioMixer. The
library must not depend on WebRTC, `rtc_base`, Abseil, or WebRTC's build system.
It will expose a dynamic-library C ABI while using C++11 internally.

The mixer manages named input sources. Applications push PCM into bounded
per-source queues, then request one or more mix-minus outputs. An output for
target `A` contains every available source except `A`. Each successful mix
consumes the input data represented by that call.

## 2. Goals

- Build `libaudiomix.so` on Linux and `libaudiomix.dylib` on macOS.
- Expose a C-compatible API with an opaque mixer handle.
- Identify sources and output targets by non-empty, null-terminated string IDs.
- Accept interleaved signed 16-bit PCM at 8, 16, 32, or 48 kHz.
- Support one or two channels, fixed when the mixer is created.
- Store input as 10 ms queue blocks with a globally configured queue capacity.
- Accept `PushFrame` input containing any positive multiple of 10 ms.
- Let `Mix` consume and produce any positive multiple of 10 ms.
- Support concurrent producers and one mix thread.
- Generate multiple mix-minus outputs in one call without repeated source sums.
- Remove the target contribution exactly before limiting or clipping.
- Adapt WebRTC AGC2 limiter behavior without retaining WebRTC dependencies.
- Keep caller ownership of all output buffers.

## 3. Non-goals

- Resampling, channel conversion, codec handling, RTP, timestamps, jitter
  buffering, VAD, and echo cancellation.
- Selecting only the loudest or most active sources.
- Automatic gain control on individual inputs.
- A C++ public API or static-library distribution.
- Windows support.
- Project-wide open-source licensing. Only files derived from WebRTC carry the
  applicable WebRTC BSD license and attribution.

## 4. Upstream Basis and License Boundary

The queue, registry, C API, transaction handling, and mix-minus engine are new
code designed for this project.

The limiter is adapted from the WebRTC AGC2 limiter at upstream revision
`af93e40ed0e475e23b1daa7545b39200712f2a76`, primarily from:

- `modules/audio_processing/agc2/limiter.*`
- `modules/audio_processing/agc2/fixed_digital_level_estimator.*`
- `modules/audio_processing/agc2/interpolated_gain_curve.*`
- the constants and small numeric helpers required by those files

The port removes WebRTC-specific views, checks, logging, metrics, data dumping,
Abseil, and `rtc_base`. Derived files retain their original copyright header.
The repository includes the applicable WebRTC BSD license and a NOTICE that
identifies the revision and source paths. No license grant is added for the
project's original files.

## 5. Architecture

### 5.1 Public C API

`include/audiomix/audiomix.h` is the only installed public header. It contains
fixed-width C types, the export macro, an opaque `am_mixer_t`, status values,
configuration and output descriptors, and function declarations. It is valid C
and is wrapped in `extern "C"` when included from C++.

### 5.2 C API Adapter

The adapter validates handles and basic pointers, converts C calls into C++
operations, and maps all exceptions to status values. No exception crosses the
C ABI.

### 5.3 MixerCore

`MixerCore` owns:

- immutable format and queue-capacity configuration;
- an ordered map of source ID to `SourceState`;
- an ordered map of target ID to independent limiter state;
- a registry mutex and a non-blocking single-mixer guard;
- preallocated 10 ms `int64_t` accumulation and float limiter work buffers.

Ordered maps give a deterministic lock order without allocating a sorted source
list on each mix call.

### 5.4 SourceState and SourceQueue

Each `SourceState` contains an active flag, a mutex, and a preallocated circular
PCM queue. Queue capacity is:

```text
max_buffer_duration_ms / 10
```

Each slot holds:

```text
(sample_rate_hz / 100) * channels
```

interleaved samples. Queue storage is allocated by `AddSource`; steady-state
push and mix operations do not allocate queue memory.

### 5.5 MixEngine

The engine processes one 10 ms slice at a time. It computes one exact total,
subtracts the matching source frame for each target, runs that target's limiter,
and writes directly into the corresponding caller buffer.

### 5.6 LimiterState

Every target ID has independent limiter history. Stereo channels share one gain
trajectory so limiting does not change their relative balance. A target state
is created on its first `Mix` use, even when no input source with that ID is
registered. `RemoveSource(id)` clears both input and output state.

## 6. Public API

The installed header exposes the following ABI. Every function declaration is
prefixed with `AM_API`, defined as `__attribute__((visibility("default")))` for
the supported GCC, Clang, and AppleClang toolchains. Function signatures and
public structure layouts are fixed.

```c
#include <stddef.h>
#include <stdint.h>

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

am_status_t am_mixer_create(const am_config_t* config,
                            am_mixer_t** out_mixer);

void am_mixer_destroy(am_mixer_t* mixer);

am_status_t am_mixer_add_source(am_mixer_t* mixer,
                                const char* source_id);

am_status_t am_mixer_push_frame(am_mixer_t* mixer,
                                const char* source_id,
                                const int16_t* samples,
                                size_t sample_count);

am_status_t am_mixer_mix(am_mixer_t* mixer,
                         uint32_t duration_ms,
                         am_mix_output_t* outputs,
                         size_t output_count);

am_status_t am_mixer_remove_source(am_mixer_t* mixer,
                                   const char* source_id);

am_status_t am_mixer_required_samples(const am_mixer_t* mixer,
                                      uint32_t duration_ms,
                                      size_t* out_sample_count);

const char* am_status_string(am_status_t status);
```

Non-negative status values mean the new input or requested operation succeeded.
`AM_STATUS_OK_DROPPED_OLD_DATA` means the new PCM was accepted but older queued
PCM was discarded to remain within the latency bound.

`am_status_string` returns a static, process-lifetime string and never allocates.

## 7. Configuration and Format Rules

`am_mixer_create` accepts only:

- `struct_size` at least large enough for all version-1 fields;
- sample rate 8000, 16000, 32000, or 48000 Hz;
- one or two channels;
- positive `max_buffer_duration_ms` divisible by 10;
- a non-null `out_mixer` whose value is set to null before creation begins.

The library reads only known configuration fields and ignores a larger
`struct_size`, allowing callers to pass future extended structures to an older
version-1-compatible library.

The 10 ms interleaved sample count is:

```text
samples_10ms = (sample_rate_hz / 100) * channels
```

All sample-count and pointer-range arithmetic is checked for `size_t` and
address overflow before data is read or written.

## 8. Source Operations

### 8.1 AddSource

- The ID must be non-empty and null-terminated.
- IDs are compared byte-for-byte; no Unicode normalization is performed.
- The library copies and owns the ID.
- A duplicate active ID returns `AM_STATUS_ALREADY_EXISTS` without changing it.
- Queue storage is fully allocated before the source becomes visible.

### 8.2 PushFrame

- The source must already be registered.
- `samples` must be non-null.
- `sample_count` must be a positive multiple of `samples_10ms`.
- The entire call is rejected without queue changes when validation fails.
- Valid input is split into consecutive 10 ms blocks.
- When existing plus incoming blocks exceed capacity, the queue retains the
  newest blocks. Older queued data and, when necessary, the oldest part of the
  current batch are discarded.
- Any discard returns `AM_STATUS_OK_DROPPED_OLD_DATA`; otherwise the call returns
  `AM_STATUS_OK`.

### 8.3 RemoveSource

Removal is idempotent. It returns `AM_STATUS_OK` whether or not the ID currently
has an input source or target limiter. It waits for an active mix snapshot that
uses the state, then clears the queue, marks the source inactive, and destroys
both source and target state for the ID.

## 9. Mix Contract

### 9.1 Validation

`am_mixer_mix` requires:

- a valid mixer;
- positive `duration_ms` divisible by 10;
- a non-null output array and positive `output_count`;
- a non-empty target ID and non-null sample buffer for every output;
- no duplicate target IDs;
- pairwise non-overlapping output sample ranges;
- every `sample_count` exactly equal to:

```text
(sample_rate_hz * duration_ms / 1000) * channels
```

The duration is not limited by queue capacity. When it exceeds available input,
the remainder is silence. Arithmetic overflow is an invalid argument.

All validation completes before queue data is touched. Limiter states for new
targets are also allocated before input consumption. If validation or allocation
fails, output buffers remain unchanged and no source data is consumed. New
limiter states created by a failed call are rolled back.

### 9.2 Snapshot

After validation, `Mix` locks the registry and all active source queues in
stable ID order. The available-block count for every source is fixed at that
point. Pushes that complete before this boundary can participate. Pushes that
arrive after it wait and remain queued for the next call.

The implementation holds these locks while processing the snapshot. This avoids
copying all source audio and avoids scratch growth for larger durations. The
expected tradeoff is a short producer wait equal to CPU processing time, not the
audio duration represented by the buffers.

### 9.3 Exact Mix-Minus

For every 10 ms slice and interleaved sample index `i`:

```text
total[i] = sum(int64(source[i]))
target_mix[i] = total[i] - int64(target_source[i])
```

If a target ID is not registered, or its queue lacks that slice, its contribution
is zero and the output contains the sum of all available sources.

The same source sample is used for both addition and subtraction. Subtraction
occurs before float conversion, gain processing, limiting, rounding, or clipping.
Therefore the target contribution is cancelled exactly and cannot leak into its
own output through numeric residue.

This order is mandatory:

```text
correct: limiter((A + B + C + D) - A)
wrong:   limiter(A + B + C + D) - A
```

The wrong form is forbidden because limiting is nonlinear and cannot be undone
by subtracting the original sample.

### 9.4 Limiting and Conversion

Each exact integer mix-minus slice is converted to WebRTC FloatS16 scale and
processed by the target's adapted AGC2 limiter. The port preserves:

- fixed digital level estimation;
- the interpolated soft-knee gain curve;
- sub-frame and per-sample gain interpolation;
- gain history between calls;
- shared stereo gain;
- final hard safety clipping.

The limiter is advanced for silent slices as well, allowing gain to recover
smoothly and preventing a jump when audio returns. Output is rounded and
saturated into interleaved `int16_t` PCM.

### 9.5 Consumption

After all target outputs have been generated, the mixer advances every source
queue by the number of real snapshot blocks used for the requested duration.
Sources not named as output targets are still consumed. Missing blocks are
treated as silence but are not inserted into or removed from the queue.

For a 40 ms call where A has 20 ms, B has 40 ms, and C has 10 ms:

```text
slice       output for A     output for B
0-10 ms     B + C            A + C
10-20 ms    B                A
20-40 ms    B                silence
```

The commit step consumes 20 ms from A, 40 ms from B, and 10 ms from C.

## 10. Concurrency and Lifetime

- Multiple threads may call `PushFrame`, including concurrent calls for the
  same source. Their queue order is the order in which they acquire that source
  mutex.
- `AddSource`, `RemoveSource`, and `PushFrame` are safe while the single mix
  thread is active.
- Only one `Mix` call may execute at a time. A competing call immediately
  returns `AM_STATUS_BUSY` and changes nothing.
- An add that waits behind a mix becomes visible to the next mix.
- A remove that waits behind a mix takes effect after that mix commits.
- A push that resolved an ID before removal but acquires the source lock after
  removal sees the inactive flag and returns `AM_STATUS_SOURCE_NOT_FOUND`.
- `am_mixer_destroy` is not concurrency-safe by design. The application must
  stop all calls before destroying the handle.

The lock order is mixer guard, registry mutex, then source mutexes in ascending
ID order. Push obtains the registry only long enough to retain a source state,
releases it, and then obtains the source mutex. All paths check the active flag.

## 11. Allocation Behavior

- Mixer creation allocates fixed 10 ms accumulation and limiter work buffers.
- `AddSource` allocates the source ID and complete ring-buffer storage.
- `PushFrame` does not allocate after a source is added.
- The first `Mix` reference to a target ID may allocate its copied ID and limiter
  state. Later mixes for the same target do not allocate limiter state.
- Processing duration does not allocate proportional scratch memory.
- Caller-owned output buffers are always used; the library never allocates or
  returns output PCM storage.

## 12. Error Handling

The C adapter maps expected failures to the status enum. `std::bad_alloc` maps
to `AM_STATUS_OUT_OF_MEMORY`. Any other exception maps to
`AM_STATUS_INTERNAL_ERROR`. Exceptions never escape exported functions.

Invalid `Mix` calls are transactional: outputs and queues remain unchanged.
Once processing begins, it uses validated pointers and preallocated work memory,
so there is no expected recoverable mid-operation failure.

Output buffers must not overlap. Range validation uses `uintptr_t` with checked
arithmetic. Equal or partially intersecting ranges return
`AM_STATUS_INVALID_ARGUMENT` before consumption.

## 13. Build and Distribution

The repository layout is:

```text
CMakeLists.txt
cmake/audiomixConfig.cmake.in
include/audiomix/audiomix.h
src/c_api.cc
src/mixer_core.cc
src/mixer_core.h
src/source_queue.cc
src/source_queue.h
src/mix_engine.cc
src/mix_engine.h
third_party/webrtc_limiter/
tests/
examples/mix_minus_example.c
LICENSE.webrtc
NOTICE
```

CMake requires C++11 for implementation targets and a C compiler for ABI tests
and the example. The main target is always shared. Default symbol visibility is
hidden; only functions marked by the public export macro are visible.

Linux installs a versioned `libaudiomix.so` with SONAME. macOS installs
`libaudiomix.dylib` with current and compatibility versions. Installation also
provides the public header, CMake package configuration, WebRTC license, and
NOTICE.

Supported toolchains are GCC and Clang on Linux and AppleClang on macOS.

## 14. Test Strategy

### 14.1 Source Queue

- one and multiple 10 ms blocks per push;
- ring wraparound;
- overflow retains newest data;
- an incoming batch larger than total capacity;
- exact warning status when any old data is dropped;
- underflow and empty queue behavior.

### 14.2 Mix-Minus Correctness

Deterministic A/B/C/D inputs verify:

```text
target A       == B + C + D before limiting
target B       == A + C + D before limiting
unknown target == A + B + C + D before limiting
```

Coverage includes every supported sample rate, mono and stereo interleaving,
positive and negative cancellation, high-level input, a single speaking source,
and silence. When only A has data, A's output must be sample-exact silence before
and after limiting.

### 14.3 Duration and Transactions

- 10, 20, and 40 ms calls;
- sources with different available durations;
- silence padding without synthetic queue consumption;
- new pushes during a snapshot remain for the next call;
- invalid duration, null pointers, wrong sizes, duplicate IDs, and overlapping
  outputs preserve both queues and output buffers;
- a valid call after a failed call observes the original unconsumed data.

### 14.4 Limiter

Tests adapted from the pinned WebRTC revision cover the level estimator, gain
curve, interpolation, state continuity, silence recovery, shared stereo gain,
and safety clipping. For directly comparable vectors, output must match the
upstream implementation exactly or differ by at most one int16 LSB.

### 14.5 Concurrency

- different producer threads pushing different sources;
- multiple producers pushing the same source;
- add and remove while a mix is running;
- a second mix receives `AM_STATUS_BUSY`;
- remove waits for a current snapshot and prevents late pushes;
- stress runs under ThreadSanitizer.

### 14.6 ABI and Platform

A source file compiled as C links against the installed shared library and runs
the complete create, add, push, multi-target mix, remove, and destroy lifecycle.
CI covers Linux GCC, Linux Clang, and macOS AppleClang. Optional AddressSanitizer,
UndefinedBehaviorSanitizer, and ThreadSanitizer configurations are provided.

## 15. Acceptance Criteria

The design is complete when implementation demonstrates all of the following:

1. The public header compiles as C and C++.
2. The project builds only a dynamic library on Linux and macOS with C++11.
3. No WebRTC, Abseil, or `rtc_base` link or header dependency remains.
4. A/B/C/D mix-minus behavior matches this specification for 10-40 ms tests.
5. Self audio is cancelled before nonlinear processing and does not appear in
   the target output.
6. Invalid output buffers cause no input consumption.
7. Queue overflow retains newest PCM and returns the warning status.
8. Concurrent producers and a single mixer pass sanitizer-backed tests.
9. Limiter comparison vectors remain within one int16 LSB of the pinned WebRTC
   implementation where the processing paths are equivalent.
10. The C example links and runs against the installed `.so` and `.dylib`.
