#include "audiomix/audiomix.h"

int main(void) {
  am_config_t config = {sizeof(am_config_t), 16000, 1, 100, 20};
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
  size_t sample = 0;

  if (am_mixer_create(&config, &mixer) != AM_STATUS_OK) {
    return 1;
  }
  if (am_mixer_add_source(mixer, "A") != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 2;
  }
  if (am_mixer_add_source(mixer, "B") != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 3;
  }
  if (am_mixer_add_source(mixer, "C") != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 4;
  }

  for (sample = 0; sample < 160; ++sample) {
    frame_a[sample] = 100;
    frame_b[sample] = 200;
    frame_c[sample] = 300;
  }
  if (am_mixer_push_frame(mixer, "A", frame_a, 160) != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 5;
  }
  if (am_mixer_push_frame(mixer, "B", frame_b, 160) != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 6;
  }
  if (am_mixer_push_frame(mixer, "C", frame_c, 160) != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 7;
  }
  if (am_mixer_mix(mixer, 10, outputs, 2) != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 8;
  }

  for (sample = 0; sample < 160; ++sample) {
    if (output_a[sample] != 0) {
      am_mixer_destroy(mixer);
      return 9;
    }
    if (output_b[sample] != 0) {
      am_mixer_destroy(mixer);
      return 10;
    }
  }

  if (am_mixer_push_frame(mixer, "A", frame_a, 160) != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 11;
  }
  if (am_mixer_push_frame(mixer, "B", frame_b, 160) != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 12;
  }
  if (am_mixer_push_frame(mixer, "C", frame_c, 160) != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 13;
  }
  if (am_mixer_mix(mixer, 10, outputs, 2) != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 14;
  }

  for (sample = 0; sample < 160; ++sample) {
    if (output_a[sample] != 500) {
      am_mixer_destroy(mixer);
      return 15;
    }
    if (output_b[sample] != 400) {
      am_mixer_destroy(mixer);
      return 16;
    }
  }

  if (am_mixer_remove_source(mixer, "A") != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 17;
  }
  if (am_mixer_remove_source(mixer, "B") != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 18;
  }
  if (am_mixer_remove_source(mixer, "C") != AM_STATUS_OK) {
    am_mixer_destroy(mixer);
    return 19;
  }

  am_mixer_destroy(mixer);
  return 0;
}
