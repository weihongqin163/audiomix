/*
 *  Copyright (c) 2018 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#ifndef AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_FIXED_DIGITAL_LEVEL_ESTIMATOR_H_
#define AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_FIXED_DIGITAL_LEVEL_ESTIMATOR_H_

#include <array>
#include <cstddef>

#include "third_party/webrtc_limiter/agc2_common.h"

namespace audiomix {
namespace webrtc_limiter {

// Produces a smooth signal level estimate from an interleaved FloatS16 frame.
class FixedDigitalLevelEstimator {
 public:
  explicit FixedDigitalLevelEstimator(size_t samples_per_channel);

  std::array<float, kSubFramesInFrame> ComputeLevel(
      const float* interleaved, size_t channels);

  void Reset();

 private:
  size_t samples_per_channel_;
  size_t samples_per_subframe_;
  float filter_state_level_;
};

}  // namespace webrtc_limiter
}  // namespace audiomix

#endif  // AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_FIXED_DIGITAL_LEVEL_ESTIMATOR_H_
