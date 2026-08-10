#include "source_queue.h"

#include <cstring>

namespace audiomix {

SourceQueue::SourceQueue(size_t samples_per_block, size_t capacity_blocks)
    : samples_per_block_(samples_per_block),
      capacity_blocks_(capacity_blocks),
      storage_(samples_per_block * capacity_blocks),
      head_block_(0),
      size_blocks_(0) {}

bool SourceQueue::Push(const int16_t* samples, size_t sample_count) {
  size_t input_blocks = sample_count / samples_per_block_;
  size_t first_input_block = 0;
  bool dropped = false;

  if (input_blocks > capacity_blocks_) {
    first_input_block = input_blocks - capacity_blocks_;
    input_blocks = capacity_blocks_;
    dropped = true;
  }

  const size_t required_drop =
      size_blocks_ + input_blocks > capacity_blocks_
          ? size_blocks_ + input_blocks - capacity_blocks_
          : 0;
  if (required_drop != 0) {
    head_block_ = (head_block_ + required_drop) % capacity_blocks_;
    size_blocks_ -= required_drop;
    dropped = true;
  }

  for (size_t block = 0; block < input_blocks; ++block) {
    const size_t destination_block =
        (head_block_ + size_blocks_ + block) % capacity_blocks_;
    std::memcpy(&storage_[destination_block * samples_per_block_],
                samples + (first_input_block + block) * samples_per_block_,
                samples_per_block_ * sizeof(int16_t));
  }
  size_blocks_ += input_blocks;
  return dropped;
}

const int16_t* SourceQueue::Peek(size_t block_offset) const {
  if (block_offset >= size_blocks_) {
    return NULL;
  }
  const size_t block = (head_block_ + block_offset) % capacity_blocks_;
  return &storage_[block * samples_per_block_];
}

void SourceQueue::Consume(size_t block_count) {
  const size_t consumed = block_count < size_blocks_ ? block_count : size_blocks_;
  if (consumed == 0) {
    return;
  }
  head_block_ = (head_block_ + consumed) % capacity_blocks_;
  size_blocks_ -= consumed;
}

}  // namespace audiomix
