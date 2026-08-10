/*
 *  Copyright (c) 2018 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#include "third_party/webrtc_limiter/limiter.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace audiomix {
namespace webrtc_limiter {
namespace {

static const float kAttackFirstSubframeInterpolationPower = 8.0f;

void InterpolateFirstSubframe(float last_factor,
                              float current_factor,
                              float* subframe,
                              size_t subframe_size) {
  const int n = static_cast<int>(subframe_size);
  for (int i = 0; i < n; ++i) {
    subframe[i] =
        std::pow(1.0f - i / n, kAttackFirstSubframeInterpolationPower) *
            (last_factor - current_factor) +
        current_factor;
  }
}

}  // namespace

Limiter::Limiter(size_t samples_per_channel)
    : gain_curve_(),
      level_estimator_(samples_per_channel),
      scaling_factors_(),
      per_sample_scaling_factors_(),
      last_scaling_factor_(1.0f),
      samples_per_channel_(samples_per_channel) {}

void Limiter::Process(float* interleaved, size_t channels) {
  if (interleaved == NULL || (channels != 1 && channels != 2)) {
    throw std::invalid_argument(
        "interleaved audio requires 1 (mono) or 2 (stereo) channels");
  }

  const std::array<float, kSubFramesInFrame> level_estimate =
      level_estimator_.ComputeLevel(interleaved, channels);
  scaling_factors_[0] = last_scaling_factor_;
  for (size_t subframe = 0;
       subframe < static_cast<size_t>(kSubFramesInFrame); ++subframe) {
    scaling_factors_[subframe + 1] =
        gain_curve_.LookUpGainToApply(level_estimate[subframe]);
  }

  const size_t subframe_size =
      samples_per_channel_ / static_cast<size_t>(kSubFramesInFrame);
  const bool is_attack = scaling_factors_[0] > scaling_factors_[1];
  if (is_attack) {
    InterpolateFirstSubframe(
        scaling_factors_[0], scaling_factors_[1],
        per_sample_scaling_factors_.data(), subframe_size);
  }

  for (size_t subframe = is_attack ? 1 : 0;
       subframe < static_cast<size_t>(kSubFramesInFrame); ++subframe) {
    const size_t subframe_start = subframe * subframe_size;
    const float scaling_start = scaling_factors_[subframe];
    const float scaling_end = scaling_factors_[subframe + 1];
    const float scaling_diff =
        (scaling_end - scaling_start) / static_cast<float>(subframe_size);
    for (size_t sample = 0; sample < subframe_size; ++sample) {
      per_sample_scaling_factors_[subframe_start + sample] =
          scaling_start + scaling_diff * static_cast<float>(sample);
    }
  }

  for (size_t channel = 0; channel < channels; ++channel) {
    for (size_t sample = 0; sample < samples_per_channel_; ++sample) {
      const float scaling_factor = per_sample_scaling_factors_[sample];
      const size_t index = sample * channels + channel;
      interleaved[index] =
          std::max(kMinFloatS16Value,
                   std::min(interleaved[index] * scaling_factor,
                            kMaxFloatS16Value));
    }
  }

  last_scaling_factor_ = scaling_factors_.back();
}

void Limiter::Reset() {
  level_estimator_.Reset();
  scaling_factors_.fill(0.0f);
  per_sample_scaling_factors_.fill(0.0f);
  last_scaling_factor_ = 1.0f;
}

}  // namespace webrtc_limiter
}  // namespace audiomix
