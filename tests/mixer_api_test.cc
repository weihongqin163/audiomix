#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#include "audiomix/audiomix.h"
#include "tests/test_harness.h"
#include "tests/webrtc_limiter_vectors.h"

namespace {

am_config_t ValidConfig() {
  am_config_t config = {sizeof(am_config_t), 48000, 2, 100, 10};
  return config;
}

am_config_t ThresholdConfig(uint32_t minimum_ms) {
  am_config_t config = ValidConfig();
  config.sample_rate_hz = 8000;
  config.channels = 1;
  config.min_buffer_duration_ms = minimum_ms;
  return config;
}

void ExpectCreateFailure(am_config_t* config, am_status_t expected) {
  am_mixer_t* mixer = reinterpret_cast<am_mixer_t*>(1);
  EXPECT_EQ(expected, am_mixer_create(config, &mixer));
  EXPECT_TRUE(mixer == NULL);
}

void TestCreateAcceptsEverySupportedFormat() {
  const uint32_t rates[] = {8000, 16000, 32000, 48000};
  const uint32_t channels[] = {1, 2};

  for (size_t rate = 0; rate < sizeof(rates) / sizeof(rates[0]); ++rate) {
    for (size_t channel = 0;
         channel < sizeof(channels) / sizeof(channels[0]); ++channel) {
      am_config_t config = ValidConfig();
      config.sample_rate_hz = rates[rate];
      config.channels = channels[channel];
      am_mixer_t* mixer = NULL;

      const am_status_t status = am_mixer_create(&config, &mixer);
      EXPECT_EQ(AM_STATUS_OK, status);
      EXPECT_TRUE(mixer != NULL);
      if (status == AM_STATUS_OK) {
        size_t samples = 0;
        EXPECT_EQ(AM_STATUS_OK,
                  am_mixer_required_samples(mixer, 10, &samples));
        EXPECT_EQ(static_cast<size_t>(rates[rate] / 100) * channels[channel],
                  samples);
      }
      am_mixer_destroy(mixer);
    }
  }
}

void TestCreateRejectsWrongStructSize() {
  am_config_t config = ValidConfig();
  config.struct_size = sizeof(am_config_t) - 1;
  ExpectCreateFailure(&config, AM_STATUS_INVALID_ARGUMENT);

  config = ValidConfig();
  config.struct_size = sizeof(am_config_t) + 1;
  ExpectCreateFailure(&config, AM_STATUS_INVALID_ARGUMENT);
}

void TestCreateValidatesMinimumBufferDuration() {
  const uint32_t invalid_durations[] = {0, 9, 110};
  for (size_t i = 0;
       i < sizeof(invalid_durations) / sizeof(invalid_durations[0]); ++i) {
    am_config_t config = ValidConfig();
    config.min_buffer_duration_ms = invalid_durations[i];
    ExpectCreateFailure(&config, AM_STATUS_INVALID_ARGUMENT);
  }

  am_config_t config = ValidConfig();
  config.min_buffer_duration_ms = config.max_buffer_duration_ms;
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  EXPECT_TRUE(mixer != NULL);
  am_mixer_destroy(mixer);
}

void TestCreateRejectsInvalidArgumentsAndFormats() {
  am_mixer_t* mixer = reinterpret_cast<am_mixer_t*>(1);
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_create(NULL, &mixer));
  EXPECT_TRUE(mixer == NULL);

  am_config_t config = ValidConfig();
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_create(&config, NULL));

  const uint32_t invalid_rates[] = {0, 44100};
  for (size_t i = 0;
       i < sizeof(invalid_rates) / sizeof(invalid_rates[0]); ++i) {
    config = ValidConfig();
    config.sample_rate_hz = invalid_rates[i];
    ExpectCreateFailure(&config, AM_STATUS_UNSUPPORTED_FORMAT);
  }

  const uint32_t invalid_channels[] = {0, 3};
  for (size_t i = 0;
       i < sizeof(invalid_channels) / sizeof(invalid_channels[0]); ++i) {
    config = ValidConfig();
    config.channels = invalid_channels[i];
    ExpectCreateFailure(&config, AM_STATUS_UNSUPPORTED_FORMAT);
  }

  const uint32_t invalid_durations[] = {0, 9, 101};
  for (size_t i = 0;
       i < sizeof(invalid_durations) / sizeof(invalid_durations[0]); ++i) {
    config = ValidConfig();
    config.max_buffer_duration_ms = invalid_durations[i];
    ExpectCreateFailure(&config, AM_STATUS_INVALID_ARGUMENT);
  }
}

