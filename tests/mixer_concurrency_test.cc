#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <thread>
#include <vector>

#include "src/mixer_core.h"
#include "tests/test_harness.h"

namespace {

const size_t kSamples10ms = 80;
const std::chrono::seconds kTimeout(5);

audiomix::MixerConfig TestConfig() {
  audiomix::MixerConfig config = {8000, 1, kSamples10ms, 20, 1};
  return config;
}

class BlockingGate {
 public:
  BlockingGate() : arrivals_(0), released_(false) {}
  ~BlockingGate() { Release(); }

  void ArriveAndWait() {
    std::unique_lock<std::mutex> lock(mutex_);
    ++arrivals_;
    condition_.notify_all();
    condition_.wait(lock, [this] { return released_; });
  }

  bool WaitForArrivals(size_t count) {
    std::unique_lock<std::mutex> lock(mutex_);
    return condition_.wait_for(lock, kTimeout,
                               [this, count] { return arrivals_ >= count; });
  }

  void Release() {
    std::lock_guard<std::mutex> lock(mutex_);
    released_ = true;
    condition_.notify_all();
  }

 private:
  BlockingGate(const BlockingGate&);
  BlockingGate& operator=(const BlockingGate&);

  std::mutex mutex_;
  std::condition_variable condition_;
  size_t arrivals_;
  bool released_;
};

class CallProgress {
 public:
  CallProgress() : started_(0), completed_(0) {}

  void MarkStarted() {
    std::lock_guard<std::mutex> lock(mutex_);
    ++started_;
    condition_.notify_all();
  }

  void MarkCompleted() {
    std::lock_guard<std::mutex> lock(mutex_);
    ++completed_;
    condition_.notify_all();
  }

  bool WaitForStarted(size_t count) {
    std::unique_lock<std::mutex> lock(mutex_);
    return condition_.wait_for(lock, kTimeout,
                               [this, count] { return started_ >= count; });
  }

  bool WaitForCompleted(size_t count) {
    std::unique_lock<std::mutex> lock(mutex_);
    return condition_.wait_for(lock, kTimeout,
                               [this, count] { return completed_ >= count; });
  }

  size_t completed() {
    std::lock_guard<std::mutex> lock(mutex_);
    return completed_;
  }

 private:
  CallProgress(const CallProgress&);
  CallProgress& operator=(const CallProgress&);

  std::mutex mutex_;
  std::condition_variable condition_;
  size_t started_;
  size_t completed_;
};

void WaitAtHook(void* context) {
  static_cast<BlockingGate*>(context)->ArriveAndWait();
}

audiomix::MixerCoreTestHooks EmptyHooks() {
  audiomix::MixerCoreTestHooks hooks = {};
  return hooks;
}

void ExpectBlock(const std::vector<int16_t>& samples, size_t block,
                 int16_t expected) {
  const size_t offset = block * kSamples10ms;
  for (size_t sample = 0; sample < kSamples10ms; ++sample) {
    EXPECT_EQ(expected, samples[offset + sample]);
  }
}

void TestDifferentSourceProducersPreserveEveryBlock() {
  audiomix::MixerCore mixer(TestConfig());
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("A"));
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("B"));

  std::vector<int16_t> a(kSamples10ms * 2, 100);
  std::fill(a.begin() + kSamples10ms, a.end(), 101);
  std::vector<int16_t> b(kSamples10ms * 2, 200);
  std::fill(b.begin() + kSamples10ms, b.end(), 201);
  BlockingGate start;
  am_status_t status_a = AM_STATUS_INTERNAL_ERROR;
  am_status_t status_b = AM_STATUS_INTERNAL_ERROR;
  std::thread producer_a([&] {
    start.ArriveAndWait();
    status_a = mixer.PushFrame("A", &a[0], a.size());
  });
  std::thread producer_b([&] {
    start.ArriveAndWait();
    status_b = mixer.PushFrame("B", &b[0], b.size());
  });

  EXPECT_TRUE(start.WaitForArrivals(2));
  start.Release();
  producer_a.join();
  producer_b.join();
  EXPECT_EQ(AM_STATUS_OK, status_a);
  EXPECT_EQ(AM_STATUS_OK, status_b);

  std::vector<int16_t> output(kSamples10ms * 2, -1);
  am_mix_output_t descriptor = {"monitor", &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_OK, mixer.Mix(20, &descriptor, 1));
  ExpectBlock(output, 0, 300);
  ExpectBlock(output, 1, 302);
}

