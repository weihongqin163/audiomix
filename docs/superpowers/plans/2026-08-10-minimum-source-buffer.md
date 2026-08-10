# Minimum Source Buffer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Add a required global prebuffer threshold so each source starts or restarts mixing only after its queued PCM reaches the configured minimum duration.

**Architecture:** Extend the C configuration with `min_buffer_duration_ms`, validate the exact new structure, and convert the duration to 10 ms blocks in `MixerConfig`. Store a mutex-protected `ready_for_mix` latch in each `SourceState`; Push raises it at the threshold, while a successful Mix consumes only ready sources and clears it only when that source queue becomes empty.

**Tech Stack:** C ABI, C++11, CMake 3.15+, the existing bounded `SourceQueue`, mutex-based mixer snapshotting, CTest, AddressSanitizer, UndefinedBehaviorSanitizer, and ThreadSanitizer.

---

## File Map

- `include/audiomix/audiomix.h`: public `am_config_t` layout.
- `src/c_api.cc`: exact configuration validation and conversion to block counts.
- `src/mixer_core.h`: internal minimum block count and per-source readiness latch.
- `src/mixer_core.cc`: readiness transitions in Push and Mix.
- `tests/mixer_api_test.cc`: configuration, threshold, latch, overflow, transaction, and mixed-source behavior.
- `tests/mixer_concurrency_test.cc`: threshold transition at the Mix snapshot boundary.
- `tests/public_header_c_test.c`: compile-time use of the new C field.
- `tests/abi_smoke_test.c`: C ABI threshold behavior.
- `tests/install_consumer/main.c`: installed-header construction of the new config.
- `examples/mix_minus_example.c`: user-facing construction of the new config.
- `README.md`: public prebuffer contract.

## Task 1: Require and Validate the New Configuration

**Files:**
- Modify: `include/audiomix/audiomix.h:34-39`
- Modify: `src/c_api.cc:53-84`
- Modify: `src/mixer_core.h:18-32`
- Modify: `tests/mixer_api_test.cc:15-105`
- Modify: `tests/mixer_concurrency_test.cc:18-21`
- Modify: `tests/public_header_c_test.c:3-11`
- Modify: `tests/abi_smoke_test.c:3-5`
- Modify: `tests/install_consumer/main.c:5-7`
- Modify: `examples/mix_minus_example.c:21-23`

- [ ] **Step 1: Write failing exact-structure and minimum-duration tests**

In `tests/mixer_api_test.cc`, change `ValidConfig` and replace the larger-config acceptance test with exact-size rejection and minimum-duration validation:

```cpp
am_config_t ValidConfig() {
  am_config_t config = {sizeof(am_config_t), 48000, 2, 100, 10};
  return config;
}

void TestCreateRejectsWrongStructSize() {
  am_config_t config = ValidConfig();
  config.struct_size = sizeof(am_config_t) - 1;
  ExpectCreateFailure(&config, AM_STATUS_INVALID_ARGUMENT);

  config = ValidConfig();
  config.struct_size = sizeof(am_config_t) + 1;
  ExpectCreateFailure(&config, AM_STATUS_INVALID_ARGUMENT);
}

void TestCreateValidatesMinimumBufferDuration() {
  const uint32_t invalid_minimums[] = {0, 9, 110};
  for (size_t i = 0;
       i < sizeof(invalid_minimums) / sizeof(invalid_minimums[0]); ++i) {
    am_config_t config = ValidConfig();
    config.min_buffer_duration_ms = invalid_minimums[i];
    ExpectCreateFailure(&config, AM_STATUS_INVALID_ARGUMENT);
  }

  am_config_t equal_bounds = ValidConfig();
  equal_bounds.min_buffer_duration_ms =
      equal_bounds.max_buffer_duration_ms;
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&equal_bounds, &mixer));
  EXPECT_TRUE(mixer != NULL);
  am_mixer_destroy(mixer);
}
```

Delete `kConfigV1Size` and `TestCreateAcceptsLargerConfig`. In `RunTests`, call `TestCreateRejectsWrongStructSize` and `TestCreateValidatesMinimumBufferDuration` immediately after the supported-format test.

