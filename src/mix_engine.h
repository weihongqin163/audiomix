#ifndef AUDIOMIX_SRC_MIX_ENGINE_H_
#define AUDIOMIX_SRC_MIX_ENGINE_H_

#include <cstddef>
#include <cstdint>
#include <vector>

#include "third_party/webrtc_limiter/limiter.h"

namespace audiomix {

class MixEngine {
 public:
  MixEngine(size_t samples_per_channel, size_t channels);
  void ClearTotal();
  void AddToTotal(const int16_t* interleaved);
  void RenderTarget(const int16_t* self_or_null,
                    webrtc_limiter::Limiter* limiter,
                    int16_t* output);

 private:
  size_t channels_;
  size_t samples_10ms_;
  std::vector<int64_t> total_;
  std::vector<float> limiter_work_;
};

}  // namespace audiomix

#endif  // AUDIOMIX_SRC_MIX_ENGINE_H_
