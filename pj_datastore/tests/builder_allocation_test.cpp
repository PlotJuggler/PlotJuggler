// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// A builder whose rows filled a chunk is emptied and kept (DataWriter::setBuilderAside), so the chunks after it reuse
// its column buffers. Freed and allocated again per chunk, they leave a heap hole per chunk on the Windows heap
// (TECHNICAL_NOTES "Builders kept past a full chunk"), which no portable test sees; the allocations that make the holes
// are counted here instead. A separate executable: it replaces the global operator new.

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <numeric>
#include <string>
#include <vector>

#include "counting_operator_new.hpp"
#include "pj_base/dataset.hpp"
#include "pj_base/types.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/topic_storage.hpp"
#include "pj_datastore/writer.hpp"

namespace PJ {
namespace {

constexpr uint32_t kRows = 4096;
constexpr std::size_t kColumns = 32;
constexpr std::size_t kWarmChunks = 2;
constexpr std::size_t kMeasuredChunks = 8;
// Half a column buffer of one chunk: above what a chunk allocates once (its column list, its stats), below a column
// buffer.
constexpr std::size_t kLarge = kRows * sizeof(int64_t) / 2;

TEST(BuilderAllocationTest, TheCounterSeesOperatorNew) {
  test::countAllocationsOfAtLeast(kLarge);
  const auto before = test::allocationCounts();
  void* block = ::operator new(kLarge);  // a call, not a new-expression: the compiler may not elide it
  const auto after = test::allocationCounts();
  ::operator delete(block);
  EXPECT_EQ(after.large - before.large, 1U) << "operator new is not replaced: the test below would pass on anything";
}

TEST(BuilderAllocationTest, ChunksPastAFullOneReuseItsBuildersColumnBuffers) {
  DataEngine engine;
  DataWriter writer = engine.createWriter();
  const auto dataset = engine.createDataset(DatasetDescriptor{.source_name = "allocations", .time_domain_id = 0});
  ASSERT_TRUE(dataset.has_value());
  const auto topic = writer.registerTopic(*dataset, TopicDescriptor{.name = "topic", .max_chunk_rows = kRows});
  ASSERT_TRUE(topic.has_value());
  for (std::size_t c = 0; c < kColumns; ++c) {
    ASSERT_TRUE(writer.ensureColumn(*topic, "c" + std::to_string(c), PrimitiveType::kInt64).has_value());
  }

  // Constant columns: sealed inline, so a sealed chunk allocates no buffer per column and every large allocation
  // per column is a builder's.
  const std::vector<int64_t> values(kRows, 7);
  std::vector<ColumnData> columns;
  for (std::size_t c = 0; c < kColumns; ++c) {
    columns.push_back(ColumnData::int64(c, values));
  }
  std::vector<Timestamp> timestamps((kWarmChunks + kMeasuredChunks) * kRows);
  std::iota(timestamps.begin(), timestamps.end(), Timestamp{0});
  const auto append = [&](std::size_t chunk) {
    return writer.appendColumns(*topic, Span<const Timestamp>(timestamps.data() + (chunk * kRows), kRows), columns)
        .has_value();
  };

  for (std::size_t chunk = 0; chunk < kWarmChunks; ++chunk) {
    ASSERT_TRUE(append(chunk));
  }
  test::countAllocationsOfAtLeast(kLarge);
  const auto before = test::allocationCounts();
  bool appended = true;
  for (std::size_t chunk = kWarmChunks; chunk < kWarmChunks + kMeasuredChunks; ++chunk) {
    appended = append(chunk) && appended;
  }
  const auto after = test::allocationCounts();
  ASSERT_TRUE(appended);

  // Kept: the timestamps, which seal() moves into the chunk, are allocated again; the columns' buffers are not. A new
  // builder per chunk allocates every column's buffer again: kColumns per chunk.
  const uint64_t large = after.large - before.large;
  EXPECT_LT(large, kMeasuredChunks * kColumns / 2)
      << large << " allocations of " << kLarge << " bytes or more over " << kMeasuredChunks << " chunks of " << kColumns
      << " columns (" << (after.all - before.all) << " allocations in all)";

  engine.commitChunks(writer.flushAll());
  const auto& chunks = engine.getTopicStorage(*topic)->sealedChunks();
  ASSERT_EQ(chunks.size(), kWarmChunks + kMeasuredChunks);
  for (std::size_t k = 0; k < chunks.size(); ++k) {
    EXPECT_EQ(chunks[k].stats.row_count, kRows);
    EXPECT_EQ(chunks[k].timestamps.front(), static_cast<Timestamp>(k * kRows));
    EXPECT_EQ(chunks[k].readNumericAsInt64(kColumns - 1, kRows - 1), 7);
  }
}

}  // namespace
}  // namespace PJ
