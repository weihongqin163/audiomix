#include "mix_engine.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace audiomix {

MixEngine::MixEngine(size_t samples_per_channel, size_t channels)
    : channels_(channels),
      samples_10ms_(samples_per_channel * channels),
      total_(samples_10ms_, 0),
      limiter_work_(samples_10ms_, 0.0f) {}

void MixEngine::ClearTotal() {
  std::fill(total_.begin(), total_.end(), 0);
}

void MixEngine::AddToTotal(const int16_t* interleaved) {
  for (size_t sample = 0; sample < samples_10ms_; ++sample) {
    total_[sample] += static_cast<int64_t>(interleaved[sample]);
  }
}

void MixEngine::RenderTarget(const int16_t* self_or_null,
                             webrtc_limiter::Limiter* limiter,
                             int16_t* output) {
  for (size_t sample = 0; sample < samples_10ms_; ++sample) {
    int64_t mixed = total_[sample];
    if (self_or_null != NULL) {
      mixed -= static_cast<int64_t>(self_or_null[sample]);
    }
    limiter_work_[sample] = static_cast<float>(mixed);
  }

  limiter->Process(&limiter_work_[0], channels_);
  for (size_t sample = 0; sample < samples_10ms_; ++sample) {
    const long rounded = std::lrint(limiter_work_[sample]);
    if (rounded < std::numeric_limits<int16_t>::min()) {
      output[sample] = std::numeric_limits<int16_t>::min();
    } else if (rounded > std::numeric_limits<int16_t>::max()) {
      output[sample] = std::numeric_limits<int16_t>::max();
    } else {
      output[sample] = static_cast<int16_t>(rounded);
    }
  }
}

}  // namespace audiomix
