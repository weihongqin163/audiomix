/*
 *  Copyright (c) 2018 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#include "third_party/webrtc_limiter/fixed_digital_level_estimator.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace audiomix {
namespace webrtc_limiter {
namespace {

static const float kInitialFilterStateLevel = 0.0f;
static const float kAttackFilterConstant = 0.0f;
static const float kDecayFilterConstant = 0.9971259f;

}  // namespace

FixedDigitalLevelEstimator::FixedDigitalLevelEstimator(
    size_t samples_per_channel)
    : samples_per_channel_(samples_per_channel),
      samples_per_subframe_(0),
      filter_state_level_(kInitialFilterStateLevel) {
  if (samples_per_channel == 0 ||
      samples_per_channel >
          static_cast<size_t>(kMaximalNumberOfSamplesPerChannel) ||
      samples_per_channel % static_cast<size_t>(kSubFramesInFrame) != 0) {
    throw std::invalid_argument(
        "samples_per_channel must be a nonzero multiple of 20 no greater "
        "than 480");
  }
  samples_per_subframe_ =
      samples_per_channel_ / static_cast<size_t>(kSubFramesInFrame);
}

std::array<float, kSubFramesInFrame>
FixedDigitalLevelEstimator::ComputeLevel(const float* interleaved,
                                         size_t channels) {
  if (interleaved == NULL || (channels != 1 && channels != 2)) {
    throw std::invalid_argument(
        "interleaved audio requires 1 (mono) or 2 (stereo) channels");
  }

  std::array<float, kSubFramesInFrame> envelope = {{0.0f}};
  for (size_t channel = 0; channel < channels; ++channel) {
    for (size_t subframe = 0;
         subframe < static_cast<size_t>(kSubFramesInFrame); ++subframe) {
      for (size_t sample = 0; sample < samples_per_subframe_; ++sample) {
        const size_t frame_sample =
            subframe * samples_per_subframe_ + sample;
        envelope[subframe] =
            std::max(envelope[subframe],
                     std::abs(interleaved[frame_sample * channels + channel]));
      }
    }
  }

  for (size_t subframe = 0;
       subframe + 1 < static_cast<size_t>(kSubFramesInFrame); ++subframe) {
    if (envelope[subframe] < envelope[subframe + 1]) {
      envelope[subframe] = envelope[subframe + 1];
    }
  }

  for (size_t subframe = 0;
       subframe < static_cast<size_t>(kSubFramesInFrame); ++subframe) {
    const float envelope_value = envelope[subframe];
    if (envelope_value > filter_state_level_) {
      envelope[subframe] = envelope_value * (1.0f - kAttackFilterConstant) +
                           filter_state_level_ * kAttackFilterConstant;
    } else {
      envelope[subframe] = envelope_value * (1.0f - kDecayFilterConstant) +
                           filter_state_level_ * kDecayFilterConstant;
    }
    filter_state_level_ = envelope[subframe];
  }

  return envelope;
}

void FixedDigitalLevelEstimator::Reset() {
  filter_state_level_ = kInitialFilterStateLevel;
}

}  // namespace webrtc_limiter
}  // namespace audiomix