void TestRequiredSamplesValidatesAndUsesCheckedArithmetic() {
  am_config_t config = ValidConfig();
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }

  size_t samples = 123;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_required_samples(mixer, 10, &samples));
  EXPECT_EQ(960u, samples);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_required_samples(mixer, 40, &samples));
  EXPECT_EQ(3840u, samples);

  samples = 123;
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_required_samples(mixer, 0, &samples));
  EXPECT_EQ(0u, samples);
  samples = 123;
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_required_samples(mixer, 11, &samples));
  EXPECT_EQ(0u, samples);
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_required_samples(mixer, 10, NULL));

  samples = 123;
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_required_samples(NULL, 10, &samples));
  EXPECT_EQ(0u, samples);

  const uint32_t largest_multiple_of_10 = UINT32_MAX - 5u;
  const size_t blocks = static_cast<size_t>(largest_multiple_of_10 / 10u);
  samples = 123;
  if (blocks > std::numeric_limits<size_t>::max() / 960u) {
    EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
              am_mixer_required_samples(mixer, largest_multiple_of_10,
                                        &samples));
    EXPECT_EQ(0u, samples);
  } else {
    EXPECT_EQ(AM_STATUS_OK,
              am_mixer_required_samples(mixer, largest_multiple_of_10,
                                        &samples));
    EXPECT_EQ(blocks * 960u, samples);
  }

  am_mixer_destroy(mixer);
}

void TestSourceLifecycle() {
  am_config_t config = ValidConfig();
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }

  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_add_source(NULL, "A"));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_add_source(mixer, NULL));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_add_source(mixer, ""));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "A"));
  EXPECT_EQ(AM_STATUS_ALREADY_EXISTS, am_mixer_add_source(mixer, "A"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "B"));

  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_remove_source(NULL, "A"));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_remove_source(mixer, NULL));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_remove_source(mixer, ""));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_remove_source(mixer, "missing"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_remove_source(mixer, "A"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_remove_source(mixer, "A"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_remove_source(mixer, "B"));

  am_mixer_destroy(mixer);
  am_mixer_destroy(NULL);
}

void TestPushFrameValidatesAndQueuesMultiBlockBatches() {
  const size_t kSamples10ms = 960;
  std::vector<int16_t> one_block(kSamples10ms, 1);
  std::vector<int16_t> four_blocks(kSamples10ms * 4, 2);
  std::vector<int16_t> twelve_blocks(kSamples10ms * 12, 3);

  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_push_frame(NULL, "A", &one_block[0], one_block.size()));

  am_config_t config = ValidConfig();
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }

  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_push_frame(mixer, NULL, &one_block[0], one_block.size()));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_push_frame(mixer, "", &one_block[0], one_block.size()));
  EXPECT_EQ(AM_STATUS_SOURCE_NOT_FOUND,
            am_mixer_push_frame(mixer, "missing", &one_block[0],
                                one_block.size()));

  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "invalid"));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_push_frame(mixer, "invalid", NULL, one_block.size()));
  EXPECT_EQ(AM_STATUS_INVALID_FRAME_SIZE,
            am_mixer_push_frame(mixer, "invalid", &one_block[0], 0));
  EXPECT_EQ(AM_STATUS_INVALID_FRAME_SIZE,
            am_mixer_push_frame(mixer, "invalid", &one_block[0],
                                one_block.size() - 1));

  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "one-block"));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "one-block", &one_block[0],
                                one_block.size()));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "four-blocks"));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "four-blocks", &four_blocks[0],
                                four_blocks.size()));

  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "oversized"));
  EXPECT_EQ(AM_STATUS_OK_DROPPED_OLD_DATA,
            am_mixer_push_frame(mixer, "oversized", &twelve_blocks[0],
                                twelve_blocks.size()));

  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "overflow"));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "overflow", &four_blocks[0],
                                four_blocks.size()));
  EXPECT_EQ(AM_STATUS_OK_DROPPED_OLD_DATA,
            am_mixer_push_frame(mixer, "overflow", &twelve_blocks[0],
                                twelve_blocks.size()));

  const uintptr_t byte_count = one_block.size() * sizeof(one_block[0]);
  const int16_t* invalid_range = reinterpret_cast<const int16_t*>(
      std::numeric_limits<uintptr_t>::max() - byte_count + 1);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "invalid-range"));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_push_frame(mixer, "invalid-range", invalid_range,
                                one_block.size()));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "invalid-range", &one_block[0],
                                one_block.size()));

  am_mixer_destroy(mixer);
}

