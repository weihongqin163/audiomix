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
  uint32_t min_buffer_duration_ms;
} am_config_t;

typedef struct am_mix_output {
  const char* target_source_id;
  int16_t* samples;
  size_t sample_count;
} am_mix_output_t;

AM_API am_status_t am_mixer_create(const am_config_t* config,
                                   am_mixer_t** out_mixer);
AM_API void am_mixer_destroy(am_mixer_t* mixer);
AM_API am_status_t am_mixer_add_source(am_mixer_t* mixer,
                                       const char* source_id);
AM_API am_status_t am_mixer_push_frame(am_mixer_t* mixer,
                                       const char* source_id,
                                       const int16_t* samples,
                                       size_t sample_count);
AM_API am_status_t am_mixer_mix(am_mixer_t* mixer,
                                uint32_t duration_ms,
                                am_mix_output_t* outputs,
                                size_t output_count);
AM_API am_status_t am_mixer_remove_source(am_mixer_t* mixer,
                                          const char* source_id);
AM_API am_status_t am_mixer_required_samples(const am_mixer_t* mixer,
                                             uint32_t duration_ms,
                                             size_t* out_sample_count);
AM_API const char* am_status_string(am_status_t status);

#ifdef __cplusplus
}
#endif

#endif  // AUDIOMIX_AUDIOMIX_H_