- [ ] **Step 2: Run the test to verify the new schema is red**

```bash
cmake -S . -B build -DAUDIOMIX_BUILD_TESTS=ON
cmake --build build --target mixer_api_test
```

Expected: compilation fails because `am_config_t` has no `min_buffer_duration_ms` field or rejects the five-element aggregate.

- [ ] **Step 3: Add the public and internal fields**

```c
typedef struct am_config {
  size_t struct_size;
  uint32_t sample_rate_hz;
  uint32_t channels;
  uint32_t max_buffer_duration_ms;
  uint32_t min_buffer_duration_ms;
} am_config_t;
```

```cpp
struct MixerConfig {
  size_t sample_rate_hz;
  size_t channels;
  size_t samples_10ms;
  size_t queue_capacity_blocks;
  size_t min_buffer_blocks;
};
```

- [ ] **Step 4: Enforce the exact structure and threshold invariants**

Replace the version-size check in `ValidateConfig` and extend duration validation:

```cpp
if (config->struct_size != sizeof(am_config_t)) {
  return AM_STATUS_INVALID_ARGUMENT;
}
if (!IsSupportedRate(config->sample_rate_hz) ||
    (config->channels != 1 && config->channels != 2)) {
  return AM_STATUS_UNSUPPORTED_FORMAT;
}
if (config->max_buffer_duration_ms == 0 ||
    config->max_buffer_duration_ms % 10 != 0 ||
    config->min_buffer_duration_ms == 0 ||
    config->min_buffer_duration_ms % 10 != 0 ||
    config->min_buffer_duration_ms > config->max_buffer_duration_ms) {
  return AM_STATUS_INVALID_ARGUMENT;
}

validated->sample_rate_hz = config->sample_rate_hz;
validated->channels = config->channels;
validated->queue_capacity_blocks = config->max_buffer_duration_ms / 10;
validated->min_buffer_blocks = config->min_buffer_duration_ms / 10;
```

Keep the checked `samples_10ms` and queue-storage multiplication that follows.

- [ ] **Step 5: Update every in-repository config construction**

Use a 10 ms minimum in existing clients so their immediate-mix behavior remains unchanged:

```c
/* tests/public_header_c_test.c */
config.min_buffer_duration_ms = 10;

/* tests/abi_smoke_test.c */
am_config_t config = {sizeof(am_config_t), 16000, 1, 100, 10};

/* tests/install_consumer/main.c */
am_config_t config = {sizeof(am_config_t), 16000, 1, 100, 10};

/* examples/mix_minus_example.c */
am_config_t config = {sizeof(am_config_t), 16000, 1, 100, 10};
```

Update the internal concurrency-test default:

```cpp
audiomix::MixerConfig TestConfig() {
  audiomix::MixerConfig config = {8000, 1, kSamples10ms, 20, 1};
  return config;
}
```

Run `rg -n 'am_config_t|MixerConfig' include src tests examples` and inspect every construction to confirm that it supplies the new field.

- [ ] **Step 6: Build and run the full existing suite**

```bash
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

Expected: all 8 tests pass. The threshold is 10 ms everywhere, so existing mix behavior is unchanged.

- [ ] **Step 7: Commit the configuration change**

```bash
git add include/audiomix/audiomix.h src/c_api.cc src/mixer_core.h \
  tests/mixer_api_test.cc tests/mixer_concurrency_test.cc \
  tests/public_header_c_test.c tests/abi_smoke_test.c \
  tests/install_consumer/main.c examples/mix_minus_example.c