void TestMixProducesExactMultiTargetMixMinusAndConsumesSources() {
  const size_t kSamples10ms = 960;
  am_config_t config = ValidConfig();
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }

  const char* ids[] = {"A", "B", "C", "D"};
  const int16_t values[] = {100, 200, -50, 25};
  for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
    std::vector<int16_t> frame(kSamples10ms, values[i]);
    EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, ids[i]));
    EXPECT_EQ(AM_STATUS_OK,
              am_mixer_push_frame(mixer, ids[i], &frame[0], frame.size()));
  }

  std::vector<int16_t> out_a(kSamples10ms, -1);
  std::vector<int16_t> out_b(kSamples10ms, -1);
  std::vector<int16_t> out_e(kSamples10ms, -1);
  am_mix_output_t outputs[] = {
      {"A", &out_a[0], out_a.size()},
      {"B", &out_b[0], out_b.size()},
      {"E", &out_e[0], out_e.size()},
  };

  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, outputs, 3));
  EXPECT_ALL_EQ(out_a, 175);
  EXPECT_ALL_EQ(out_b, 75);
  EXPECT_ALL_EQ(out_e, 275);

  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, outputs, 3));
  EXPECT_ALL_EQ(out_a, 0);
  EXPECT_ALL_EQ(out_b, 0);
  EXPECT_ALL_EQ(out_e, 0);

  am_mixer_destroy(mixer);
}

void TestMixSelfOnlyAndEmptyRegistryProduceSilence() {
  const size_t kSamples10ms = 960;
  am_config_t config = ValidConfig();
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }

  std::vector<int16_t> frame(kSamples10ms, 321);
  std::vector<int16_t> output(kSamples10ms, -1);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "only"));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "only", &frame[0], frame.size()));
  am_mix_output_t self_output = {"only", &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &self_output, 1));
  EXPECT_ALL_EQ(output, 0);
  am_mixer_destroy(mixer);

  mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }
  std::fill(output.begin(), output.end(), -1);
  am_mix_output_t empty_output = {"nobody", &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &empty_output, 1));
  EXPECT_ALL_EQ(output, 0);
  am_mixer_destroy(mixer);
}

void ExpectBlockValue(const std::vector<int16_t>& samples, size_t block,
                      size_t samples_10ms, int16_t expected) {
  const size_t first_sample = block * samples_10ms;
  for (size_t sample = 0; sample < samples_10ms; ++sample) {
    EXPECT_EQ(expected, samples[first_sample + sample]);
  }
}

void TestMix40msUsesUnevenSourceQueueSnapshots() {
  const size_t kSamples10ms = 960;
  am_config_t config = ValidConfig();
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }

  std::vector<int16_t> a_20ms(kSamples10ms * 2, 100);
  std::vector<int16_t> b_40ms(kSamples10ms * 4, 200);
  std::vector<int16_t> c_10ms(kSamples10ms, 50);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "A40"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "B40"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "C40"));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "A40", &a_20ms[0], a_20ms.size()));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "B40", &b_40ms[0], b_40ms.size()));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "C40", &c_10ms[0], c_10ms.size()));

  std::vector<int16_t> out_a(kSamples10ms * 4, -1);
  std::vector<int16_t> out_b(kSamples10ms * 4, -1);
  am_mix_output_t outputs[] = {
      {"A40", &out_a[0], out_a.size()},
      {"B40", &out_b[0], out_b.size()},
  };
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 40, outputs, 2));
  const int16_t expected_a[] = {250, 200, 200, 200};
  const int16_t expected_b[] = {150, 100, 0, 0};
  for (size_t block = 0; block < 4; ++block) {
    ExpectBlockValue(out_a, block, kSamples10ms, expected_a[block]);
    ExpectBlockValue(out_b, block, kSamples10ms, expected_b[block]);
  }

  std::fill(out_a.begin(), out_a.end(), -1);
  std::fill(out_b.begin(), out_b.end(), -1);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 40, outputs, 2));
  EXPECT_ALL_EQ(out_a, 0);
  EXPECT_ALL_EQ(out_b, 0);
  am_mixer_destroy(mixer);
}

void TestMix40msMatchesFour10msCallsUnderLimiting() {
  const size_t kSamples10ms = 960;
  am_config_t config = ValidConfig();
  am_mixer_t* mixer_40ms = NULL;
  am_mixer_t* mixer_10ms = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer_40ms));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer_10ms));
  if (mixer_40ms == NULL || mixer_10ms == NULL) {
    am_mixer_destroy(mixer_40ms);
    am_mixer_destroy(mixer_10ms);
    return;
  }

  std::vector<int16_t> frame(kSamples10ms * 4);
  for (size_t sample = 0; sample < frame.size(); ++sample) {
    frame[sample] = sample % 2 == 0 ? 30000 : -30000;
  }
  am_mixer_t* mixers[] = {mixer_40ms, mixer_10ms};
  for (size_t mixer_index = 0; mixer_index < 2; ++mixer_index) {
    EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixers[mixer_index], "high-a"));
    EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixers[mixer_index], "high-b"));
    EXPECT_EQ(AM_STATUS_OK,
              am_mixer_push_frame(mixers[mixer_index], "high-a", &frame[0],
                                  frame.size()));
    EXPECT_EQ(AM_STATUS_OK,
              am_mixer_push_frame(mixers[mixer_index], "high-b", &frame[0],
                                  frame.size()));
  }

  std::vector<int16_t> output_40ms(kSamples10ms * 4, 0);
  am_mix_output_t output_40 = {"monitor", &output_40ms[0],
                                output_40ms.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer_40ms, 40, &output_40, 1));

  std::vector<int16_t> output_10ms(kSamples10ms * 4, 0);
  for (size_t block = 0; block < 4; ++block) {
    am_mix_output_t output_10 = {
        "monitor", &output_10ms[block * kSamples10ms], kSamples10ms};
    EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer_10ms, 10, &output_10, 1));
  }
  for (size_t sample = 0; sample < output_40ms.size(); ++sample) {
    const int difference = static_cast<int>(output_40ms[sample]) -
                           static_cast<int>(output_10ms[sample]);
    EXPECT_TRUE(difference >= -1 && difference <= 1);
  }
  am_mixer_destroy(mixer_40ms);
  am_mixer_destroy(mixer_10ms);
}

