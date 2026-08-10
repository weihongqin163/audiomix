#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <vector>

#include "tests/test_harness.h"
#include "tests/webrtc_limiter_vectors.h"
#include "third_party/webrtc_limiter/agc2_common.h"
#include "third_party/webrtc_limiter/fixed_digital_level_estimator.h"
#include "third_party/webrtc_limiter/limiter.h"

namespace {

using audiomix::webrtc_limiter::FixedDigitalLevelEstimator;
using audiomix::webrtc_limiter::Limiter;

const size_t kSupportedSamplesPerChannel[] = {80, 160, 320, 480};

template <size_t N>
void ExpectReference(const std::vector<float>& actual,
                     const std::array<float, N>& expected) {
  EXPECT_EQ(N, actual.size());
  for (size_t i = 0; i < N && i < actual.size(); ++i) {
    EXPECT_NEAR(expected[i], actual[i], 1.0f);
  }
}

template <typename T>
void ExpectInvalidSize(size_t samples_per_channel) {
  bool rejected = false;
  try {
    T value(samples_per_channel);
    (void)value;
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  EXPECT_TRUE(rejected);
}

void TestConstructorsRejectInvalidFrameSizes() {
  const size_t kInvalidSizes[] = {0, 81, 500};
  for (size_t i = 0; i < sizeof(kInvalidSizes) / sizeof(kInvalidSizes[0]);
       ++i) {
    ExpectInvalidSize<FixedDigitalLevelEstimator>(kInvalidSizes[i]);
    ExpectInvalidSize<Limiter>(kInvalidSizes[i]);
  }
}

void ExpectEstimatorRejectsWithoutChangingState(const float* invalid_input,
                                                size_t channels) {
  const size_t samples_per_channel = 80;
  FixedDigitalLevelEstimator estimator(samples_per_channel);
  FixedDigitalLevelEstimator fresh_estimator(samples_per_channel);

  bool rejected = false;
  try {
    estimator.ComputeLevel(invalid_input, channels);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  EXPECT_TRUE(rejected);

  std::vector<float> silence(samples_per_channel, 0.0f);
  const std::array<float, audiomix::webrtc_limiter::kSubFramesInFrame>
      actual = estimator.ComputeLevel(silence.data(), 1);
  const std::array<float, audiomix::webrtc_limiter::kSubFramesInFrame>
      expected = fresh_estimator.ComputeLevel(silence.data(), 1);
  EXPECT_TRUE(actual == expected);
}

void TestEstimatorRejectsUnsupportedChannelsWithoutChangingState() {
  const size_t samples_per_channel = 80;
  std::vector<float> valid_buffer(samples_per_channel * 3, 40000.0f);

  ExpectEstimatorRejectsWithoutChangingState(valid_buffer.data(), 0);
  ExpectEstimatorRejectsWithoutChangingState(valid_buffer.data(), 3);
  ExpectEstimatorRejectsWithoutChangingState(NULL, 1);
}

void ExpectLimiterRejectsWithoutChangingState(float* invalid_input,
                                              size_t channels) {
  const size_t samples_per_channel = 80;
  Limiter limiter(samples_per_channel);
  Limiter fresh_limiter(samples_per_channel);

  bool rejected = false;
  try {
    limiter.Process(invalid_input, channels);
  } catch (const std::invalid_argument&) {
    rejected = true;
  }
  EXPECT_TRUE(rejected);

  std::vector<float> actual(samples_per_channel, 20000.0f);
  std::vector<float> expected = actual;
  limiter.Process(actual.data(), 1);
  fresh_limiter.Process(expected.data(), 1);
  EXPECT_TRUE(actual == expected);
}

void TestLimiterRejectsUnsupportedChannelsWithoutChangingState() {
  const size_t samples_per_channel = 80;
  std::vector<float> valid_buffer(samples_per_channel * 3, 40000.0f);

  ExpectLimiterRejectsWithoutChangingState(valid_buffer.data(), 0);
  ExpectLimiterRejectsWithoutChangingState(valid_buffer.data(), 3);
  ExpectLimiterRejectsWithoutChangingState(NULL, 1);
}

void TestEstimatorSilenceAtSupportedFrameSizes() {
  for (size_t size_index = 0;
       size_index < sizeof(kSupportedSamplesPerChannel) /
                        sizeof(kSupportedSamplesPerChannel[0]);
       ++size_index) {
    const size_t samples_per_channel =
        kSupportedSamplesPerChannel[size_index];
    std::vector<float> stereo(samples_per_channel * 2, 0.0f);
    FixedDigitalLevelEstimator estimator(samples_per_channel);
    const std::array<float, audiomix::webrtc_limiter::kSubFramesInFrame>
        levels = estimator.ComputeLevel(stereo.data(), 2);
    EXPECT_ALL_EQ(levels, 0.0f);
  }
}

void TestLimiterSilenceAtSupportedFrameSizes() {
  for (size_t size_index = 0;
       size_index < sizeof(kSupportedSamplesPerChannel) /
                        sizeof(kSupportedSamplesPerChannel[0]);
       ++size_index) {
    const size_t samples_per_channel =
        kSupportedSamplesPerChannel[size_index];
    for (size_t channels = 1; channels <= 2; ++channels) {
      std::vector<float> frame(samples_per_channel * channels, 0.0f);
      Limiter limiter(samples_per_channel);
      limiter.Process(frame.data(), channels);
      EXPECT_ALL_EQ(frame, 0.0f);
    }
  }
}

void TestSustainedSignalPreservesStateAcrossSixFrames() {
  for (size_t size_index = 0;
       size_index < sizeof(kSupportedSamplesPerChannel) /
                        sizeof(kSupportedSamplesPerChannel[0]);
       ++size_index) {
    const size_t samples_per_channel =
        kSupportedSamplesPerChannel[size_index];
    Limiter limiter(samples_per_channel);
    std::vector<float> first_frame;
    std::vector<float> frame(samples_per_channel, 32768.0f);
    for (int frame_index = 0; frame_index < 6; ++frame_index) {
      std::fill(frame.begin(), frame.end(), 32768.0f);
      limiter.Process(frame.data(), 1);
      if (frame_index == 0) {
        first_frame = frame;
      }
    }

    EXPECT_TRUE(frame != first_frame);
    for (size_t i = 0; i < frame.size(); ++i) {
      EXPECT_TRUE(frame[i] <= 32767.0f);
      EXPECT_TRUE(frame[i] > 0.9f * 32767.0f);
    }
  }
}

void TestResetRestoresInitialBehavior() {
  for (size_t size_index = 0;
       size_index < sizeof(kSupportedSamplesPerChannel) /
                        sizeof(kSupportedSamplesPerChannel[0]);
       ++size_index) {
    const size_t samples_per_channel =
        kSupportedSamplesPerChannel[size_index];
    Limiter limiter(samples_per_channel);
    std::vector<float> frame(samples_per_channel, 40000.0f);
    limiter.Process(frame.data(), 1);
    const std::vector<float> initial_output = frame;

    for (int frame_index = 0; frame_index < 5; ++frame_index) {
      std::fill(frame.begin(), frame.end(), 40000.0f);
      limiter.Process(frame.data(), 1);
    }

    limiter.Reset();
    std::fill(frame.begin(), frame.end(), 40000.0f);
    limiter.Process(frame.data(), 1);
    for (size_t i = 0; i < frame.size(); ++i) {
      EXPECT_EQ(initial_output[i], frame[i]);
    }
  }
}

void TestStereoChannelsReceiveTheSameGainTrajectory() {
  for (size_t size_index = 0;
       size_index < sizeof(kSupportedSamplesPerChannel) /
                        sizeof(kSupportedSamplesPerChannel[0]);
       ++size_index) {
    const size_t samples_per_channel =
        kSupportedSamplesPerChannel[size_index];
    Limiter limiter(samples_per_channel);
    std::vector<float> frame(samples_per_channel * 2);
    for (int frame_index = 0; frame_index < 6; ++frame_index) {
      for (size_t i = 0; i < samples_per_channel; ++i) {
        frame[i * 2] = 32000.0f;
        frame[i * 2 + 1] = 16000.0f;
      }
      limiter.Process(frame.data(), 2);
      for (size_t i = 0; i < samples_per_channel; ++i) {
        const float left_gain = frame[i * 2] / 32000.0f;
        const float right_gain = frame[i * 2 + 1] / 16000.0f;
        EXPECT_NEAR(left_gain, right_gain, 1e-6f);
      }
    }
  }
}

void TestPinnedReferenceVectors() {
  const size_t samples_per_channel =
      webrtc_limiter_vectors::kSamplesPerChannel;

  {
    Limiter limiter(samples_per_channel);
    std::vector<float> frame(samples_per_channel, 0.0f);
    limiter.Process(frame.data(), 1);
    ExpectReference(frame, webrtc_limiter_vectors::kSilence);
  }

  {
    Limiter limiter(samples_per_channel);
    std::vector<float> frame(samples_per_channel);
    for (int frame_index = 0; frame_index < 6; ++frame_index) {
      std::fill(frame.begin(), frame.end(), 32768.0f);
      limiter.Process(frame.data(), 1);
    }
    ExpectReference(frame, webrtc_limiter_vectors::kConstant32768Frame6);
  }

  {
    Limiter limiter(samples_per_channel);
    std::vector<float> frame(samples_per_channel, 1000.0f);
    limiter.Process(frame.data(), 1);
    std::fill(frame.begin(), frame.end(), 40000.0f);
    limiter.Process(frame.data(), 1);
    ExpectReference(frame, webrtc_limiter_vectors::kStep1000To40000);
  }

  {
    Limiter limiter(samples_per_channel);
    std::vector<float> frame(samples_per_channel * 2);
    for (int frame_index = 0; frame_index < 6; ++frame_index) {
      for (size_t i = 0; i < samples_per_channel; ++i) {
        frame[i * 2] = 40000.0f;
        frame[i * 2 + 1] = 20000.0f;
      }
      limiter.Process(frame.data(), 2);
    }
    for (size_t i = 0; i < samples_per_channel; ++i) {
      frame[i * 2] = 20000.0f;
      frame[i * 2 + 1] = 10000.0f;
    }
    limiter.Process(frame.data(), 2);
    ExpectReference(
        frame,
        webrtc_limiter_vectors::kStereo20000To10000AfterSixHotFrames);
  }
}

void RunTests() {
  TestConstructorsRejectInvalidFrameSizes();
  TestEstimatorRejectsUnsupportedChannelsWithoutChangingState();
  TestLimiterRejectsUnsupportedChannelsWithoutChangingState();
  TestEstimatorSilenceAtSupportedFrameSizes();
  TestLimiterSilenceAtSupportedFrameSizes();
  TestSustainedSignalPreservesStateAcrossSixFrames();
  TestResetRestoresInitialBehavior();
  TestStereoChannelsReceiveTheSameGainTrajectory();
  TestPinnedReferenceVectors();
}

}  // namespace

TEST_MAIN()
