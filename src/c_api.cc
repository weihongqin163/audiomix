#include <cstddef>
#include <cstring>
#include <limits>
#include <memory>
#include <new>
#include <type_traits>

#include "audiomix/audiomix.h"
#include "mixer_core.h"

struct am_mixer {
  explicit am_mixer(const audiomix::MixerConfig& config)
      : implementation(new audiomix::MixerCore(config)) {}

  std::unique_ptr<audiomix::MixerCore> implementation;
};

namespace {

template <typename Function>
am_status_t InvokeStatus(const Function& function) {
  try {
    return function();
  } catch (const std::bad_alloc&) {
    return AM_STATUS_OUT_OF_MEMORY;
  } catch (...) {
    return AM_STATUS_INTERNAL_ERROR;
  }
}

template <typename Function>
const char* InvokeStatusString(const Function& function) {
  try {
    return function();
  } catch (...) {
    return "internal error";
  }
}

bool CheckedMultiply(size_t left, size_t right, size_t* result) {
  if (left != 0 && right > std::numeric_limits<size_t>::max() / left) {
    return false;
  }
  *result = left * right;
  return true;
}

bool IsSupportedRate(uint32_t sample_rate_hz) {
  return sample_rate_hz == 8000 || sample_rate_hz == 16000 ||
         sample_rate_hz == 32000 || sample_rate_hz == 48000;
}

am_status_t ValidateConfig(const am_config_t* config,
                           audiomix::MixerConfig* validated) {
  if (config == NULL) {
    return AM_STATUS_INVALID_ARGUMENT;
  }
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
  if (!CheckedMultiply(validated->sample_rate_hz / 100, validated->channels,
                       &validated->samples_10ms)) {
    return AM_STATUS_INVALID_ARGUMENT;
  }
  size_t storage_samples = 0;
  if (!CheckedMultiply(validated->samples_10ms,
                       validated->queue_capacity_blocks, &storage_samples)) {
    return AM_STATUS_INVALID_ARGUMENT;
  }
  return AM_STATUS_OK;
}

}  // namespace

extern "C" AM_API am_status_t am_mixer_create(const am_config_t* config,
                                              am_mixer_t** out_mixer) {
  return InvokeStatus([&]() -> am_status_t {
    if (out_mixer == NULL) {
      return AM_STATUS_INVALID_ARGUMENT;
    }
    *out_mixer = NULL;

    audiomix::MixerConfig validated;
    const am_status_t status = ValidateConfig(config, &validated);
    if (status != AM_STATUS_OK) {
      return status;
    }

    std::unique_ptr<am_mixer_t> mixer(new am_mixer_t(validated));
    *out_mixer = mixer.release();
    return AM_STATUS_OK;
  });
}

extern "C" AM_API void am_mixer_destroy(am_mixer_t* mixer) {
  if (mixer == NULL) {
    return;
  }
  try {
    delete mixer;
  } catch (...) {
  }
}

extern "C" AM_API am_status_t am_mixer_add_source(am_mixer_t* mixer,
                                                  const char* source_id) {
  return InvokeStatus([&]() -> am_status_t {
    if (mixer == NULL) {
      return AM_STATUS_INVALID_ARGUMENT;
    }
    return mixer->implementation->AddSource(source_id);
  });
}

extern "C" AM_API am_status_t am_mixer_push_frame(am_mixer_t* mixer,
                                                  const char* source_id,
                                                  const int16_t* samples,
                                                  size_t sample_count) {
  return InvokeStatus([&]() -> am_status_t {
    if (mixer == NULL) {
      return AM_STATUS_INVALID_ARGUMENT;
    }
    return mixer->implementation->PushFrame(source_id, samples, sample_count);
  });
}

extern "C" AM_API am_status_t am_mixer_mix(am_mixer_t* mixer,
                                           uint32_t duration_ms,
                                           am_mix_output_t* outputs,
                                           size_t output_count) {
  return InvokeStatus([&]() -> am_status_t {
    if (mixer == NULL) {
      return AM_STATUS_INVALID_ARGUMENT;
    }
    return mixer->implementation->Mix(duration_ms, outputs, output_count);
  });
}

extern "C" AM_API am_status_t am_mixer_remove_source(am_mixer_t* mixer,
                                                     const char* source_id) {
  return InvokeStatus([&]() -> am_status_t {
    if (mixer == NULL) {
      return AM_STATUS_INVALID_ARGUMENT;
    }
    return mixer->implementation->RemoveSource(source_id);
  });
}

extern "C" AM_API am_status_t am_mixer_required_samples(
    const am_mixer_t* mixer, uint32_t duration_ms, size_t* out_sample_count) {
  return InvokeStatus([&]() -> am_status_t {
    if (out_sample_count == NULL) {
      return AM_STATUS_INVALID_ARGUMENT;
    }
    *out_sample_count = 0;
    if (mixer == NULL) {
      return AM_STATUS_INVALID_ARGUMENT;
    }
    return mixer->implementation->RequiredSamples(duration_ms,
                                                  out_sample_count);
  });
}

extern "C" AM_API const char* am_status_string(am_status_t status) {
  return InvokeStatusString([&]() -> const char* {
    typedef std::underlying_type<am_status_t>::type StatusValue;
    StatusValue status_value = 0;
    std::memcpy(&status_value, &status, sizeof(status_value));
    switch (status_value) {
      case AM_STATUS_OK:
        return "ok";
      case AM_STATUS_OK_DROPPED_OLD_DATA:
        return "ok: dropped old data";
      case AM_STATUS_INVALID_ARGUMENT:
        return "invalid argument";
      case AM_STATUS_UNSUPPORTED_FORMAT:
        return "unsupported format";
      case AM_STATUS_ALREADY_EXISTS:
        return "already exists";
      case AM_STATUS_SOURCE_NOT_FOUND:
        return "source not found";
      case AM_STATUS_INVALID_FRAME_SIZE:
        return "invalid frame size";
      case AM_STATUS_INVALID_OUTPUT_SIZE:
        return "invalid output size";
      case AM_STATUS_DUPLICATE_OUTPUT_ID:
        return "duplicate output id";
      case AM_STATUS_BUSY:
        return "busy";
      case AM_STATUS_OUT_OF_MEMORY:
        return "out of memory";
      case AM_STATUS_INTERNAL_ERROR:
        return "internal error";
    }
    return "unknown status";
  });
}