void TestMix60msMatchesPinnedLimiterVector() {
  const size_t kSamples10ms = 80;
  am_config_t config = ValidConfig();
  config.sample_rate_hz = 8000;
  config.channels = 1;
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }

  std::vector<int16_t> frame(kSamples10ms * 6, 16384);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "vector-a"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "vector-b"));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "vector-a", &frame[0], frame.size()));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "vector-b", &frame[0], frame.size()));

  std::vector<int16_t> output(kSamples10ms * 6, 0);
  am_mix_output_t mix_output = {"vector-target", &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 60, &mix_output, 1));

  bool attenuated = false;
  const size_t final_block_offset = output.size() - kSamples10ms;
  for (size_t sample = 0; sample < kSamples10ms; ++sample) {
    const long rounded = std::lrint(
        webrtc_limiter_vectors::kConstant32768Frame6[sample]);
    const int difference = static_cast<int>(output[final_block_offset + sample]) -
                           static_cast<int>(rounded);
    EXPECT_TRUE(difference >= -1 && difference <= 1);
    if (output[final_block_offset + sample] < 32767) {
      attenuated = true;
    }
  }
  EXPECT_TRUE(attenuated);
  am_mixer_destroy(mixer);
}

void TestMix40msCancelsSelfAcrossFormats() {
  const uint32_t rates[] = {8000, 16000, 32000, 48000};
  const uint32_t channels[] = {1, 2};
  for (size_t rate = 0; rate < sizeof(rates) / sizeof(rates[0]); ++rate) {
    for (size_t channel = 0;
         channel < sizeof(channels) / sizeof(channels[0]); ++channel) {
      am_config_t config = ValidConfig();
      config.sample_rate_hz = rates[rate];
      config.channels = channels[channel];
      const size_t samples_10ms =
          static_cast<size_t>(rates[rate] / 100) * channels[channel];
      am_mixer_t* mixer = NULL;
      EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
      if (mixer == NULL) {
        continue;
      }

      std::vector<int16_t> frame(samples_10ms * 4);
      for (size_t sample = 0; sample < frame.size(); ++sample) {
        frame[sample] = sample % 2 == 0
                            ? std::numeric_limits<int16_t>::min()
                            : std::numeric_limits<int16_t>::max();
      }
      std::vector<int16_t> output(frame.size(), -1);
      EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "self40"));
      EXPECT_EQ(AM_STATUS_OK,
                am_mixer_push_frame(mixer, "self40", &frame[0],
                                    frame.size()));
      am_mix_output_t self_output = {"self40", &output[0], output.size()};
      EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 40, &self_output, 1));
      EXPECT_ALL_EQ(output, 0);
      am_mixer_destroy(mixer);
    }
  }
}

void TestMix100msRetainsNewestBlocksFromOversizedPush() {
  const size_t kSamples10ms = 960;
  am_config_t config = ValidConfig();
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }

  std::vector<int16_t> frame(kSamples10ms * 12);
  for (size_t block = 0; block < 12; ++block) {
    std::fill(frame.begin() + block * kSamples10ms,
              frame.begin() + (block + 1) * kSamples10ms,
              static_cast<int16_t>(100 + block));
  }
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "overflow100"));
  EXPECT_EQ(AM_STATUS_OK_DROPPED_OLD_DATA,
            am_mixer_push_frame(mixer, "overflow100", &frame[0],
                                frame.size()));

  std::vector<int16_t> output(kSamples10ms * 10, -1);
  am_mix_output_t mix_output = {"listener100", &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 100, &mix_output, 1));
  for (size_t block = 0; block < 10; ++block) {
    ExpectBlockValue(output, block, kSamples10ms,
                     static_cast<int16_t>(102 + block));
  }
  am_mixer_destroy(mixer);
}