void TestSameSourceProducersPreserveEitherCompleteOrder() {
  audiomix::MixerCore mixer(TestConfig());
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("shared"));

  std::vector<int16_t> first(kSamples10ms, 111);
  std::vector<int16_t> second(kSamples10ms, 222);
  BlockingGate start;
  am_status_t first_status = AM_STATUS_INTERNAL_ERROR;
  am_status_t second_status = AM_STATUS_INTERNAL_ERROR;
  std::thread first_producer([&] {
    start.ArriveAndWait();
    first_status = mixer.PushFrame("shared", &first[0], first.size());
  });
  std::thread second_producer([&] {
    start.ArriveAndWait();
    second_status = mixer.PushFrame("shared", &second[0], second.size());
  });

  EXPECT_TRUE(start.WaitForArrivals(2));
  start.Release();
  first_producer.join();
  second_producer.join();
  EXPECT_EQ(AM_STATUS_OK, first_status);
  EXPECT_EQ(AM_STATUS_OK, second_status);

  std::vector<int16_t> output(kSamples10ms * 2, -1);
  am_mix_output_t descriptor = {"monitor", &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_OK, mixer.Mix(20, &descriptor, 1));
  const int16_t block_0 = output[0];
  const int16_t block_1 = output[kSamples10ms];
  EXPECT_TRUE((block_0 == 111 && block_1 == 222) ||
              (block_0 == 222 && block_1 == 111));
  ExpectBlock(output, 0, block_0);
  ExpectBlock(output, 1, block_1);
}

void TestSecondMixReturnsBusyWithoutChangingData() {
  audiomix::MixerCore mixer(TestConfig());
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("A"));
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("B"));
  std::vector<int16_t> frame_a(kSamples10ms * 10, 100);
  std::vector<int16_t> frame_b(kSamples10ms * 10, 200);
  EXPECT_EQ(AM_STATUS_OK, mixer.PushFrame("A", &frame_a[0], frame_a.size()));
  EXPECT_EQ(AM_STATUS_OK, mixer.PushFrame("B", &frame_b[0], frame_b.size()));

  BlockingGate mix_entered;
  audiomix::MixerCoreTestHooks hooks = EmptyHooks();
  hooks.after_mix_guard = &WaitAtHook;
  hooks.after_mix_guard_context = &mix_entered;
  mixer.SetTestHooks(hooks);

  std::vector<int16_t> first_monitor(kSamples10ms * 10, -11);
  std::vector<int16_t> first_a(kSamples10ms * 10, -12);
  std::vector<int16_t> first_b(kSamples10ms * 10, -13);
  am_mix_output_t first_descriptors[] = {
      {"monitor", &first_monitor[0], first_monitor.size()},
      {"A", &first_a[0], first_a.size()},
      {"B", &first_b[0], first_b.size()},
  };
  std::vector<int16_t> second_monitor(kSamples10ms * 10, -21);
  std::vector<int16_t> second_a(kSamples10ms * 10, -22);
  std::vector<int16_t> second_b(kSamples10ms * 10, -23);
  am_mix_output_t second_descriptors[] = {
      {"monitor", &second_monitor[0], second_monitor.size()},
      {"A", &second_a[0], second_a.size()},
      {"B", &second_b[0], second_b.size()},
  };
  am_status_t first_status = AM_STATUS_INTERNAL_ERROR;
  std::thread first_mix(
      [&] { first_status = mixer.Mix(100, first_descriptors, 3); });

  const bool mix_arrived = mix_entered.WaitForArrivals(1);
  EXPECT_TRUE(mix_arrived);
  if (!mix_arrived) {
    mix_entered.Release();
    first_mix.join();
    return;
  }
  const am_status_t second_status = mixer.Mix(100, second_descriptors, 3);
  EXPECT_ALL_EQ(first_monitor, -11);
  EXPECT_ALL_EQ(first_a, -12);
  EXPECT_ALL_EQ(first_b, -13);
  EXPECT_ALL_EQ(second_monitor, -21);
  EXPECT_ALL_EQ(second_a, -22);
  EXPECT_ALL_EQ(second_b, -23);

  mix_entered.Release();
  first_mix.join();
  EXPECT_TRUE(
      (first_status == AM_STATUS_OK && second_status == AM_STATUS_BUSY) ||
      (first_status == AM_STATUS_BUSY && second_status == AM_STATUS_OK));

  EXPECT_EQ(AM_STATUS_OK, first_status);
  EXPECT_ALL_EQ(first_monitor, 300);
  EXPECT_ALL_EQ(first_a, 200);
  EXPECT_ALL_EQ(first_b, 100);
  EXPECT_EQ(AM_STATUS_BUSY, second_status);
  EXPECT_ALL_EQ(second_monitor, -21);
  EXPECT_ALL_EQ(second_a, -22);
  EXPECT_ALL_EQ(second_b, -23);
}

