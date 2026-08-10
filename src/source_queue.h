#ifndef AUDIOMIX_SRC_SOURCE_QUEUE_H_
#define AUDIOMIX_SRC_SOURCE_QUEUE_H_

#include <cstddef>
#include <cstdint>
#include <vector>

namespace audiomix {

class SourceQueue {
 public:
  SourceQueue(size_t samples_per_block, size_t capacity_blocks);

  bool Push(const int16_t* samples, size_t sample_count);
  const int16_t* Peek(size_t block_offset) const;
  void Consume(size_t block_count);

  size_t size_blocks() const { return size_blocks_; }

 private:
  const size_t samples_per_block_;
  const size_t capacity_blocks_;
  std::vector<int16_t> storage_;
  size_t head_block_;
  size_t size_blocks_;
};

}  // namespace audiomix

#endif  // AUDIOMIX_SRC_SOURCE_QUEUE_H_