void TestMinimumBufferStartsLatchesAndRestartsSource() {
  const size_t kSamples10ms = 80;
  am_config_t config = ThresholdConfig(40);
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "threshold"));

  for (int16_t value = 100; value <= 102; ++value) {
    std::vector<int16_t> frame(kSamples10ms, value);
    EXPECT_EQ(AM_STATUS_OK,
              am_mixer_push_frame(mixer, "threshold", &frame[0],
                                  frame.size()));
  }

  std::vector<int16_t> output_10ms(kSamples10ms, -1);
  am_mix_output_t output_10 = {"monitor", &output_10ms[0],
                               output_10ms.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &output_10, 1));
  EXPECT_ALL_EQ(output_10ms, 0);

  std::vector<int16_t> invalid_frame(kSamples10ms, 999);
  EXPECT_EQ(AM_STATUS_INVALID_FRAME_SIZE,
            am_mixer_push_frame(mixer, "threshold", &invalid_frame[0],
                                invalid_frame.size() - 1));
  std::fill(output_10ms.begin(), output_10ms.end(), -1);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &output_10, 1));
  EXPECT_ALL_EQ(output_10ms, 0);

  std::vector<int16_t> fourth(kSamples10ms, 103);
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "threshold", &fourth[0],
                                fourth.size()));
  for (int16_t expected = 100; expected <= 103; ++expected) {
    std::fill(output_10ms.begin(), output_10ms.end(), -1);
    EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &output_10, 1));
    EXPECT_ALL_EQ(output_10ms, expected);
  }

  std::vector<int16_t> restart(kSamples10ms, 200);
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "threshold", &restart[0],
                                restart.size()));
  std::fill(output_10ms.begin(), output_10ms.end(), -1);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &output_10, 1));
  EXPECT_ALL_EQ(output_10ms, 0);

  std::vector<int16_t> restart_tail(kSamples10ms * 3);
  for (size_t block = 0; block < 3; ++block) {
    std::fill(restart_tail.begin() + block * kSamples10ms,
              restart_tail.begin() + (block + 1) * kSamples10ms,
              static_cast<int16_t>(201 + block));
  }
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "threshold", &restart_tail[0],
                                restart_tail.size()));
  std::vector<int16_t> output_40ms(kSamples10ms * 4, -1);
  am_mix_output_t output_40 = {"monitor", &output_40ms[0],
                               output_40ms.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 40, &output_40, 1));
  for (size_t block = 0; block < 4; ++block) {
    ExpectBlockValue(output_40ms, block, kSamples10ms,
                     static_cast<int16_t>(200 + block));
  }

  am_mixer_destroy(mixer);
}

void TestReadySourcePadsLongMixThenReturnsToWaiting() {
  const size_t kSamples10ms = 80;
  am_config_t config = ThresholdConfig(40);
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "threshold"));

  std::vector<int16_t> frame(kSamples10ms * 4);
  for (size_t block = 0; block < 4; ++block) {
    std::fill(frame.begin() + block * kSamples10ms,
              frame.begin() + (block + 1) * kSamples10ms,
              static_cast<int16_t>(300 + block));
  }
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "threshold", &frame[0], frame.size()));

  std::vector<int16_t> output_20ms(kSamples10ms * 2, -1);
  am_mix_output_t output_20 = {"monitor", &output_20ms[0],
                               output_20ms.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 20, &output_20, 1));
  ExpectBlockValue(output_20ms, 0, kSamples10ms, 300);
  ExpectBlockValue(output_20ms, 1, kSamples10ms, 301);

  std::vector<int16_t> output_40ms(kSamples10ms * 4, -1);
  am_mix_output_t output_40 = {"monitor", &output_40ms[0],
                               output_40ms.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 40, &output_40, 1));
  ExpectBlockValue(output_40ms, 0, kSamples10ms, 302);
  ExpectBlockValue(output_40ms, 1, kSamples10ms, 303);
  ExpectBlockValue(output_40ms, 2, kSamples10ms, 0);
  ExpectBlockValue(output_40ms, 3, kSamples10ms, 0);

  std::vector<int16_t> restart(kSamples10ms, 400);
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "threshold", &restart[0],
                                restart.size()));
  std::vector<int16_t> output_10ms(kSamples10ms, -1);
  am_mix_output_t output_10 = {"monitor", &output_10ms[0],
                               output_10ms.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &output_10, 1));
  EXPECT_ALL_EQ(output_10ms, 0);

  am_mixer_destroy(mixer);
}