git commit -m "feat: add minimum source buffer configuration"
```

## Task 2: Implement the Per-Source Readiness State Machine

**Files:**
- Modify: `src/mixer_core.h:25-32`
- Modify: `src/mixer_core.cc:194-247`
- Modify: `src/mixer_core.cc:369-400`
- Modify: `tests/mixer_api_test.cc:311-528`
- Modify: `tests/mixer_concurrency_test.cc:117-413`
- Modify: `tests/abi_smoke_test.c:3-81`

- [ ] **Step 1: Add a threshold-test config helper**

Insert this after `ValidConfig` in `tests/mixer_api_test.cc`:

```cpp
am_config_t ThresholdConfig(uint32_t minimum_ms) {
  am_config_t config = ValidConfig();
  config.sample_rate_hz = 8000;
  config.channels = 1;
  config.min_buffer_duration_ms = minimum_ms;
  return config;
}
```

- [ ] **Step 2: Add failing start, latch, exhaustion, and long-Mix tests**

Insert these after `ExpectBlockValue`, where that helper is visible:

```cpp
void TestMinimumBufferStartsLatchesAndRestartsSource() {
  const size_t kSamples10ms = 80;
  am_config_t config = ThresholdConfig(40);
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "threshold"));

  std::vector<int16_t> first_30ms(kSamples10ms * 3);
  for (size_t block = 0; block < 3; ++block) {
    std::fill(first_30ms.begin() + block * kSamples10ms,
              first_30ms.begin() + (block + 1) * kSamples10ms,
              static_cast<int16_t>(100 + block));
  }
  EXPECT_EQ(AM_STATUS_OK, am_mixer_push_frame(
                              mixer, "threshold", &first_30ms[0],
                              first_30ms.size()));

  std::vector<int16_t> one_block(kSamples10ms, -1);
  am_mix_output_t one_output = {
      "monitor", &one_block[0], one_block.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &one_output, 1));
  EXPECT_ALL_EQ(one_block, 0);

  EXPECT_EQ(AM_STATUS_INVALID_FRAME_SIZE,
            am_mixer_push_frame(mixer, "threshold", &first_30ms[0],
                                first_30ms.size() - 1));
  std::fill(one_block.begin(), one_block.end(), -1);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &one_output, 1));
  EXPECT_ALL_EQ(one_block, 0);

  std::vector<int16_t> fourth_block(kSamples10ms, 103);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_push_frame(
                              mixer, "threshold", &fourth_block[0],
                              fourth_block.size()));
  const int16_t first_cycle[] = {100, 101, 102, 103};
  for (size_t block = 0; block < 4; ++block) {
    std::fill(one_block.begin(), one_block.end(), -1);
    EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &one_output, 1));
    EXPECT_ALL_EQ(one_block, first_cycle[block]);
  }

  std::vector<int16_t> restart_10ms(kSamples10ms, 200);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_push_frame(
                              mixer, "threshold", &restart_10ms[0],
                              restart_10ms.size()));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &one_output, 1));
  EXPECT_ALL_EQ(one_block, 0);

  std::vector<int16_t> restart_30ms(kSamples10ms * 3);
  for (size_t block = 0; block < 3; ++block) {
    std::fill(restart_30ms.begin() + block * kSamples10ms,
              restart_30ms.begin() + (block + 1) * kSamples10ms,
              static_cast<int16_t>(201 + block));
  }
  EXPECT_EQ(AM_STATUS_OK, am_mixer_push_frame(
                              mixer, "threshold", &restart_30ms[0],
                              restart_30ms.size()));
  std::vector<int16_t> restarted(kSamples10ms * 4, -1);
  am_mix_output_t restarted_output = {
      "monitor", &restarted[0], restarted.size()};
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_mix(mixer, 40, &restarted_output, 1));
  for (size_t block = 0; block < 4; ++block) {
    ExpectBlockValue(restarted, block, kSamples10ms,
                     static_cast<int16_t>(200 + block));
  }
  am_mixer_destroy(mixer);
}

