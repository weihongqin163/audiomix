#ifndef AUDIOMIX_SRC_MIXER_CORE_H_
#define AUDIOMIX_SRC_MIXER_CORE_H_

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>

#include "audiomix/audiomix.h"
#include "mix_engine.h"
#include "source_queue.h"

namespace audiomix {

struct MixerConfig {
  size_t sample_rate_hz;
  size_t channels;
  size_t samples_10ms;
  size_t queue_capacity_blocks;
  size_t min_buffer_blocks;
};

struct SourceState {
  SourceState(size_t samples, size_t capacity)
      : active(true), ready_for_mix(false), queue(samples, capacity) {}

  bool active;
  bool ready_for_mix;
  std::mutex mutex;
  SourceQueue queue;
};

#if defined(AUDIOMIX_ENABLE_TEST_HOOKS)
typedef void (*MixerCoreTestHook)(void* context);

struct MixerCoreTestHooks {
  MixerCoreTestHook after_push_resolve;
  void* after_push_resolve_context;
  MixerCoreTestHook after_mix_guard;
  void* after_mix_guard_context;
  MixerCoreTestHook after_source_locks;
  void* after_source_locks_context;
};
#endif

class MixerCore {
 public:
  explicit MixerCore(const MixerConfig& config);

  am_status_t AddSource(const char* id);
  am_status_t RemoveSource(const char* id);
  am_status_t PushFrame(const char* id, const int16_t* samples,
                        size_t sample_count);
  am_status_t Mix(uint32_t duration_ms, am_mix_output_t* outputs,
                  size_t output_count);
  am_status_t RequiredSamples(uint32_t duration_ms, size_t* out) const;
#if defined(AUDIOMIX_ENABLE_TEST_HOOKS)
  void SetTestHooks(const MixerCoreTestHooks& hooks);
#endif

 private:
  am_status_t ValidateMixRequest(uint32_t duration_ms,
                                 am_mix_output_t* outputs,
                                 size_t output_count,
                                 size_t* required_samples) const;

  MixerConfig config_;
  mutable std::mutex registry_mutex_;
  std::map<std::string, std::shared_ptr<SourceState> > sources_;
  std::map<std::string, std::unique_ptr<webrtc_limiter::Limiter> > limiters_;
  MixEngine mix_engine_;
  std::atomic<bool> mix_in_progress_;
#if defined(AUDIOMIX_ENABLE_TEST_HOOKS)
  MixerCoreTestHooks test_hooks_ = {};
#endif
};

}  // namespace audiomix

#endif  // AUDIOMIX_SRC_MIXER_CORE_H_