void TestReadyAndWaitingSourcesUseOneMixMinusSnapshot() {
  const size_t kSamples10ms = 80;
  am_config_t config = ThresholdConfig(40);
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "A"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "B"));

  std::vector<int16_t> frame_a(kSamples10ms * 4, 100);
  std::vector<int16_t> frame_b(kSamples10ms * 3, 200);
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "A", &frame_a[0], frame_a.size()));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "B", &frame_b[0], frame_b.size()));

  std::vector<int16_t> out_a(kSamples10ms, -1);
  std::vector<int16_t> out_b(kSamples10ms, -1);
  std::vector<int16_t> monitor(kSamples10ms, -1);
  am_mix_output_t outputs[] = {
      {"A", &out_a[0], out_a.size()},
      {"B", &out_b[0], out_b.size()},
      {"monitor", &monitor[0], monitor.size()},
  };
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, outputs, 3));
  EXPECT_ALL_EQ(out_a, 0);
  EXPECT_ALL_EQ(out_b, 100);
  EXPECT_ALL_EQ(monitor, 100);

  std::vector<int16_t> fourth_b(kSamples10ms, 200);
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "B", &fourth_b[0], fourth_b.size()));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, outputs, 3));
  EXPECT_ALL_EQ(out_a, 200);
  EXPECT_ALL_EQ(out_b, 100);
  EXPECT_ALL_EQ(monitor, 300);

  am_mixer_destroy(mixer);
}

void TestThresholdOverflowAndInvalidMixPreserveSourceState() {
  const size_t kSamples10ms = 80;
  am_config_t config = ThresholdConfig(100);
  config.max_buffer_duration_ms = 100;
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "threshold"));

  std::vector<int16_t> overflow(kSamples10ms * 12);
  for (size_t block = 0; block < 12; ++block) {
    std::fill(overflow.begin() + block * kSamples10ms,
              overflow.begin() + (block + 1) * kSamples10ms,
              static_cast<int16_t>(100 + block));
  }
  EXPECT_EQ(AM_STATUS_OK_DROPPED_OLD_DATA,
            am_mixer_push_frame(mixer, "threshold", &overflow[0],
                                overflow.size()));

  std::vector<int16_t> output(kSamples10ms, 1234);
  am_mix_output_t invalid_output = {"monitor", &output[0],
                                    output.size() - 1};
  EXPECT_EQ(AM_STATUS_INVALID_OUTPUT_SIZE,
            am_mixer_mix(mixer, 10, &invalid_output, 1));
  EXPECT_ALL_EQ(output, 1234);

  am_mix_output_t valid_output = {"monitor", &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &valid_output, 1));
  EXPECT_ALL_EQ(output, 102);

  EXPECT_EQ(AM_STATUS_OK, am_mixer_remove_source(mixer, "threshold"));
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "threshold"));
  std::vector<int16_t> waiting(kSamples10ms * 9, 500);
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "threshold", &waiting[0],
                                waiting.size()));
  std::fill(output.begin(), output.end(), -1);
  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &valid_output, 1));
  EXPECT_ALL_EQ(output, 0);

  am_mixer_destroy(mixer);
}

const size_t kTransactionSamples10ms = 960;
const int16_t kTransactionSentinel = 0x1234;
const int16_t kTransactionInput = 321;

class MixTransactionFixture {
 public:
  MixTransactionFixture()
      : mixer_(NULL), output_(kTransactionSamples10ms,
                              kTransactionSentinel) {
    am_config_t config = ValidConfig();
    EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer_));
    if (mixer_ == NULL) {
      return;
    }
    std::vector<int16_t> frame(kTransactionSamples10ms, kTransactionInput);
    EXPECT_EQ(AM_STATUS_OK,
              am_mixer_add_source(mixer_, "transaction-source"));
    EXPECT_EQ(AM_STATUS_OK,
              am_mixer_push_frame(mixer_, "transaction-source", &frame[0],
                                  frame.size()));
  }

  ~MixTransactionFixture() { am_mixer_destroy(mixer_); }

  am_mixer_t* mixer() const { return mixer_; }
  int16_t* output_data() { return &output_[0]; }
  size_t output_size() const { return output_.size(); }

  void ExpectOutputUnchanged() const {
    EXPECT_ALL_EQ(output_, kTransactionSentinel);
  }

  void ExpectQueuedInput() {
    if (mixer_ == NULL) {
      return;
    }
    am_mix_output_t valid = {"transaction-listener", &output_[0],
                             output_.size()};
    EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer_, 10, &valid, 1));
    EXPECT_ALL_EQ(output_, kTransactionInput);
  }

 private:
  MixTransactionFixture(const MixTransactionFixture&);
  MixTransactionFixture& operator=(const MixTransactionFixture&);

  am_mixer_t* mixer_;
  std::vector<int16_t> output_;
};

void TestMixRejectsNullMixer() {
  std::vector<int16_t> output(kTransactionSamples10ms,
                              kTransactionSentinel);
  am_mix_output_t descriptor = {"listener", &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(NULL, 10, &descriptor, 1));
  EXPECT_ALL_EQ(output, kTransactionSentinel);
}

