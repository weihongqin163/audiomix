#include "mixer_core.h"

#include <cstring>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace audiomix {
namespace {

bool CheckedMultiply(size_t left, size_t right, size_t* result) {
  if (left != 0 && right > std::numeric_limits<size_t>::max() / left) {
    return false;
  }
  *result = left * right;
  return true;
}

typedef std::map<std::string, std::shared_ptr<SourceState> > SourceMap;
typedef std::map<std::string,
                 std::unique_ptr<webrtc_limiter::Limiter> > LimiterMap;

SourceMap::iterator FindSource(SourceMap* sources, const char* id) {
  for (SourceMap::iterator source_it = sources->begin();
       source_it != sources->end(); ++source_it) {
    if (source_it->first.compare(id) == 0) {
      return source_it;
    }
  }
  return sources->end();
}

LimiterMap::iterator FindLimiter(LimiterMap* limiters, const char* id) {
  for (LimiterMap::iterator limiter_it = limiters->begin();
       limiter_it != limiters->end(); ++limiter_it) {
    if (limiter_it->first.compare(id) == 0) {
      return limiter_it;
    }
  }
  return limiters->end();
}

class MixGuard {
 public:
  explicit MixGuard(std::atomic<bool>* in_progress)
      : in_progress_(in_progress), entered_(false) {
    bool expected = false;
    entered_ = in_progress_->compare_exchange_strong(expected, true);
  }

  ~MixGuard() {
    if (entered_) {
      in_progress_->store(false);
    }
  }

  bool entered() const { return entered_; }

 private:
  MixGuard(const MixGuard&);
  MixGuard& operator=(const MixGuard&);

  std::atomic<bool>* in_progress_;
  bool entered_;
};

class AllSourceLock {
 public:
  explicit AllSourceLock(SourceMap* sources) : sources_(sources) {
    SourceMap::iterator source_it = sources_->begin();
    try {
      for (; source_it != sources_->end(); ++source_it) {
        source_it->second->mutex.lock();
      }
    } catch (...) {
      while (source_it != sources_->begin()) {
        --source_it;
        source_it->second->mutex.unlock();
      }
      throw;
    }
  }

  ~AllSourceLock() {
    for (SourceMap::reverse_iterator source_it = sources_->rbegin();
         source_it != sources_->rend(); ++source_it) {
      source_it->second->mutex.unlock();
    }
  }

 private:
  AllSourceLock(const AllSourceLock&);
  AllSourceLock& operator=(const AllSourceLock&);

  SourceMap* sources_;
};

class TargetStateRollback {
 public:
  explicit TargetStateRollback(LimiterMap* limiters)
      : limiters_(limiters), inserted_(), active_(true) {}

  ~TargetStateRollback() {
    if (!active_) {
      return;
    }
    for (std::vector<LimiterMap::iterator>::reverse_iterator limiter_it =
             inserted_.rbegin();
         limiter_it != inserted_.rend(); ++limiter_it) {
      limiters_->erase(*limiter_it);
    }
  }

  void Reserve(size_t count) { inserted_.reserve(count); }
  void Track(LimiterMap::iterator limiter) { inserted_.push_back(limiter); }
  void Dismiss() { active_ = false; }

 private:
  TargetStateRollback(const TargetStateRollback&);
  TargetStateRollback& operator=(const TargetStateRollback&);

  LimiterMap* limiters_;
  std::vector<LimiterMap::iterator> inserted_;
  bool active_;
};

}  // namespace

MixerCore::MixerCore(const MixerConfig& config)
    : config_(config),
      registry_mutex_(),
      sources_(),
      limiters_(),
      mix_engine_(config.sample_rate_hz / 100, config.channels),
      mix_in_progress_(false) {}

#if defined(AUDIOMIX_ENABLE_TEST_HOOKS)
void MixerCore::SetTestHooks(const MixerCoreTestHooks& hooks) {
  test_hooks_ = hooks;
}
#endif

am_status_t MixerCore::AddSource(const char* id) {
  if (id == NULL || id[0] == '\0') {
    return AM_STATUS_INVALID_ARGUMENT;
  }

  std::string copied_id(id);
  {
    std::lock_guard<std::mutex> registry_lock(registry_mutex_);
    if (sources_.find(copied_id) != sources_.end()) {
      return AM_STATUS_ALREADY_EXISTS;
    }
  }

  std::shared_ptr<SourceState> source(new SourceState(
      config_.samples_10ms, config_.queue_capacity_blocks));

  std::lock_guard<std::mutex> registry_lock(registry_mutex_);
  if (sources_.find(copied_id) != sources_.end()) {
    return AM_STATUS_ALREADY_EXISTS;
  }
  sources_.insert(
      std::make_pair(std::move(copied_id), std::move(source)));
  return AM_STATUS_OK;
}

