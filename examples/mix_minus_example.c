#include <stdio.h>

#include "audiomix/audiomix.h"

static int CheckStatus(const char* operation, am_status_t status) {
  if (status == AM_STATUS_OK) {
    return 1;
  }
  fprintf(stderr, "%s: %s\n", operation, am_status_string(status));
  return 0;
}

static int CheckPushStatus(const char* source_id, am_status_t status) {
  if (status == AM_STATUS_OK || status == AM_STATUS_OK_DROPPED_OLD_DATA) {
    return 1;
  }
  fprintf(stderr, "push %s: %s\n", source_id, am_status_string(status));
  return 0;
}

int main(void) {
  am_config_t config = {sizeof(am_config_t), 16000, 1, 100, 10};
  am_mixer_t* mixer = NULL;
  int16_t frame_a[160];
  int16_t frame_b[160];
  int16_t frame_c[160];
  int16_t output_a[160];
  int16_t output_b[160];
  am_mix_output_t outputs[2] = {
      {"A", output_a, 160},
      {"B", output_b, 160},
  };
  am_status_t mix_status = AM_STATUS_INTERNAL_ERROR;
  size_t sample = 0;
  size_t target = 0;
  int result = 1;

  if (!CheckStatus("create mixer", am_mixer_create(&config, &mixer))) {
    return result;
  }
  if (!CheckStatus("add A", am_mixer_add_source(mixer, "A")) ||
      !CheckStatus("add B", am_mixer_add_source(mixer, "B")) ||
      !CheckStatus("add C", am_mixer_add_source(mixer, "C"))) {
    goto cleanup;
  }

  for (sample = 0; sample < 160; ++sample) {
    frame_a[sample] = 100;
    frame_b[sample] = 200;
    frame_c[sample] = 300;
  }
  if (!CheckPushStatus("A", am_mixer_push_frame(mixer, "A", frame_a, 160)) ||
      !CheckPushStatus("B", am_mixer_push_frame(mixer, "B", frame_b, 160)) ||
      !CheckPushStatus("C", am_mixer_push_frame(mixer, "C", frame_c, 160))) {
    goto cleanup;
  }

  mix_status = am_mixer_mix(mixer, 10, outputs, 2);
  if (!CheckStatus("mix", mix_status)) {
    goto cleanup;
  }
  for (target = 0; target < 2; ++target) {
    printf("target=%s status=%s first_sample=%d\n",
           outputs[target].target_source_id, am_status_string(mix_status),
           (int)outputs[target].samples[0]);
  }

  if (!CheckStatus("remove A", am_mixer_remove_source(mixer, "A")) ||
      !CheckStatus("remove B", am_mixer_remove_source(mixer, "B")) ||
      !CheckStatus("remove C", am_mixer_remove_source(mixer, "C"))) {
    goto cleanup;
  }
  result = 0;

cleanup:
  am_mixer_destroy(mixer);
  return result;
}