void TestMixInvalidDurationsAreTransactional() {
  const uint32_t durations[] = {0, 11};
  for (size_t i = 0; i < sizeof(durations) / sizeof(durations[0]); ++i) {
    MixTransactionFixture fixture;
    am_mix_output_t output = {"listener", fixture.output_data(),
                              fixture.output_size()};
    EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
              am_mixer_mix(fixture.mixer(), durations[i], &output, 1));
    fixture.ExpectOutputUnchanged();
    fixture.ExpectQueuedInput();
  }
}

void TestMixInvalidOutputArraysAreTransactional() {
  {
    MixTransactionFixture fixture;
    am_mix_output_t output = {"listener", fixture.output_data(),
                              fixture.output_size()};
    EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
              am_mixer_mix(fixture.mixer(), 10, &output, 0));
    fixture.ExpectOutputUnchanged();
    fixture.ExpectQueuedInput();
  }
  {
    MixTransactionFixture fixture;
    EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
              am_mixer_mix(fixture.mixer(), 10, NULL, 1));
    fixture.ExpectOutputUnchanged();
    fixture.ExpectQueuedInput();
  }
}

void TestMixInvalidTargetIdsAreTransactional() {
  const char* ids[] = {NULL, ""};
  for (size_t i = 0; i < sizeof(ids) / sizeof(ids[0]); ++i) {
    MixTransactionFixture fixture;
    am_mix_output_t output = {ids[i], fixture.output_data(),
                              fixture.output_size()};
    EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
              am_mixer_mix(fixture.mixer(), 10, &output, 1));
    fixture.ExpectOutputUnchanged();
    fixture.ExpectQueuedInput();
  }
}

void TestMixNullSamplesAreTransactional() {
  MixTransactionFixture fixture;
  am_mix_output_t outputs[] = {
      {"listener-a", fixture.output_data(), fixture.output_size()},
      {"listener-b", NULL, fixture.output_size()},
  };
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(fixture.mixer(), 10, outputs, 2));
  fixture.ExpectOutputUnchanged();
  fixture.ExpectQueuedInput();
}

void TestMixWrongSampleCountIsTransactional() {
  MixTransactionFixture fixture;
  am_mix_output_t output = {"listener", fixture.output_data(),
                            fixture.output_size() - 1};
  EXPECT_EQ(AM_STATUS_INVALID_OUTPUT_SIZE,
            am_mixer_mix(fixture.mixer(), 10, &output, 1));
  fixture.ExpectOutputUnchanged();
  fixture.ExpectQueuedInput();
}

void TestMixDuplicateTargetIdsAreTransactional() {
  MixTransactionFixture fixture;
  std::vector<int16_t> second_output(kTransactionSamples10ms,
                                     kTransactionSentinel);
  am_mix_output_t outputs[] = {
      {"duplicate", fixture.output_data(), fixture.output_size()},
      {"duplicate", &second_output[0], second_output.size()},
  };
  EXPECT_EQ(AM_STATUS_DUPLICATE_OUTPUT_ID,
            am_mixer_mix(fixture.mixer(), 10, outputs, 2));
  fixture.ExpectOutputUnchanged();
  EXPECT_ALL_EQ(second_output, kTransactionSentinel);
  fixture.ExpectQueuedInput();
}

void TestMixEqualOutputPointersAreTransactional() {
  MixTransactionFixture fixture;
  am_mix_output_t outputs[] = {
      {"listener-a", fixture.output_data(), fixture.output_size()},
      {"listener-b", fixture.output_data(), fixture.output_size()},
  };
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(fixture.mixer(), 10, outputs, 2));
  fixture.ExpectOutputUnchanged();
  fixture.ExpectQueuedInput();
}

void TestMixPartiallyOverlappingOutputsAreTransactional() {
  MixTransactionFixture fixture;
  const size_t offset = kTransactionSamples10ms / 2;
  std::vector<int16_t> overlapping(kTransactionSamples10ms + offset,
                                   kTransactionSentinel);
  am_mix_output_t outputs[] = {
      {"listener-a", &overlapping[0], kTransactionSamples10ms},
      {"listener-b", &overlapping[offset], kTransactionSamples10ms},
  };
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(fixture.mixer(), 10, outputs, 2));
  EXPECT_ALL_EQ(overlapping, kTransactionSentinel);
  fixture.ExpectOutputUnchanged();
  fixture.ExpectQueuedInput();
}

void TestMixOutputAddressOverflowIsTransactional() {
  MixTransactionFixture fixture;
  const uintptr_t bytes =
      kTransactionSamples10ms * sizeof(int16_t);
  int16_t* const invalid_range = reinterpret_cast<int16_t*>(
      std::numeric_limits<uintptr_t>::max() - bytes + 1);
  am_mix_output_t outputs[] = {
      {"listener-a", fixture.output_data(), fixture.output_size()},
      {"listener-b", invalid_range, fixture.output_size()},
  };
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(fixture.mixer(), 10, outputs, 2));
  fixture.ExpectOutputUnchanged();
  fixture.ExpectQueuedInput();
}

