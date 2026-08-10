#include "audiomix/audiomix.h"

struct am_mixer {
  void* implementation;
};

extern "C" AM_API am_status_t am_mixer_create(const am_config_t*,
                                               am_mixer_t**) {
  try {
    return AM_STATUS_INTERNAL_ERROR;
  } catch (...) {
    return AM_STATUS_INTERNAL_ERROR;
  }
}

extern "C" AM_API void am_mixer_destroy(am_mixer_t*) {
  try {
  } catch (...) {
  }
}

extern "C" AM_API am_status_t am_mixer_add_source(am_mixer_t*, const char*) {
  try {
    return AM_STATUS_INTERNAL_ERROR;
  } catch (...) {
    return AM_STATUS_INTERNAL_ERROR;
  }
}

extern "C" AM_API am_status_t am_mixer_push_frame(am_mixer_t*, const char*,
                                                   const int16_t*, size_t) {
  try {
    return AM_STATUS_INTERNAL_ERROR;
  } catch (...) {
    return AM_STATUS_INTERNAL_ERROR;
  }
}

extern "C" AM_API am_status_t am_mixer_mix(am_mixer_t*, uint32_t,
                                            am_mix_output_t*, size_t) {
  try {
    return AM_STATUS_INTERNAL_ERROR;
  } catch (...) {
    return AM_STATUS_INTERNAL_ERROR;
  }
}

extern "C" AM_API am_status_t am_mixer_remove_source(am_mixer_t*,
                                                      const char*) {
  try {
    return AM_STATUS_INTERNAL_ERROR;
  } catch (...) {
    return AM_STATUS_INTERNAL_ERROR;
  }
}

extern "C" AM_API am_status_t am_mixer_required_samples(const am_mixer_t*,
                                                         uint32_t, size_t*) {
  try {
    return AM_STATUS_INTERNAL_ERROR;
  } catch (...) {
    return AM_STATUS_INTERNAL_ERROR;
  }
}

extern "C" AM_API const char* am_status_string(am_status_t status) {
  switch (status) {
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
}
