#include <cstddef>
#include <cstdint>

#include "src/source_queue.h"
#include "tests/test_harness.h"

namespace {

void ExpectBlock(const audiomix::SourceQueue& queue, size_t offset,
                 int16_t value) {
  const int16_t* block = queue.Peek(offset);
  EXPECT_TRUE(block != NULL);
  if (block == NULL) {
    return;
  }
  for (size_t sample = 0; sample < 4; ++sample) {
    EXPECT_EQ(value, block[sample]);
  }
}

void TestPushDropsOldestExistingBlocks() {
  const int16_t initial[] = {1, 1, 1, 1, 2, 2, 2, 2};
  const int16_t replacement[] = {3, 3, 3, 3, 4, 4, 4, 4,
                                 5, 5, 5, 5};
  audiomix::SourceQueue queue(4, 3);

  EXPECT_FALSE(queue.Push(initial, 8));
  EXPECT_EQ(2u, queue.size_blocks());
  ExpectBlock(queue, 0, 1);
  ExpectBlock(queue, 1, 2);

  queue.Consume(1);
  EXPECT_TRUE(queue.Push(replacement, 12));
  EXPECT_EQ(3u, queue.size_blocks());
  ExpectBlock(queue, 0, 3);
  ExpectBlock(queue, 1, 4);
  ExpectBlock(queue, 2, 5);
}

void TestPushWrapsRingSlots() {
  const int16_t initial[] = {1, 1, 1, 1, 2, 2, 2, 2,
                             3, 3, 3, 3};
  const int16_t wrapped[] = {4, 4, 4, 4, 5, 5, 5, 5};
  audiomix::SourceQueue queue(4, 3);

  EXPECT_FALSE(queue.Push(initial, 12));
  queue.Consume(2);
  EXPECT_FALSE(queue.Push(wrapped, 8));
  EXPECT_EQ(3u, queue.size_blocks());
  ExpectBlock(queue, 0, 3);
  ExpectBlock(queue, 1, 4);
  ExpectBlock(queue, 2, 5);
}

void TestPushKeepsNewestOversizedBatchAndConsumeClamps() {
  const int16_t oversized[] = {6, 6, 6, 6, 7, 7, 7, 7,
                               8, 8, 8, 8, 9, 9, 9, 9};
  audiomix::SourceQueue queue(4, 3);

  EXPECT_TRUE(queue.Push(oversized, 16));
  EXPECT_EQ(3u, queue.size_blocks());
  ExpectBlock(queue, 0, 7);
  ExpectBlock(queue, 1, 8);
  ExpectBlock(queue, 2, 9);

  queue.Consume(99);
  EXPECT_EQ(0u, queue.size_blocks());
  EXPECT_TRUE(queue.Peek(0) == NULL);
}

void RunTests() {
  TestPushDropsOldestExistingBlocks();
  TestPushWrapsRingSlots();
  TestPushKeepsNewestOversizedBatchAndConsumeClamps();
}

}  // namespace

TEST_MAIN()
