#include <string.h>

#include "audiomix/audiomix.h"

int main(void) {
  am_config_t config = {sizeof(am_config_t), 16000, 1, 100, 10};
  am_mixer_t* mixer = NULL;

  if (strcmp(am_status_string(AM_STATUS_OK), "ok") != 0) {
    return 1;
  }
  if (strcmp(am_status_string((am_status_t)12345), "unknown status") != 0) {
    return 2;
  }
  if (am_mixer_create(&config, &mixer) != AM_STATUS_OK) {
    return 3;
  }
  if (mixer == NULL) {
    return 4;
  }

  am_mixer_destroy(mixer);
  am_mixer_destroy(NULL);
  return 0;
}