am_status_t MixerCore::RemoveSource(const char* id) {
  if (id == NULL || id[0] == '\0') {
    return AM_STATUS_INVALID_ARGUMENT;
  }

  std::lock_guard<std::mutex> registry_lock(registry_mutex_);
  SourceMap::iterator source_it = FindSource(&sources_, id);
  LimiterMap::iterator limiter_it = FindLimiter(&limiters_, id);
  if (source_it == sources_.end()) {
    if (limiter_it != limiters_.end()) {
      limiters_.erase(limiter_it);
    }
    return AM_STATUS_OK;
  }

  const std::shared_ptr<SourceState> source = source_it->second;
  std::lock_guard<std::mutex> source_lock(source->mutex);
  source->active = false;
  sources_.erase(source_it);
  if (limiter_it != limiters_.end()) {
    limiters_.erase(limiter_it);
  }
  return AM_STATUS_OK;
}

am_status_t MixerCore::PushFrame(const char* id, const int16_t* samples,
                                 size_t sample_count) {
  if (id == NULL || id[0] == '\0') {
    return AM_STATUS_INVALID_ARGUMENT;
  }

  std::shared_ptr<SourceState> source;
  {
    std::lock_guard<std::mutex> registry_lock(registry_mutex_);
    for (std::map<std::string, std::shared_ptr<SourceState> >::const_iterator
             source_it = sources_.begin();
         source_it != sources_.end(); ++source_it) {
      if (source_it->first == id) {
        source = source_it->second;
        break;
      }
    }
  }
  if (!source) {
    return AM_STATUS_SOURCE_NOT_FOUND;
  }

#if defined(AUDIOMIX_ENABLE_TEST_HOOKS)
  if (test_hooks_.after_push_resolve != NULL) {
    test_hooks_.after_push_resolve(test_hooks_.after_push_resolve_context);
  }
#endif

  std::lock_guard<std::mutex> source_lock(source->mutex);
  if (!source->active) {
    return AM_STATUS_SOURCE_NOT_FOUND;
  }
  if (samples == NULL) {
    return AM_STATUS_INVALID_ARGUMENT;
  }
  if (sample_count == 0 || config_.samples_10ms == 0 ||
      sample_count % config_.samples_10ms != 0) {
    return AM_STATUS_INVALID_FRAME_SIZE;
  }
  size_t byte_count = 0;
  if (!CheckedMultiply(sample_count, sizeof(*samples), &byte_count) ||
      byte_count > std::numeric_limits<uintptr_t>::max()) {
    return AM_STATUS_INVALID_ARGUMENT;
  }
  const uintptr_t begin = reinterpret_cast<uintptr_t>(samples);
  if (begin > std::numeric_limits<uintptr_t>::max() -
                  static_cast<uintptr_t>(byte_count)) {
    return AM_STATUS_INVALID_ARGUMENT;
  }

  const bool dropped = source->queue.Push(samples, sample_count);
  if (!source->ready_for_mix &&
      source->queue.size_blocks() >= config_.min_buffer_blocks) {
    source->ready_for_mix = true;
  }
  return dropped ? AM_STATUS_OK_DROPPED_OLD_DATA : AM_STATUS_OK;
}

am_status_t MixerCore::ValidateMixRequest(uint32_t duration_ms,
                                          am_mix_output_t* outputs,
                                          size_t output_count,
                                          size_t* required_samples) const {
  *required_samples = 0;
  if (duration_ms == 0 || duration_ms % 10 != 0 || outputs == NULL ||
      output_count == 0) {
    return AM_STATUS_INVALID_ARGUMENT;
  }
  const size_t block_count = static_cast<size_t>(duration_ms / 10);
  if (!CheckedMultiply(block_count, config_.samples_10ms,
                       required_samples)) {
    return AM_STATUS_INVALID_ARGUMENT;
  }
  size_t required_bytes = 0;
  if (!CheckedMultiply(*required_samples, sizeof(int16_t), &required_bytes) ||
      required_bytes > std::numeric_limits<uintptr_t>::max()) {
    return AM_STATUS_INVALID_ARGUMENT;
  }

  for (size_t output = 0; output < output_count; ++output) {
    if (outputs[output].target_source_id == NULL ||
        outputs[output].target_source_id[0] == '\0' ||
        outputs[output].samples == NULL) {
      return AM_STATUS_INVALID_ARGUMENT;
    }
    if (outputs[output].sample_count != *required_samples) {
      return AM_STATUS_INVALID_OUTPUT_SIZE;
    }
    const uintptr_t begin =
        reinterpret_cast<uintptr_t>(outputs[output].samples);
    if (begin > std::numeric_limits<uintptr_t>::max() -
                    static_cast<uintptr_t>(required_bytes)) {
      return AM_STATUS_INVALID_ARGUMENT;
    }
  }

  for (size_t output = 0; output < output_count; ++output) {
    for (size_t prior = 0; prior < output; ++prior) {
      if (std::strcmp(outputs[prior].target_source_id,
                      outputs[output].target_source_id) == 0) {
        return AM_STATUS_DUPLICATE_OUTPUT_ID;
      }
    }
  }

  for (size_t output = 0; output < output_count; ++output) {
    const uintptr_t output_begin =
        reinterpret_cast<uintptr_t>(outputs[output].samples);
    const uintptr_t output_end =
        output_begin + static_cast<uintptr_t>(required_bytes);
    for (size_t prior = 0; prior < output; ++prior) {
      const uintptr_t prior_begin =
          reinterpret_cast<uintptr_t>(outputs[prior].samples);
      const uintptr_t prior_end =
          prior_begin + static_cast<uintptr_t>(required_bytes);
      if (output_begin < prior_end && prior_begin < output_end) {
        return AM_STATUS_INVALID_ARGUMENT;
      }
    }
  }
  return AM_STATUS_OK;
}

