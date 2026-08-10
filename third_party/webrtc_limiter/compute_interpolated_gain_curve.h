/*
 *  Copyright (c) 2018 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#ifndef AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_COMPUTE_INTERPOLATED_GAIN_CURVE_H_
#define AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_COMPUTE_INTERPOLATED_GAIN_CURVE_H_

#include <array>

#include "third_party/webrtc_limiter/agc2_common.h"

namespace audiomix {
namespace webrtc_limiter {
namespace test {

// Parameters for the pinned interpolated gain curve under-approximation.
struct InterpolatedParameters {
  std::array<float, kInterpolatedGainCurveTotalPoints>
      computed_approximation_params_x;
  std::array<float, kInterpolatedGainCurveTotalPoints>
      computed_approximation_params_m;
  std::array<float, kInterpolatedGainCurveTotalPoints>
      computed_approximation_params_q;
};

InterpolatedParameters ComputeInterpolatedGainCurveApproximationParams();

}  // namespace test
}  // namespace webrtc_limiter
}  // namespace audiomix

#endif  // AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_COMPUTE_INTERPOLATED_GAIN_CURVE_H_