void TestRemoveInvalidatesRetainedPushAndResetsSourceState() {
  audiomix::MixerCore mixer(TestConfig());
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("A"));
  std::vector<int16_t> old_frame(kSamples10ms, 444);
  EXPECT_EQ(AM_STATUS_OK,
            mixer.PushFrame("A", &old_frame[0], old_frame.size()));

  BlockingGate push_resolved;
  audiomix::MixerCoreTestHooks hooks = EmptyHooks();
  hooks.after_push_resolve = &WaitAtHook;
  hooks.after_push_resolve_context = &push_resolved;
  mixer.SetTestHooks(hooks);

  std::vector<int16_t> late_frame(kSamples10ms, 555);
  am_status_t late_push_status = AM_STATUS_INTERNAL_ERROR;
  std::thread late_push([&] {
    late_push_status = mixer.PushFrame("A", &late_frame[0], late_frame.size());
  });
  EXPECT_TRUE(push_resolved.WaitForArrivals(1));

  CallProgress remove_progress;
  am_status_t remove_status = AM_STATUS_INTERNAL_ERROR;
  std::thread remove([&] {
    remove_progress.MarkStarted();
    remove_status = mixer.RemoveSource("A");
    remove_progress.MarkCompleted();
  });
  EXPECT_TRUE(remove_progress.WaitForStarted(1));
  const bool removed_before_release = remove_progress.WaitForCompleted(1);
  EXPECT_TRUE(removed_before_release);

  am_status_t readd_status = AM_STATUS_INTERNAL_ERROR;
  if (removed_before_release) {
    remove.join();
    readd_status = mixer.AddSource("A");
  }
  push_resolved.Release();
  late_push.join();
  if (!removed_before_release) {
    remove.join();
    readd_status = mixer.AddSource("A");
  }
  EXPECT_EQ(AM_STATUS_OK, remove_status);
  EXPECT_EQ(AM_STATUS_OK, readd_status);
  EXPECT_EQ(AM_STATUS_SOURCE_NOT_FOUND, late_push_status);
  mixer.SetTestHooks(EmptyHooks());

  std::vector<int16_t> empty_output(kSamples10ms, -1);
  am_mix_output_t empty_descriptor = {"empty-monitor", &empty_output[0],
                                      empty_output.size()};
  EXPECT_EQ(AM_STATUS_OK, mixer.Mix(10, &empty_descriptor, 1));
  EXPECT_ALL_EQ(empty_output, 0);

  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("high-a"));
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("high-b"));
  std::vector<int16_t> high_frame(kSamples10ms * 7, 16384);
  EXPECT_EQ(AM_STATUS_OK,
            mixer.PushFrame("high-a", &high_frame[0], high_frame.size()));
  EXPECT_EQ(AM_STATUS_OK,
            mixer.PushFrame("high-b", &high_frame[0], high_frame.size()));

  std::vector<int16_t> warm_output(kSamples10ms * 6, 0);
  am_mix_output_t warm_descriptor = {"A", &warm_output[0], warm_output.size()};
  EXPECT_EQ(AM_STATUS_OK, mixer.Mix(60, &warm_descriptor, 1));
  bool attenuated = false;
  for (size_t sample = warm_output.size() - kSamples10ms;
       sample < warm_output.size(); ++sample) {
    if (warm_output[sample] < 32767) {
      attenuated = true;
    }
  }
  EXPECT_TRUE(attenuated);

  EXPECT_EQ(AM_STATUS_OK, mixer.RemoveSource("A"));
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("A"));
  std::vector<int16_t> reset_output(kSamples10ms, 0);
  std::vector<int16_t> fresh_output(kSamples10ms, 0);
  am_mix_output_t reset_descriptors[] = {
      {"A", &reset_output[0], reset_output.size()},
      {"fresh-target", &fresh_output[0], fresh_output.size()},
  };
  EXPECT_EQ(AM_STATUS_OK, mixer.Mix(10, reset_descriptors, 2));
  for (size_t sample = 0; sample < kSamples10ms; ++sample) {
    EXPECT_EQ(fresh_output[sample], reset_output[sample]);
  }
}