am_status_t MixerCore::Mix(uint32_t duration_ms, am_mix_output_t* outputs,
                           size_t output_count) {
  MixGuard mix_guard(&mix_in_progress_);
  if (!mix_guard.entered()) {
    return AM_STATUS_BUSY;
  }

#if defined(AUDIOMIX_ENABLE_TEST_HOOKS)
  if (test_hooks_.after_mix_guard != NULL) {
    test_hooks_.after_mix_guard(test_hooks_.after_mix_guard_context);
  }
#endif

  size_t required_sample_count = 0;
  const am_status_t validation_status = ValidateMixRequest(
      duration_ms, outputs, output_count, &required_sample_count);
  if (validation_status != AM_STATUS_OK) {
    return validation_status;
  }
  const size_t block_count = required_sample_count / config_.samples_10ms;

  std::lock_guard<std::mutex> registry_lock(registry_mutex_);
  size_t missing_limiter_count = 0;
  for (size_t output = 0; output < output_count; ++output) {
    if (FindLimiter(&limiters_, outputs[output].target_source_id) ==
        limiters_.end()) {
      ++missing_limiter_count;
    }
  }

  TargetStateRollback target_state_rollback(&limiters_);
  if (missing_limiter_count != 0) {
    target_state_rollback.Reserve(output_count);
    for (size_t output = 0; output < output_count; ++output) {
      const char* const target_id = outputs[output].target_source_id;
      if (FindLimiter(&limiters_, target_id) != limiters_.end()) {
        continue;
      }
      std::unique_ptr<webrtc_limiter::Limiter> limiter(
          new webrtc_limiter::Limiter(config_.sample_rate_hz / 100));
      const std::pair<LimiterMap::iterator, bool> inserted =
          limiters_.insert(std::make_pair(std::string(target_id),
                                          std::move(limiter)));
      if (inserted.second) {
        target_state_rollback.Track(inserted.first);
      }
    }
  }

  AllSourceLock source_locks(&sources_);
#if defined(AUDIOMIX_ENABLE_TEST_HOOKS)
  if (test_hooks_.after_source_locks != NULL) {
    test_hooks_.after_source_locks(test_hooks_.after_source_locks_context);
  }
#endif
  target_state_rollback.Dismiss();
  for (size_t block = 0; block < block_count; ++block) {
    mix_engine_.ClearTotal();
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

    for (size_t output = 0; output < output_count; ++output) {
      const char* const target_id = outputs[output].target_source_id;
      const int16_t* self = NULL;
      SourceMap::iterator source_it = FindSource(&sources_, target_id);
      if (source_it != sources_.end() &&
          source_it->second->ready_for_mix) {
        self = source_it->second->queue.Peek(block);
      }
      LimiterMap::iterator limiter_it = FindLimiter(&limiters_, target_id);
      mix_engine_.RenderTarget(
          self, limiter_it->second.get(),
          outputs[output].samples + block * config_.samples_10ms);
    }
  }

  for (SourceMap::iterator source_it = sources_.begin();
       source_it != sources_.end(); ++source_it) {
    if (!source_it->second->ready_for_mix) {
      continue;
    }
    source_it->second->queue.Consume(block_count);
    if (source_it->second->queue.size_blocks() == 0) {
      source_it->second->ready_for_mix = false;
    }
  }
  return AM_STATUS_OK;
}

am_status_t MixerCore::RequiredSamples(uint32_t duration_ms, size_t* out) const {
  if (out == NULL) {
    return AM_STATUS_INVALID_ARGUMENT;
  }
  *out = 0;
  if (duration_ms == 0 || duration_ms % 10 != 0) {
    return AM_STATUS_INVALID_ARGUMENT;
  }

  const size_t blocks = static_cast<size_t>(duration_ms / 10);
  if (!CheckedMultiply(blocks, config_.samples_10ms, out)) {
    return AM_STATUS_INVALID_ARGUMENT;
  }
  return AM_STATUS_OK;
}

}  // namespace audiomix
