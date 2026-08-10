#include "audiomix/audiomix.h"

int main(void) {
  am_config_t config = {0};

  config.struct_size = sizeof(config);
  config.sample_rate_hz = 48000;
  config.channels = 2;
  config.max_buffer_duration_ms = 100;
  config.min_buffer_duration_ms = 10;

  return AM_STATUS_OK == 0 && config.channels == 2 ? 0 : 1;
}
