#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <vector>

#include "audiomix/audiomix.h"
#include "tests/test_harness.h"

namespace {

const size_t kConfigV1Size =
    offsetof(am_config_t, max_buffer_duration_ms) +
    sizeof(am_config_t::max_buffer_duration_ms);

am_config_t ValidConfig() {
  am_config_t config = {sizeof(am_config_t), 48000, 2, 100};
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

void TestCreateAcceptsLargerConfig() {
  struct ExtendedConfig {
    am_config_t version_1;
    uint64_t future_field;
  };
  ExtendedConfig extended = {ValidConfig(), UINT64_MAX};
  extended.version_1.struct_size = sizeof(extended);
  am_mixer_t* mixer = NULL;

  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&extended.version_1, &mixer));
  EXPECT_TRUE(mixer != NULL);
  am_mixer_destroy(mixer);
}

void TestCreateRejectsInvalidArgumentsAndFormats() {
  am_mixer_t* mixer = reinterpret_cast<am_mixer_t*>(1);
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_create(NULL, &mixer));
  EXPECT_TRUE(mixer == NULL);

  am_config_t config = ValidConfig();
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT, am_mixer_create(&config, NULL));

  config.struct_size = kConfigV1Size - 1;
  ExpectCreateFailure(&config, AM_STATUS_INVALID_ARGUMENT);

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

void TestMixValidatesOneSliceOutputsWithoutConsuming() {
  const size_t kSamples10ms = 960;
  std::vector<int16_t> frame(kSamples10ms, 100);
  std::vector<int16_t> output(kSamples10ms, -1);
  am_mix_output_t valid = {"unknown", &output[0], output.size()};

  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(NULL, 10, &valid, 1));

  am_config_t config = ValidConfig();
  am_mixer_t* mixer = NULL;
  EXPECT_EQ(AM_STATUS_OK, am_mixer_create(&config, &mixer));
  if (mixer == NULL) {
    return;
  }
  EXPECT_EQ(AM_STATUS_OK, am_mixer_add_source(mixer, "A"));
  EXPECT_EQ(AM_STATUS_OK,
            am_mixer_push_frame(mixer, "A", &frame[0], frame.size()));

  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(mixer, 0, &valid, 1));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(mixer, 20, &valid, 1));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(mixer, 10, NULL, 1));
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(mixer, 10, &valid, 0));

  am_mix_output_t invalid_id = {NULL, &output[0], output.size()};
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(mixer, 10, &invalid_id, 1));
  invalid_id.target_source_id = "";
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(mixer, 10, &invalid_id, 1));

  am_mix_output_t invalid_samples = {"unknown", NULL, output.size()};
  EXPECT_EQ(AM_STATUS_INVALID_ARGUMENT,
            am_mixer_mix(mixer, 10, &invalid_samples, 1));
  am_mix_output_t invalid_size = {"unknown", &output[0], output.size() - 1};
  EXPECT_EQ(AM_STATUS_INVALID_OUTPUT_SIZE,
            am_mixer_mix(mixer, 10, &invalid_size, 1));

  std::vector<int16_t> duplicate_output(kSamples10ms, -2);
  am_mix_output_t duplicates[] = {
      {"unknown", &output[0], output.size()},
      {"unknown", &duplicate_output[0], duplicate_output.size()},
  };
  EXPECT_EQ(AM_STATUS_DUPLICATE_OUTPUT_ID,
            am_mixer_mix(mixer, 10, duplicates, 2));
  EXPECT_ALL_EQ(output, -1);
  EXPECT_ALL_EQ(duplicate_output, -2);

  EXPECT_EQ(AM_STATUS_OK, am_mixer_mix(mixer, 10, &valid, 1));
  EXPECT_ALL_EQ(output, 100);
  am_mixer_destroy(mixer);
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
  TestCreateAcceptsLargerConfig();
  TestCreateRejectsInvalidArgumentsAndFormats();
  TestRequiredSamplesValidatesAndUsesCheckedArithmetic();
  TestSourceLifecycle();
  TestPushFrameValidatesAndQueuesMultiBlockBatches();
  TestMixProducesExactMultiTargetMixMinusAndConsumesSources();
  TestMixSelfOnlyAndEmptyRegistryProduceSilence();
  TestMixValidatesOneSliceOutputsWithoutConsuming();
  TestStatusStrings();
}

}  // namespace

TEST_MAIN()
