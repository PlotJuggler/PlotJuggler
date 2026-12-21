// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// What a file load leaves on the heap. Writes many topics of different widths and rates through one DataWriter, as a
// loader plugin does, then prints what the store holds and the process heap around it:
//   bulk  each topic's rows in Arrow batches, through arrow_import::importArrowStream (the host's appendArrowStream);
//   rows  each message as a row (beginRow, set, finishRow).
// Topic i has 3 to 16 columns, mostly float32 with some float64, 8-, 16- and 32-bit integers, and a share of the rows
// that falls with i, so a few topics carry most of them and many fill few chunks. Messages arrive in time order across
// topics, the rows are committed every commit_ms (FileLoader's flush interval by default) and every topic's last chunk
// is re-encoded at the end (DatastoreSourceWriteHost::finish), as in the app. Run each mode in its own process: a heap
// is not reset between runs. The heap census is Windows (the process heap the CRT allocates from) and glibc only;
// elsewhere it prints the counts alone. "allocations" counts operator new only, not nanoarrow's malloc.
// TECHNICAL_NOTES "Builders kept past a full chunk" has the numbers.
// Run: ./build/pj_datastore/builder_heap_benchmark rows|bulk [rows] [topics] [batch_rows] [commit_ms]

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <queue>
#include <string>
#include <utility>
#include <vector>

#include "../tests/counting_operator_new.hpp"
#include "nanoarrow/nanoarrow.h"
#include "nanoarrow/nanoarrow.hpp"
#include "pj_base/dataset.hpp"
#include "pj_base/types.hpp"
#include "pj_datastore/arrow_import.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/topic_storage.hpp"
#include "pj_datastore/writer.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
// windows.h first
#include <psapi.h>
#elif defined(__GLIBC__)
#include <malloc.h>
#endif

namespace {

using PJ::PrimitiveType;
using PJ::Timestamp;

constexpr Timestamp kDurationNs = Timestamp{3600} * 1'000'000'000;

struct Kind {
  PrimitiveType pj;
  ArrowType arrow;
};

// Mostly float32, as sensor logs are; the integer kinds are the ones the importer widens into a buffer per batch.
constexpr Kind kKinds[] = {
    {PrimitiveType::kFloat32, NANOARROW_TYPE_FLOAT}, {PrimitiveType::kFloat32, NANOARROW_TYPE_FLOAT},
    {PrimitiveType::kFloat32, NANOARROW_TYPE_FLOAT}, {PrimitiveType::kFloat32, NANOARROW_TYPE_FLOAT},
    {PrimitiveType::kFloat32, NANOARROW_TYPE_FLOAT}, {PrimitiveType::kFloat64, NANOARROW_TYPE_DOUBLE},
    {PrimitiveType::kUint8, NANOARROW_TYPE_UINT8},   {PrimitiveType::kUint16, NANOARROW_TYPE_UINT16},
    {PrimitiveType::kInt16, NANOARROW_TYPE_INT16},   {PrimitiveType::kUint32, NANOARROW_TYPE_UINT32},
};

bool isFloat(PrimitiveType type) {
  return type == PrimitiveType::kFloat32 || type == PrimitiveType::kFloat64;
}
bool isSigned(PrimitiveType type) {
  return type == PrimitiveType::kInt8 || type == PrimitiveType::kInt16 || type == PrimitiveType::kInt32 ||
         type == PrimitiveType::kInt64;
}

struct Topic {
  PJ::TopicId id = 0;
  std::vector<Kind> columns;
  uint64_t rows = 0;
  Timestamp period = 0;
  Timestamp offset = 0;
  uint64_t batch_first = 0;  // bulk: the first row not yet sent
  std::vector<PJ::arrow_import::ArrowColumnMapping> mappings;
  nanoarrow::UniqueSchema schema;

