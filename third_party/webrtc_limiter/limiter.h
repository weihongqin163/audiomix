/*
 *  Copyright (c) 2018 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#ifndef AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_LIMITER_H_
#define AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_LIMITER_H_

#include <array>
#include <cstddef>

#include "third_party/webrtc_limiter/agc2_common.h"
#include "third_party/webrtc_limiter/fixed_digital_level_estimator.h"
#include "third_party/webrtc_limiter/interpolated_gain_curve.h"

namespace audiomix {
namespace webrtc_limiter {

class Limiter {
 public:
  explicit Limiter(size_t samples_per_channel);

  void Process(float* interleaved, size_t channels);
  void Reset();

 private:
  InterpolatedGainCurve gain_curve_;
  FixedDigitalLevelEstimator level_estimator_;
  std::array<float, kSubFramesInFrame + 1> scaling_factors_;
  std::array<float, kMaximalNumberOfSamplesPerChannel>
      per_sample_scaling_factors_;
  float last_scaling_factor_;
  size_t samples_per_channel_;
};

}  // namespace webrtc_limiter
}  // namespace audiomix

#endif  // AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_LIMITER_H_
