#include "mixer_core.h"

#include <cstdint>
#include <limits>
#include <utility>

namespace audiomix {
namespace {

bool CheckedMultiply(size_t left, size_t right, size_t* result) {
  if (left != 0 && right > std::numeric_limits<size_t>::max() / left) {
    return false;
  }
  *result = left * right;
  return true;
}

}  // namespace

MixerCore::MixerCore(const MixerConfig& config) : config_(config) {}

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
  std::map<std::string, std::shared_ptr<SourceState> >::iterator source_it =
      sources_.find(id);
  if (source_it == sources_.end()) {
    return AM_STATUS_OK;
  }

  const std::shared_ptr<SourceState> source = source_it->second;
  std::lock_guard<std::mutex> source_lock(source->mutex);
  source->active = false;
  sources_.erase(source_it);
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

  return source->queue.Push(samples, sample_count)
             ? AM_STATUS_OK_DROPPED_OLD_DATA
             : AM_STATUS_OK;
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