void TestReadySourcePadsLongMixThenReturnsToWaiting() {
  const size_t kSamples10ms = 80;
  am_config_t config = ThresholdConfig(40);
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "long"));

  std::vector<int16_t> frame(kSamples10ms * 4);
  for (size_t block = 0; block < 4; ++block) {
    std::fill(frame.begin() + block * kSamples10ms,
              frame.begin() + (block + 1) * kSamples10ms,
              static_cast<int16_t>(300 + block));
  }
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "long", &frame[0], frame.size()));

  std::vector<int16_t> first(kSamples10ms * 2, -1);
  am_mix_output_t first_output = {"monitor", &first[0], first.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 20, &first_output, 1));
  ExpectBlockValue(first, 0, kSamples10ms, 300);
  ExpectBlockValue(first, 1, kSamples10ms, 301);

  std::vector<int16_t> second(kSamples10ms * 4, -1);
  am_mix_output_t second_output = {"monitor", &second[0], second.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 40, &second_output, 1));
  const int16_t expected[] = {302, 303, 0, 0};
  for (size_t block = 0; block < 4; ++block) {
    ExpectBlockValue(second, block, kSamples10ms, expected[block]);
  }

  std::vector<int16_t> below_threshold(kSamples10ms, 400);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_push_frame(
                              mixer, "long", &below_threshold[0],
                              below_threshold.size()));
  std::vector<int16_t> final_output(kSamples10ms, -1);
  am_mix_output_t final_descriptor = {
      "monitor", &final_output[0], final_output.size()};
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_mix(mixer, 10, &final_descriptor, 1));
  EXPECT_ALL_EQ(final_output, 0);
  am_mixer_destroy(mixer);
}
```

- [ ] **Step 3: Add failing mixed-source, overflow, transaction, and remove/re-add tests**

Add these functions after the preceding tests:

```cpp
void TestReadyAndWaitingSourcesUseOneMixMinusSnapshot() {
  const size_t kSamples10ms = 80;
  am_config_t config = ThresholdConfig(40);
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "A"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "B"));

  std::vector<int16_t> a(kSamples10ms * 4, 100);
  std::vector<int16_t> b_waiting(kSamples10ms * 3, 200);
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "A", &a[0], a.size()));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_push_frame(
                              mixer, "B", &b_waiting[0], b_waiting.size()));

  std::vector<int16_t> out_a(kSamples10ms, -1);
  std::vector<int16_t> out_b(kSamples10ms, -1);
  std::vector<int16_t> monitor(kSamples10ms, -1);
  am_mix_output_t outputs[] = {
      {"A", &out_a[0], out_a.size()},
      {"B", &out_b[0], out_b.size()},
      {"monitor", &monitor[0], monitor.size()},
  };
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, outputs, 3));
  EXPECT_ALL_EQ(out_a, 0);
  EXPECT_ALL_EQ(out_b, 100);
  EXPECT_ALL_EQ(monitor, 100);

  std::vector<int16_t> b_fourth(kSamples10ms, 200);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_push_frame(
                              mixer, "B", &b_fourth[0], b_fourth.size()));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, outputs, 3));
  EXPECT_ALL_EQ(out_a, 200);
  EXPECT_ALL_EQ(out_b, 100);
  EXPECT_ALL_EQ(monitor, 300);
  am_mixer_destroy(mixer);
}