void TestMixRejectsRequiredArithmeticOverflowWhenRepresentable() {
  const size_t samples_per_block = kTransactionSamples10ms;
  const size_t max_size = std::numeric_limits<size_t>::max();
  const size_t largest_block_count =
      static_cast<size_t>((UINT32_MAX - 5u) / 10u);
  if (largest_block_count > max_size / samples_per_block) {
    MixTransactionFixture fixture;
    am_mix_output_t output = {"listener", fixture.output_data(), max_size};
    EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
              am_mixer_mix(fixture.mixer(), UINT32_MAX - 5u, &output, 1));
    fixture.ExpectOutputUnchanged();
    fixture.ExpectQueuedInput();
  }

  const size_t first_overflowing_block =
      max_size / (samples_per_block * sizeof(int16_t)) + 1;
  if (first_overflowing_block > UINT32_MAX / 10u) {
    return;
  }

  MixTransactionFixture fixture;
  const uint32_t duration_ms =
      static_cast<uint32_t>(first_overflowing_block * 10u);
  const size_t required_samples = first_overflowing_block * samples_per_block;
  am_mix_output_t outputs[] = {
      {"listener-a", fixture.output_data(), required_samples},
      {"listener-b", reinterpret_cast<int16_t*>(0x1000), required_samples},
  };
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(fixture.mixer(), duration_ms, outputs, 2));
  fixture.ExpectOutputUnchanged();
  fixture.ExpectQueuedInput();
}

void TestStatusStrings() {
  struct StatusText {
    am_status_t status;
    const char* text;
  };
  const StatusText expected[] = {
      {AM_STATUS_OK, "ok"},
      {AM_STATUS_OK_DROPPED_OLD_DATA, "ok: dropped old data"},
      {AM_STATUS_INVALID_ARGUMENT, "invalid argument"},
      {AM_STATUS_UNSUPPORTED_FORMAT, "unsupported format"},
      {AM_STATUS_ALREADY_EXISTS, "already exists"},
      {AM_STATUS_SOURCE_NOT_FOUND, "source not found"},
      {AM_STATUS_INVALID_FRAME_SIZE, "invalid frame size"},
      {AM_STATUS_INVALID_OUTPUT_SIZE, "invalid output size"},
      {AM_STATUS_DUPLICATE_OUTPUT_ID, "duplicate output id"},
      {AM_STATUS_BUSY, "busy"},
      {AM_STATUS_OUT_OF_MEMORY, "out of memory"},
      {AM_STATUS_INTERNAL_ERROR, "internal error"},
  };

  for (size_t i = 0; i < sizeof(expected) / sizeof(expected[0]); ++i) {
    EXPECT_EQ(0, std::strcmp(expected[i].text,
                             am_status_string(expected[i].status)));
  }
  EXPECT_EQ(0, std::strcmp("unknown status",
                           am_status_string(static_cast<am_status_t>(2))));
}

void RunTests() {
  TestCreateAcceptsEverySupportedFormat();
  TestCreateRejectsWrongStructSize();
  TestCreateValidatesMinimumBufferDuration();
  TestCreateRejectsInvalidArgumentsAndFormats();
  TestRequiredSamplesValidatesAndUsesCheckedArithmetic();
  TestSourceLifecycle();
  TestPushFrameValidatesAndQueuesMultiBlockBatches();
  TestMixProducesExactMultiTargetMixMinusAndConsumesSources();
  TestMixSelfOnlyAndEmptyRegistryProduceSilence();
  TestMix40msUsesUnevenSourceQueueSnapshots();
  TestMix40msMatchesFour10msCallsUnderLimiting();
  TestMix60msMatchesPinnedLimiterVector();
  TestMix40msCancelsSelfAcrossFormats();
  TestMix100msRetainsNewestBlocksFromOversizedPush();
  TestMinimumBufferStartsLatchesAndRestartsSource();
  TestReadySourcePadsLongMixThenReturnsToWaiting();
  TestReadyAndWaitingSourcesUseOneMixMinusSnapshot();
  TestThresholdOverflowAndInvalidMixPreserveSourceState();
  TestMixRejectsNullMixer();
  TestMixInvalidDurationsAreTransactional();
  TestMixInvalidOutputArraysAreTransactional();
  TestMixInvalidTargetIdsAreTransactional();
  TestMixNullSamplesAreTransactional();
  TestMixWrongSampleCountIsTransactional();
  TestMixDuplicateTargetIdsAreTransactional();
  TestMixEqualOutputPointersAreTransactional();
  TestMixPartiallyOverlappingOutputsAreTransactional();
  TestMixOutputAddressOverflowIsTransactional();
  TestMixRejectsRequiredArithmeticOverflowWhenRepresentable();
  TestStatusStrings();
}

}  // namespace

TEST_MAIN()
