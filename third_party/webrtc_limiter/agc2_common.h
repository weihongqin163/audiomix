/*
 *  Copyright (c) 2018 The WebRTC project authors. All Rights Reserved.
 *
 *  Use of this source code is governed by a BSD-style license
 *  that can be found in the LICENSE file in the root of the source
 *  tree. An additional intellectual property rights grant can be found
 *  in the file PATENTS.  All contributing project authors may
 *  be found in the AUTHORS file in the root of the source tree.
 */

#ifndef AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_AGC2_COMMON_H_
#define AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_AGC2_COMMON_H_

namespace audiomix {
namespace webrtc_limiter {

static const float kMinFloatS16Value = -32768.0f;
static const float kMaxFloatS16Value = 32767.0f;
static const float kMaxAbsFloatS16Value = 32768.0f;

static const int kFrameDurationMs = 10;
static const int kSubFramesInFrame = 20;
static const int kMaximalNumberOfSamplesPerChannel = 480;

// Number of interpolation points for each region of the limiter.
// These values have been tuned to limit the interpolated gain curve error given
// the limiter parameters and allowing a maximum error of +/- 32768^-1.
static const int kInterpolatedGainCurveKneePoints = 22;
static const int kInterpolatedGainCurveBeyondKneePoints = 10;
static const int kInterpolatedGainCurveTotalPoints =
    kInterpolatedGainCurveKneePoints + kInterpolatedGainCurveBeyondKneePoints;

}  // namespace webrtc_limiter
}  // namespace audiomix

#endif  // AUDIOMIX_THIRD_PARTY_WEBRTC_LIMITER_AGC2_COMMON_H_
