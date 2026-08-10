/*
 *  Copyright (c) 2018 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#include "third_party/webrtc_limiter/interpolated_gain_curve.h"

#include <algorithm>
#include <iterator>

namespace audiomix {
namespace webrtc_limiter {

InterpolatedGainCurve::InterpolatedGainCurve()
    : InterpolatedGainCurve(
          test::ComputeInterpolatedGainCurveApproximationParams()) {}

InterpolatedGainCurve::InterpolatedGainCurve(
    const test::InterpolatedParameters& parameters)
    : approximation_params_x_(parameters.computed_approximation_params_x),
      approximation_params_m_(parameters.computed_approximation_params_m),
      approximation_params_q_(parameters.computed_approximation_params_q) {}

// Looks up a gain to apply given a non-negative input level.
float InterpolatedGainCurve::LookUpGainToApply(float input_level) const {
  if (!(input_level > approximation_params_x_[0])) {
    // Identity region.
    return 1.0f;
  }

  if (input_level >= kMaxInputLevelLinear) {
    // Target the largest FloatS16 value instead of clipping at 32768.
    return kMaxFloatS16Value / input_level;
  }

  // Knee and limiter regions; find the linear piece index.
  std::array<float, kInterpolatedGainCurveTotalPoints>::const_iterator it =
      std::lower_bound(approximation_params_x_.begin(),
                       approximation_params_x_.end(), input_level);
  const size_t index = std::distance(approximation_params_x_.begin(), it) - 1;

  // Piece-wise linear interpolation.
  const float gain = approximation_params_m_[index] * input_level +
                     approximation_params_q_[index];
  return gain;
}

}  // namespace webrtc_limiter
}  // namespace audiomix