void TestThresholdOverflowAndInvalidMixPreserveSourceState() {
  const size_t kSamples10ms = 80;
  am_config_t config = ThresholdConfig(100);
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "overflow"));

  std::vector<int16_t> oversized(kSamples10ms * 12);
  for (size_t block = 0; block < 12; ++block) {
    std::fill(oversized.begin() + block * kSamples10ms,
              oversized.begin() + (block + 1) * kSamples10ms,
              static_cast<int16_t>(100 + block));
  }
  EXPECT_EQ(AM_STATUS_OK_DROPPED_OLD_DATA,
            am_mixer_push_frame(mixer, "overflow", &oversized[0],
                                oversized.size()));

  std::vector<int16_t> output(kSamples10ms, 0x1234);
  am_mix_output_t wrong_size = {"monitor", &output[0], output.size() - 1};
  EXPECT_EQ(AM_STATUS_INVALID_OUTPUT_SIZE,
            am_mixer_mix(mixer, 10, &wrong_size, 1));
  EXPECT_ALL_EQ(output, 0x1234);

  am_mix_output_t valid = {"monitor", &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &valid, 1));
  EXPECT_ALL_EQ(output, 102);

  EXPECT_EQ(AM_STATUS_OK, am_mixer_remove_source(mixer, "overflow"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "overflow"));
  std::vector<int16_t> below_threshold(kSamples10ms * 9, 500);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_push_frame(
                              mixer, "overflow", &below_threshold[0],
                              below_threshold.size()));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &valid, 1));
  EXPECT_ALL_EQ(output, 0);
  am_mixer_destroy(mixer);
}
```

Register all four functions in `RunTests` after the existing variable-duration tests.

- [ ] **Step 4: Make the C ABI smoke test exercise prebuffer retention**

Set its minimum to 20 ms:

```c
am_config_t config = {sizeof(am_config_t), 16000, 1, 100, 20};
```

After the first A/B/C pushes, replace the immediate value check with a waiting Mix, a zero-output check, a second set of pushes, and the original value-producing Mix:

```c
if (am_mixer_mix(mixer, 10, outputs, 2) != AM_STATUS_OK) {
  am_mixer_destroy(mixer);
  return 8;
}
for (sample = 0; sample < 160; ++sample) {
  if (output_a[sample] != 0 || output_b[sample] != 0) {
    am_mixer_destroy(mixer);
    return 9;
  }
}
if (am_mixer_push_frame(mixer, "A", frame_a, 160) != AM_STATUS_OK) {
  am_mixer_destroy(mixer);
  return 10;
}
if (am_mixer_push_frame(mixer, "B", frame_b, 160) != AM_STATUS_OK) {
  am_mixer_destroy(mixer);
  return 11;
}
if (am_mixer_push_frame(mixer, "C", frame_c, 160) != AM_STATUS_OK) {
  am_mixer_destroy(mixer);
  return 12;
}
if (am_mixer_mix(mixer, 10, outputs, 2) != AM_STATUS_OK) {
  am_mixer_destroy(mixer);
  return 13;
}
for (sample = 0; sample < 160; ++sample) {
  if (output_a[sample] != 500 || output_b[sample] != 400) {
    am_mixer_destroy(mixer);
    return 14;
  }
}
```

Replace the later removal checks with:

```c
if (am_mixer_remove_source(mixer, "A") != AM_STATUS_OK) {
  am_mixer_destroy(mixer);
  return 15;
}
if (am_mixer_remove_source(mixer, "B") != AM_STATUS_OK) {
  am_mixer_destroy(mixer);
  return 16;
}
if (am_mixer_remove_source(mixer, "C") != AM_STATUS_OK) {
  am_mixer_destroy(mixer);
  return 17;
}
```

- [ ] **Step 5: Add a deterministic threshold-crossing snapshot race**

Add this test to `tests/mixer_concurrency_test.cc` and register it in `RunTests`:

```cpp
void TestPushCrossingThresholdAfterSnapshotWaitsForNextMix() {
  audiomix::MixerConfig config = TestConfig();
  config.min_buffer_blocks = 2;
  audiomix::MixerCore mixer(config);
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("threshold"));

  std::vector<int16_t> first(kSamples10ms, 11);
  std::vector<int16_t> second(kSamples10ms, 22);
  EXPECT_EQ(AM_STATUS_OK,
            mixer.PushFrame("threshold", &first[0], first.size()));

  BlockingGate sources_locked;
  audiomix::MixerCoreTestHooks hooks = EmptyHooks();
  hooks.after_source_locks = &WaitAtHook;
  hooks.after_source_locks_context = &sources_locked;
  mixer.SetTestHooks(hooks);

  std::vector<int16_t> first_output(kSamples10ms, -1);
  am_mix_output_t first_descriptor = {
      "monitor", &first_output[0], first_output.size()};
  am_status_t mix_status = AM_STATUS_INTERNAL_ERROR;
  std::thread mix([&] {
    mix_status = mixer.Mix(10, &first_descriptor, 1);
  });
  const bool mix_arrived = sources_locked.WaitForArrivals(1);
  EXPECT_TRUE(mix_arrived);
  if (!mix_arrived) {
    sources_locked.Release();
    mix.join();
    return;
  }

  CallProgress push_progress;
  am_status_t push_status = AM_STATUS_INTERNAL_ERROR;
  std::thread push([&] {
    push_progress.MarkStarted();
    push_status = mixer.PushFrame("threshold", &second[0], second.size());
    push_progress.MarkCompleted();
  });
  EXPECT_TRUE(push_progress.WaitForStarted(1));
  EXPECT_EQ(0u, push_progress.completed());

  sources_locked.Release();
  mix.join();
  push.join();
  EXPECT_EQ(AM_STATUS_OK, mix_status);
  EXPECT_ALL_EQ(first_output, 0);
  EXPECT_EQ(AM_STATUS_OK, push_status);

  mixer.SetTestHooks(EmptyHooks());
  std::vector<int16_t> next_output(kSamples10ms * 2, -1);
  am_mix_output_t next_descriptor = {
      "monitor", &next_output[0], next_output.size()};
  EXPECT_EQ(AM_STATUS_OK,
            mixer.Mix(20, &next_descriptor, 1));
  ExpectBlock(next_output, 0, 11);
  ExpectBlock(next_output, 1, 22);
}
```

- [ ] **Step 6: Run the new tests to verify eager mixing fails**

```bash
cmake --build build --target mixer_api_test mixer_concurrency_test abi_smoke_test
ctest --test-dir build -R 'mixer_api|mixer_concurrency|abi_smoke' \
  --output-on-failure