  [[nodiscard]] Timestamp timestampOf(uint64_t row) const {
    return offset + (static_cast<Timestamp>(row) * period);
  }
};

// Smooth fractions for float columns (raw once sealed, as measurements are), small whole numbers for integer ones.
double cellValue(std::size_t topic_index, const Topic& topic, std::size_t col, uint64_t row) {
  if (isFloat(topic.columns[col].pj)) {
    return std::sin(
               (static_cast<double>(row) * 0.001 * static_cast<double>(col + 1)) + static_cast<double>(topic_index)) *
           10.0 * static_cast<double>(col + 1);
  }
  return static_cast<double>((row / (col + 1)) % 100);  // inside every integer kind
}

void setCell(PJ::DataWriter& writer, const Topic& topic, std::size_t col, double value) {
  const PrimitiveType type = topic.columns[col].pj;
  if (type == PrimitiveType::kFloat32) {
    writer.set<float>(topic.id, col, static_cast<float>(value));
  } else if (type == PrimitiveType::kFloat64) {
    writer.set<double>(topic.id, col, value);
  } else if (isSigned(type)) {
    writer.set<int64_t>(topic.id, col, static_cast<int64_t>(value));
  } else {
    writer.set<uint64_t>(topic.id, col, static_cast<uint64_t>(value));
  }
}

// Sends rows [topic.batch_first, end) as one Arrow batch, as a plugin's appendArrowStream does.
bool sendBatch(PJ::DataWriter& writer, Topic& topic, std::size_t topic_index, uint64_t end) {
  const uint64_t first = topic.batch_first;
  if (end <= first) {
    return true;
  }
  const auto n = static_cast<int64_t>(end - first);
  nanoarrow::UniqueArray array;
  if (ArrowArrayInitFromSchema(array.get(), topic.schema.get(), nullptr) != NANOARROW_OK ||
      ArrowArrayStartAppending(array.get()) != NANOARROW_OK || ArrowArrayReserve(array.get(), n) != NANOARROW_OK) {
    return false;
  }
  for (uint64_t row = first; row < end; ++row) {
    if (ArrowArrayAppendInt(array->children[0], topic.timestampOf(row)) != NANOARROW_OK) {
      return false;
    }
  }
  for (std::size_t col = 0; col < topic.columns.size(); ++col) {
    ArrowArray* child = array->children[col + 1];
    const PrimitiveType type = topic.columns[col].pj;
    for (uint64_t row = first; row < end; ++row) {
      const double value = cellValue(topic_index, topic, col, row);
      int rc = NANOARROW_OK;
      if (isFloat(type)) {
        rc = ArrowArrayAppendDouble(child, value);
      } else if (isSigned(type)) {
        rc = ArrowArrayAppendInt(child, static_cast<int64_t>(value));
      } else {
        rc = ArrowArrayAppendUInt(child, static_cast<uint64_t>(value));
      }
      if (rc != NANOARROW_OK) {
        std::fprintf(stderr, "cannot append %g to column %zu of topic %zu\n", value, col, topic_index);
        return false;
      }
    }
  }
  // Filled column by column: ArrowArrayFinishElement wants the children one row ahead.
  array->length = n;
  array->null_count = 0;
  ArrowError error{};
  if (ArrowArrayFinishBuildingDefault(array.get(), &error) != NANOARROW_OK) {
    std::fprintf(stderr, "ArrowArrayFinishBuildingDefault: %s\n", error.message);
    return false;
  }
  nanoarrow::UniqueSchema stream_schema;
  nanoarrow::UniqueArrayStream stream;
  if (ArrowSchemaDeepCopy(topic.schema.get(), stream_schema.get()) != NANOARROW_OK ||
      ArrowBasicArrayStreamInit(stream.get(), stream_schema.get(), 1) != NANOARROW_OK) {
    return false;
  }
  ArrowBasicArrayStreamSetArray(stream.get(), 0, array.get());
  const auto status = PJ::arrow_import::importArrowStream(writer, topic.id, stream.get(), topic.mappings, 0);
  if (!status.has_value()) {
    std::fprintf(stderr, "importArrowStream: %s\n", status.error().c_str());
    return false;
  }
  topic.batch_first = end;
  return true;
}

struct Heap {
  bool known = false;
  uint64_t busy_bytes = 0;
  uint64_t free_bytes = 0;
  uint64_t free_blocks = 0;
  uint64_t private_bytes = 0;
};

// Allocates nothing while the heap is locked.
Heap censusOfTheHeap() {
  Heap heap;
#if defined(_WIN32)
  HANDLE process_heap = GetProcessHeap();
  if (HeapLock(process_heap) != 0) {
    PROCESS_HEAP_ENTRY entry{};
    entry.lpData = nullptr;
    while (HeapWalk(process_heap, &entry) != 0) {
      if ((entry.wFlags & PROCESS_HEAP_ENTRY_BUSY) != 0) {
        heap.busy_bytes += entry.cbData;
      } else if ((entry.wFlags & (PROCESS_HEAP_REGION | PROCESS_HEAP_UNCOMMITTED_RANGE)) == 0) {
        heap.free_bytes += entry.cbData;
        ++heap.free_blocks;
      }
    }
    HeapUnlock(process_heap);
    heap.known = true;
  }
  PROCESS_MEMORY_COUNTERS_EX counters{};
  if (GetProcessMemoryInfo(
          GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
          static_cast<DWORD>(sizeof(counters))) != 0) {
    heap.private_bytes = counters.PrivateUsage;
  }
#elif defined(__GLIBC__) && (__GLIBC__ > 2 || (__GLIBC__ == 2 && __GLIBC_MINOR__ >= 33))
  const struct mallinfo2 info = mallinfo2();
  heap.busy_bytes = info.uordblks;
  heap.free_bytes = info.fordblks;
  heap.free_blocks = info.ordblks;
  heap.known = true;
#endif
  return heap;
}

double mib(uint64_t bytes) {
  return static_cast<double>(bytes) / (1024.0 * 1024.0);
}

uint64_t argOr(int argc, char** argv, int index, uint64_t fallback) {
  return argc > index ? std::strtoull(argv[index], nullptr, 10) : fallback;
}

}  // namespace

