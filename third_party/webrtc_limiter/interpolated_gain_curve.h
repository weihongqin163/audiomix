/*
 *  Copyright (c) 2018 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#ifndef AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_INTERPOLATED_GAIN_CURVE_H_
#define AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_INTERPOLATED_GAIN_CURVE_H_

#include <array>

#include "third_party/webrtc_limiter/agc2_common.h"
#include "third_party/webrtc_limiter/compute_interpolated_gain_curve.h"

namespace audiomix {
namespace webrtc_limiter {

static const float kInputLevelScalingFactor = 32768.0f;

// Defined upstream as DbfsToLinear(kLimiterMaxInputLevelDbFs).
static const float kMaxInputLevelLinear =
    static_cast<float>(36766.300710566735);

// Interpolated gain curve using under-approximation to avoid saturation.
class InterpolatedGainCurve {
 public:
  InterpolatedGainCurve();

  InterpolatedGainCurve(const InterpolatedGainCurve&) = delete;
  InterpolatedGainCurve& operator=(const InterpolatedGainCurve&) = delete;

  // Given a non-negative input level (linear scale), returns the scalar factor
  // to apply to a sub-frame.
  float LookUpGainToApply(float input_level) const;

 private:
  explicit InterpolatedGainCurve(const test::InterpolatedParameters& parameters);

  const std::array<float, kInterpolatedGainCurveTotalPoints>
      approximation_params_x_;
  const std::array<float, kInterpolatedGainCurveTotalPoints>
      approximation_params_m_;
  const std::array<float, kInterpolatedGainCurveTotalPoints>
      approximation_params_q_;
};

}  // namespace webrtc_limiter
}  // namespace audiomix

#endif  // AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_INTERPOLATED_GAIN_CURVE_H_