```

Expected: the below-threshold calls expose or consume PCM instead of returning silence, so the new assertions fail.

- [ ] **Step 7: Add the readiness latch and Push transition**

Change `SourceState` to:

```cpp
struct SourceState {
  SourceState(size_t samples, size_t capacity)
      : active(true), ready_for_mix(false), queue(samples, capacity) {}

  bool active;
  bool ready_for_mix;
  std::mutex mutex;
  SourceQueue queue;
};
```

Replace the final return in `PushFrame` with:

```cpp
const bool dropped = source->queue.Push(samples, sample_count);
if (!source->ready_for_mix &&
    source->queue.size_blocks() >= config_.min_buffer_blocks) {
  source->ready_for_mix = true;
}
return dropped ? AM_STATUS_OK_DROPPED_OLD_DATA : AM_STATUS_OK;
```

- [ ] **Step 8: Gate Mix total, self subtraction, and consumption**

Skip waiting sources while building the total:

```cpp
for (SourceMap::iterator source_it = sources_.begin();
     source_it != sources_.end(); ++source_it) {
  if (!source_it->second->ready_for_mix) {
    continue;
  }
  const int16_t* const frame = source_it->second->queue.Peek(block);
  if (frame != NULL) {
    mix_engine_.AddToTotal(frame);
  }
}
```

Only subtract a ready matching source:

```cpp
SourceMap::iterator source_it = FindSource(&sources_, target_id);
if (source_it != sources_.end() &&
    source_it->second->ready_for_mix) {
  self = source_it->second->queue.Peek(block);
}
```

Replace unconditional source consumption with:

```cpp
for (SourceMap::iterator source_it = sources_.begin();
     source_it != sources_.end(); ++source_it) {
  SourceState* const source = source_it->second.get();
  if (!source->ready_for_mix) {
    continue;
  }
  source->queue.Consume(block_count);
  if (source->queue.size_blocks() == 0) {
    source->ready_for_mix = false;
  }
}
```

Do not alter validation order, limiter allocation rollback, or locking.

- [ ] **Step 9: Run behavior, concurrency, and ThreadSanitizer tests**

```bash
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cmake -S . -B build-tsan -DAUDIOMIX_BUILD_TESTS=ON \
  -DAUDIOMIX_SANITIZER=thread
cmake --build build-tsan --parallel --target mixer_concurrency_test
TSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir build-tsan -R '^mixer_concurrency_test$' \
  --output-on-failure
```

Expected: normal suite passes 8/8; TSan concurrency passes 1/1 without reports.

- [ ] **Step 10: Commit the state machine and regression coverage**

```bash
git add src/mixer_core.h src/mixer_core.cc tests/mixer_api_test.cc \
  tests/mixer_concurrency_test.cc tests/abi_smoke_test.c