int main(int argc, char** argv) {
  const bool bulk = argc > 1 && std::strcmp(argv[1], "bulk") == 0;
  if (argc < 2 || (!bulk && std::strcmp(argv[1], "rows") != 0)) {
    std::fprintf(stderr, "usage: %s rows|bulk [rows] [topics] [batch_rows] [commit_ms]\n", argv[0]);
    return 2;
  }
  const uint64_t total_rows = argOr(argc, argv, 2, 20'000'000);
  const uint64_t topic_count = argOr(argc, argv, 3, 64);
  const uint64_t batch_rows = argOr(argc, argv, 4, 4096);
  const uint64_t commit_ms = argOr(argc, argv, 5, 250);
  if (total_rows == 0 || topic_count == 0 || batch_rows == 0 || commit_ms == 0) {
    std::fprintf(stderr, "every argument must be positive\n");
    return 2;
  }

  PJ::DataEngine engine;
  PJ::DataWriter writer = engine.createWriter();
  const auto dataset = engine.createDataset(PJ::DatasetDescriptor{.source_name = "load", .time_domain_id = 0});
  if (!dataset.has_value()) {
    std::fprintf(stderr, "cannot create the dataset: %s\n", dataset.error().c_str());
    return 1;
  }

  // Topic i takes a share of the rows proportional to 1 / (1 + i / 4)^2.
  std::vector<double> shares(topic_count);
  double share_sum = 0.0;
  for (uint64_t i = 0; i < topic_count; ++i) {
    const double falloff = 1.0 + (static_cast<double>(i) / 4.0);
    shares[i] = 1.0 / (falloff * falloff);
    share_sum += shares[i];
  }

  std::vector<Topic> topics(topic_count);
  uint64_t planned_rows = 0;
  std::size_t column_count = 0;
  for (std::size_t t = 0; t < topics.size(); ++t) {
    Topic& topic = topics[t];
    const std::string name = "topic_" + std::to_string(t);
    const auto id = writer.registerTopic(*dataset, PJ::TopicDescriptor{.name = name});
    if (!id.has_value()) {
      std::fprintf(stderr, "cannot register %s: %s\n", name.c_str(), id.error().c_str());
      return 1;
    }
    topic.id = *id;
    const std::size_t width = 3 + ((t * 5) % 14);
    if (ArrowSchemaInitFromType(topic.schema.get(), NANOARROW_TYPE_STRUCT) != NANOARROW_OK ||
        ArrowSchemaAllocateChildren(topic.schema.get(), static_cast<int64_t>(width + 1)) != NANOARROW_OK) {
      return 1;
    }
    ArrowSchemaInit(topic.schema->children[0]);
    (void)ArrowSchemaSetType(topic.schema->children[0], NANOARROW_TYPE_INT64);
    (void)ArrowSchemaSetName(topic.schema->children[0], "timestamp");
    for (std::size_t col = 0; col < width; ++col) {
      const Kind kind = kKinds[(t + (col * 3)) % std::size(kKinds)];
      const std::string field = "f" + std::to_string(col);
      if (!writer.ensureColumn(topic.id, field, kind.pj).has_value()) {
        std::fprintf(stderr, "cannot add %s.%s\n", name.c_str(), field.c_str());
        return 1;
      }
      topic.columns.push_back(kind);
      ArrowSchemaInit(topic.schema->children[col + 1]);
      (void)ArrowSchemaSetType(topic.schema->children[col + 1], kind.arrow);
      (void)ArrowSchemaSetName(topic.schema->children[col + 1], field.c_str());
      topic.mappings.push_back(
          {.arrow_column_index = static_cast<int>(col + 1),
           .pj_column_index = col,
           .pj_type = kind.pj,
           .field_name = field});
    }
    column_count += width;
    topic.rows = std::max<uint64_t>(1, static_cast<uint64_t>(static_cast<double>(total_rows) * shares[t] / share_sum));
    topic.period = std::max<Timestamp>(1, kDurationNs / static_cast<Timestamp>(topic.rows));
    topic.offset = static_cast<Timestamp>(t) * 997;  // topics do not tick together
    planned_rows += topic.rows;
  }

  // Next message of each topic, earliest first.
  using Next = std::pair<Timestamp, std::size_t>;
  std::priority_queue<Next, std::vector<Next>, std::greater<>> queue;
  std::vector<uint64_t> written(topics.size(), 0);
  for (std::size_t t = 0; t < topics.size(); ++t) {
    queue.emplace(topics[t].timestampOf(0), t);
  }

  const PJ::test::AllocationCounts before = PJ::test::allocationCounts();
  const auto start = std::chrono::steady_clock::now();
  auto last_commit = start;
  uint64_t commits = 0;
  uint64_t since_clock_check = 0;
  while (!queue.empty()) {
    const auto [timestamp, t] = queue.top();
    queue.pop();
    Topic& topic = topics[t];
    const uint64_t row = written[t]++;
    if (bulk) {
      if (written[t] - topic.batch_first == batch_rows && !sendBatch(writer, topic, t, written[t])) {
        return 1;
      }
    } else {
      (void)writer.beginRow(topic.id, timestamp);
      for (std::size_t col = 0; col < topic.columns.size(); ++col) {
        setCell(writer, topic, col, cellValue(t, topic, col, row));
      }
      (void)writer.finishRow(topic.id);
    }
    if (written[t] < topic.rows) {
      queue.emplace(topic.timestampOf(written[t]), t);
    }
    if (++since_clock_check == 4096) {
      since_clock_check = 0;
      const auto now = std::chrono::steady_clock::now();
      if (now - last_commit >= std::chrono::milliseconds(commit_ms)) {
        (void)writer.commitRows();
        ++commits;
        last_commit = now;
      }
    }
  }
  // The plugin's end of load: every topic's remainder; then the host's: a commit and the last chunks re-encoded.
  if (bulk) {
    for (std::size_t t = 0; t < topics.size(); ++t) {
      if (!sendBatch(writer, topics[t], t, written[t])) {
        return 1;
      }
    }
  }
  (void)writer.commitRows();
  ++commits;
  std::size_t chunks = 0;
  uint64_t stored_bytes = 0;
  {
    const auto lock = engine.lockEngine();
    for (const Topic& topic : topics) {
      PJ::TopicStorage* storage = engine.getTopicStorage(topic.id);
      storage->compactLastChunk();
      chunks += storage->sealedChunks().size();
      stored_bytes += storage->metadata().total_byte_size;
    }
  }
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  const PJ::test::AllocationCounts after = PJ::test::allocationCounts();
  const Heap heap = censusOfTheHeap();

  std::printf("mode            %s\n", bulk ? "bulk (Arrow batches)" : "rows (beginRow/finishRow)");
  std::printf(
      "rows            %llu in %zu topics, %zu columns\n", static_cast<unsigned long long>(planned_rows), topics.size(),
      column_count);
  std::printf("batch rows      %llu\n", static_cast<unsigned long long>(batch_rows));
  std::printf(
      "commits         %llu, every %llu ms\n", static_cast<unsigned long long>(commits),
      static_cast<unsigned long long>(commit_ms));
  std::printf("time            %.2f s\n", seconds);
  std::printf("chunks          %zu\n", chunks);
  std::printf("stored bytes    %.1f MiB (total_byte_size)\n", mib(stored_bytes));
  std::printf("allocations     %llu\n", static_cast<unsigned long long>(after.all - before.all));
  if (heap.known) {
    std::printf("heap live       %.1f MiB\n", mib(heap.busy_bytes));
    std::printf(
        "heap free       %.1f MiB in %llu blocks\n", mib(heap.free_bytes),
        static_cast<unsigned long long>(heap.free_blocks));
  } else {
    std::printf("heap            no census on this platform\n");
  }
  if (heap.private_bytes > 0) {
    std::printf("private bytes   %.1f MiB\n", mib(heap.private_bytes));
  }
  return 0;
}