void TestAddAndRemoveWaitForStableMixSnapshot() {
  audiomix::MixerCore mixer(TestConfig());
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("keep"));
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("remove"));
  std::vector<int16_t> keep_frame(kSamples10ms, 100);
  std::vector<int16_t> remove_frame(kSamples10ms, 200);
  EXPECT_EQ(AM_STATUS_OK,
            mixer.PushFrame("keep", &keep_frame[0], keep_frame.size()));
  EXPECT_EQ(AM_STATUS_OK,
            mixer.PushFrame("remove", &remove_frame[0], remove_frame.size()));

  BlockingGate sources_locked;
  audiomix::MixerCoreTestHooks hooks = EmptyHooks();
  hooks.after_source_locks = &WaitAtHook;
  hooks.after_source_locks_context = &sources_locked;
  mixer.SetTestHooks(hooks);

  std::vector<int16_t> first_output(kSamples10ms, -1);
  am_mix_output_t first_descriptor = {"monitor", &first_output[0],
                                      first_output.size()};
  am_status_t mix_status = AM_STATUS_INTERNAL_ERROR;
  std::thread mix([&] { mix_status = mixer.Mix(10, &first_descriptor, 1); });
  EXPECT_TRUE(sources_locked.WaitForArrivals(1));

  CallProgress registry_calls;
  am_status_t add_status = AM_STATUS_INTERNAL_ERROR;
  am_status_t remove_status = AM_STATUS_INTERNAL_ERROR;
  std::thread add([&] {
    registry_calls.MarkStarted();
    add_status = mixer.AddSource("added");
    registry_calls.MarkCompleted();
  });
  std::thread remove([&] {
    registry_calls.MarkStarted();
    remove_status = mixer.RemoveSource("remove");
    registry_calls.MarkCompleted();
  });
  EXPECT_TRUE(registry_calls.WaitForStarted(2));
  EXPECT_EQ(0u, registry_calls.completed());

  sources_locked.Release();
  mix.join();
  add.join();
  remove.join();
  EXPECT_EQ(AM_STATUS_OK, mix_status);
  EXPECT_EQ(AM_STATUS_OK, add_status);
  EXPECT_EQ(AM_STATUS_OK, remove_status);
  EXPECT_ALL_EQ(first_output, 300);

  mixer.SetTestHooks(EmptyHooks());
  std::vector<int16_t> added_frame(kSamples10ms, 400);
  EXPECT_EQ(AM_STATUS_OK,
            mixer.PushFrame("keep", &keep_frame[0], keep_frame.size()));
  EXPECT_EQ(AM_STATUS_OK,
            mixer.PushFrame("added", &added_frame[0], added_frame.size()));
  std::vector<int16_t> second_output(kSamples10ms, -1);
  am_mix_output_t second_descriptor = {"next-monitor", &second_output[0],
                                       second_output.size()};
  EXPECT_EQ(AM_STATUS_OK, mixer.Mix(10, &second_descriptor, 1));
  EXPECT_ALL_EQ(second_output, 500);
}

void TestPushCrossingThresholdAfterSnapshotWaitsForNextMix() {
  audiomix::MixerConfig config = TestConfig();
  config.min_buffer_blocks = 2;
  audiomix::MixerCore mixer(config);
  EXPECT_EQ(AM_STATUS_OK, mixer.AddSource("threshold"));
  std::vector<int16_t> first(kSamples10ms, 11);
  EXPECT_EQ(AM_STATUS_OK,
            mixer.PushFrame("threshold", &first[0], first.size()));

  BlockingGate sources_locked;
  audiomix::MixerCoreTestHooks hooks = EmptyHooks();
  hooks.after_source_locks = &WaitAtHook;
  hooks.after_source_locks_context = &sources_locked;
  mixer.SetTestHooks(hooks);

  std::vector<int16_t> first_output(kSamples10ms, -1);
  am_mix_output_t first_descriptor = {"monitor", &first_output[0],
                                      first_output.size()};
  am_status_t mix_status = AM_STATUS_INTERNAL_ERROR;
  std::thread mix(
      [&] { mix_status = mixer.Mix(10, &first_descriptor, 1); });
  const bool mix_arrived = sources_locked.WaitForArrivals(1);
  EXPECT_TRUE(mix_arrived);
  if (!mix_arrived) {
    sources_locked.Release();
    mix.join();
    mixer.SetTestHooks(EmptyHooks());
    return;
  }

  std::vector<int16_t> second(kSamples10ms, 22);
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
  am_mix_output_t next_descriptor = {"monitor", &next_output[0],
                                     next_output.size()};
  EXPECT_EQ(AM_STATUS_OK, mixer.Mix(20, &next_descriptor, 1));
  ExpectBlock(next_output, 0, 11);
  ExpectBlock(next_output, 1, 22);
}

void RunTests() {
  TestDifferentSourceProducersPreserveEveryBlock();
  TestSameSourceProducersPreserveEitherCompleteOrder();
  TestSecondMixReturnsBusyWithoutChangingData();
  TestRemoveInvalidatesRetainedPushAndResetsSourceState();
  TestAddAndRemoveWaitForStableMixSnapshot();
  TestPushCrossingThresholdAfterSnapshotWaitsForNextMix();
}

}  // namespace

TEST_MAIN()