git commit -m "feat: gate mixing on buffered source duration"
```

## Task 3: Document and Verify the Public Contract

**Files:**
- Modify: `README.md:43-89`

- [ ] **Step 1: Document the two buffer durations and latch behavior**

Add this contract near the existing queue description:

```markdown
`min_buffer_duration_ms` is a global per-source start/restart prebuffer
threshold. It must be a positive 10 ms multiple no greater than
`max_buffer_duration_ms`. A new source retains PCM without contributing to Mix
until its queue reaches the minimum. Once ready, it continues contributing even
below the threshold until a successful Mix exhausts its queue; only then must
it accumulate the minimum again.

Waiting sources are silent and are not consumed. If every source is waiting,
Mix still succeeds and produces silence. A ready source with less PCM than the
requested Mix duration contributes its available blocks followed by silence.
```

Also state that `struct_size` must equal `sizeof(am_config_t)` and that no old configuration layout is accepted.

- [ ] **Step 2: Run all C-facing and install-tree checks**

```bash
cmake --build build --parallel
ctest --test-dir build -R \
  'public_header_c|abi_smoke|install_smoke|mixer_api' \
  --output-on-failure
./build/mix_minus_example
```

Expected: all selected tests pass; the example prints target A first sample 500 and target B first sample 400.

- [ ] **Step 3: Commit the public documentation**

```bash
git add README.md
git commit -m "docs: explain source prebuffer threshold"
```

## Task 4: Final Regression and Distribution Verification

**Files:**
- Verify only; no source changes expected.

- [ ] **Step 1: Run a fresh Release build**

```bash
cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release \
  -DAUDIOMIX_BUILD_TESTS=ON
cmake --build build-release --parallel
ctest --test-dir build-release --output-on-failure
```

Expected: 8/8 tests pass, including install smoke and concurrency coverage.

- [ ] **Step 2: Run AddressSanitizer and UndefinedBehaviorSanitizer**

```bash
cmake -S . -B build-asan -DAUDIOMIX_BUILD_TESTS=ON \
  -DAUDIOMIX_SANITIZER=address
cmake --build build-asan --parallel
ctest --test-dir build-asan --output-on-failure

cmake -S . -B build-ubsan -DAUDIOMIX_BUILD_TESTS=ON \
  -DAUDIOMIX_SANITIZER=undefined
cmake --build build-ubsan --parallel
ctest --test-dir build-ubsan --output-on-failure
```

Expected: both suites pass 8/8 without sanitizer diagnostics.

- [ ] **Step 3: Re-run ThreadSanitizer**

```bash
cmake -S . -B build-tsan -DAUDIOMIX_BUILD_TESTS=ON \
  -DAUDIOMIX_SANITIZER=thread
cmake --build build-tsan --parallel --target mixer_concurrency_test
TSAN_OPTIONS=halt_on_error=1 \
  ctest --test-dir build-tsan -R '^mixer_concurrency_test$' \
  --output-on-failure
```

Expected: 1/1 passes without a race report.

- [ ] **Step 4: Audit ABI and dependency boundaries**

macOS:

```bash
nm -gU build-release/libaudiomix.dylib | awk '{print $3}'
```

Linux:

```bash
nm -D --defined-only build-release/libaudiomix.so | awk '{print $3}'
```

Expected: exactly the existing eight `am_` functions; adding a config field does not add an exported symbol.

Run:

```bash
if rg -n '#include [<"](api/|rtc_base/|absl/|modules/)' \
    include src third_party; then
  exit 1
fi
find build-release/install-smoke/prefix -type f -name '*.a' -print
git diff --check
git status --short
```

Expected: no forbidden includes, no static archive, no whitespace errors, and no uncommitted tracked changes.

- [ ] **Step 5: Review the acceptance mapping**

Confirm each requirement in `docs/superpowers/specs/2026-08-10-minimum-source-buffer-design.md` is backed by a named test from Task 1 or Task 2 and that CI will execute the normal and Linux TSan jobs after push.
