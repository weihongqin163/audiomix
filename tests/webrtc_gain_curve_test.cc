#include <limits>

#include "tests/test_harness.h"
#include "third_party/webrtc_limiter/interpolated_gain_curve.h"

namespace {

void TestExceptionalInputsReturnSafeGains() {
  audiomix::webrtc_limiter::InterpolatedGainCurve curve;

  EXPECT_EQ(1.0f, curve.LookUpGainToApply(-1.0f));
  EXPECT_EQ(1.0f, curve.LookUpGainToApply(
                       std::numeric_limits<float>::quiet_NaN()));
  EXPECT_EQ(0.0f, curve.LookUpGainToApply(
                       std::numeric_limits<float>::infinity()));
}

void TestPinnedInterpolationValues() {
  audiomix::webrtc_limiter::InterpolatedGainCurve curve;

  EXPECT_NEAR(1.0f, curve.LookUpGainToApply(30057.296875f), 1e-7f);
  EXPECT_NEAR(0.999985039234f, curve.LookUpGainToApply(30100.0f), 1e-7f);
  EXPECT_NEAR(0.894476056099f, curve.LookUpGainToApply(36600.0f), 1e-7f);
}

void TestGainCurveBoundsAndMonotonicOutput() {
  audiomix::webrtc_limiter::InterpolatedGainCurve curve;
  const float kFloatProductTolerance = 0.01f;

  EXPECT_NEAR(1.0f, curve.LookUpGainToApply(1000.0f), 1e-6f);

  float previous_output = 0.0f;
  for (int level = 1000; level <= 65536; level += 257) {
    const float output = level * curve.LookUpGainToApply(level);
    // Float32 divide-then-multiply rounds by a few ULP near the flat cap.
    EXPECT_TRUE(output + kFloatProductTolerance >= previous_output);
    EXPECT_TRUE(output <= 32767.0f + kFloatProductTolerance);
    previous_output = output;
  }

  EXPECT_TRUE(curve.LookUpGainToApply(65536.0f) < 0.5f);
}

void RunTests() {
  TestExceptionalInputsReturnSafeGains();
  TestPinnedInterpolationValues();
  TestGainCurveBoundsAndMonotonicOutput();
}

}  // namespace

TEST_MAIN()
