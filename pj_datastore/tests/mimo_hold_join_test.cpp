// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// MimoJoin::kHold: a MIMO node over inputs whose timestamps differ.

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "pj_base/dataset.hpp"
#include "pj_base/type_tree.hpp"
#include "pj_base/types.hpp"
#include "pj_datastore/chunk.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/incremental_engine.hpp"
#include "pj_datastore/query.hpp"
#include "pj_datastore/topic_storage.hpp"
#include "pj_datastore/writer.hpp"

namespace PJ {
namespace {

constexpr PJ::Timestamp kSec = 1'000'000'000LL;

using Rows = std::vector<std::pair<PJ::Timestamp, double>>;

PJ::DatasetId makeDataset(DataEngine& engine) {
  return *engine.createDataset(PJ::DatasetDescriptor{.source_name = "test", .time_domain_id = 0});
}

PJ::TopicId makeScalarTopic(DataEngine& engine, PJ::DatasetId ds, const std::string& name) {
  DataWriter writer = engine.createWriter();
  return writer.registerScalarSeries(ds, name, PJ::NumericType::kFloat64)->topic_id;
}

// Commits one row per (timestamp, value) pair to a single-column topic.
void appendRows(DataEngine& engine, PJ::TopicId tid, const Rows& rows) {
  DataWriter writer = engine.createWriter();
  for (const auto& [ts, v] : rows) {
    (void)writer.beginRow(tid, ts);
    writer.set(tid, 0, v);
    (void)writer.finishRow(tid);
  }
  engine.commitChunks(writer.flushAll());
}

Rows collectRows(DataEngine& engine, PJ::TopicId tid) {
  const TopicStorage* storage = engine.getTopicStorage(tid);
  Rows out;
  if (storage == nullptr) {
    return out;
  }
  auto cursor = rangeQuery(
      storage->sealedChunks(), std::numeric_limits<PJ::Timestamp>::min(), std::numeric_limits<PJ::Timestamp>::max());
  cursor.forEach(
      [&](const SampleRow& row) { out.emplace_back(row.timestamp, row.chunk->readNumericAsDouble(0, row.row_index)); });
  return out;
}

void run(IncrementalEngine& derived, std::vector<PJ::TopicId> changed) {
  derived.onSourceCommitted(changed);
  ASSERT_TRUE(derived.scheduleAll().has_value());
}

// inputs[0] + 1000 * inputs[1]: the output shows which sample of each input a row used. Counts resets, so a test can
// tell an incremental run from a replay.
class TagMimo : public IMIMOTransform {
 public:
  explicit TagMimo(int* resets = nullptr) : resets_(resets) {}

  void reset() override {
    if (resets_ != nullptr) {
      ++*resets_;
    }
  }

  std::vector<StorageKind> outputKinds(PJ::Span<const StorageKind> /*input_kinds*/) const override {
    return {StorageKind::kFloat64};
  }

  bool calculate(
      PJ::Timestamp time, PJ::Span<const VarValue> inputs, PJ::Timestamp& out_time,
      std::vector<VarValue>& output) override {
    out_time = time;
    output[0] = std::get<double>(inputs[0]) + 1000.0 * std::get<double>(inputs[1]);
    return true;
  }

 private:
  int* resets_;
};

MimoJoin hold(std::size_t clock = 0, std::optional<PJ::Timestamp> max_age = std::nullopt) {
  return MimoJoin{.mode = MimoJoin::Mode::kHold, .clock_input = clock, .max_age = max_age};
}

// A clock at 0..9 s (value i) and a held input at 0.5, 3.5, 6.5 s (values 1, 2, 3).
struct TwoTopics {
  DataEngine engine;
  IncrementalEngine derived{engine};
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId a = makeScalarTopic(engine, ds, "a");
  PJ::TopicId b = makeScalarTopic(engine, ds, "b");

  void fill() {
    Rows clock;
    for (int i = 0; i < 10; ++i) {
      clock.emplace_back(i * kSec, i);
    }
    appendRows(engine, a, clock);
    appendRows(engine, b, {{kSec / 2, 1.0}, {7 * kSec / 2, 2.0}, {13 * kSec / 2, 3.0}});
  }
};

TEST(MimoHoldJoinTest, ExactJoinOverTheseInputsEmitsNothing) {
  TwoTopics f;
  f.fill();
  auto node = f.derived.addMimoTransform({f.a, f.b}, {"out"}, f.ds, std::make_unique<TagMimo>());
  ASSERT_TRUE(node.has_value()) << node.error();
  run(f.derived, {f.a, f.b});
  EXPECT_TRUE(collectRows(f.engine, f.derived.outputTopics(*node)[0]).empty());
}

TEST(MimoHoldJoinTest, HoldsTheLatestSampleUpToTheSettledEdge) {
  TwoTopics f;
  f.fill();
  auto node = f.derived.addMimoTransform({f.a, f.b}, {"out"}, f.ds, std::make_unique<TagMimo>(), {}, {}, hold());
  ASSERT_TRUE(node.has_value()) << node.error();
  run(f.derived, {f.a, f.b});

  // No row at 0 s (before b's first sample); none past 6.5 s (b's newest sample: a later one could still land there).
  const Rows expected = {{1 * kSec, 1001}, {2 * kSec, 1002}, {3 * kSec, 1003},
                         {4 * kSec, 2004}, {5 * kSec, 2005}, {6 * kSec, 2006}};
  EXPECT_EQ(collectRows(f.engine, f.derived.outputTopics(*node)[0]), expected);
}

TEST(MimoHoldJoinTest, HeldInputAdvancingReleasesTheWaitingRowsWithoutAReplay) {
  TwoTopics f;
  f.fill();
  int resets = 0;
  auto node = f.derived.addMimoTransform({f.a, f.b}, {"out"}, f.ds, std::make_unique<TagMimo>(&resets), {}, {}, hold());
  ASSERT_TRUE(node.has_value()) << node.error();
  run(f.derived, {f.a, f.b});
  ASSERT_EQ(collectRows(f.engine, f.derived.outputTopics(*node)[0]).size(), 6u);

  appendRows(f.engine, f.b, {{19 * kSec / 2, 4.0}});
  run(f.derived, {f.b});

  const Rows rows = collectRows(f.engine, f.derived.outputTopics(*node)[0]);
  ASSERT_EQ(rows.size(), 9u);
  EXPECT_EQ(rows[6], std::make_pair(7 * kSec, 3007.0));
  EXPECT_EQ(rows[8], std::make_pair(9 * kSec, 3009.0));
  EXPECT_EQ(resets, 0);
}

TEST(MimoHoldJoinTest, AHeldSampleAtTheClockTimeIsUsed) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId a = makeScalarTopic(engine, ds, "a");
  const PJ::TopicId b = makeScalarTopic(engine, ds, "b");
  appendRows(engine, a, {{1 * kSec, 1}, {2 * kSec, 2}, {3 * kSec, 3}});
  appendRows(engine, b, {{1 * kSec, 5}, {2 * kSec, 6}, {3 * kSec, 7}});
  auto node = derived.addMimoTransform({a, b}, {"out"}, ds, std::make_unique<TagMimo>(), {}, {}, hold());
  ASSERT_TRUE(node.has_value()) << node.error();
  run(derived, {a, b});
  const Rows expected = {{1 * kSec, 5001}, {2 * kSec, 6002}, {3 * kSec, 7003}};
  EXPECT_EQ(collectRows(engine, derived.outputTopics(*node)[0]), expected);
}

TEST(MimoHoldJoinTest, ClockInputChoosesTheOutputTimestamps) {
  TwoTopics f;
  f.fill();
  auto node = f.derived.addMimoTransform({f.a, f.b}, {"out"}, f.ds, std::make_unique<TagMimo>(), {}, {}, hold(1));
  ASSERT_TRUE(node.has_value()) << node.error();
  run(f.derived, {f.a, f.b});
  // Rows at b's samples, a held; a's newest sample (9 s) is past all of them.
  const Rows expected = {{kSec / 2, 1000}, {7 * kSec / 2, 2003}, {13 * kSec / 2, 3006}};
  EXPECT_EQ(collectRows(f.engine, f.derived.outputTopics(*node)[0]), expected);
}

TEST(MimoHoldJoinTest, MaxAgeDropsRowsWhoseHeldSampleIsTooOld) {
  TwoTopics f;
  f.fill();
  auto node =
      f.derived.addMimoTransform({f.a, f.b}, {"out"}, f.ds, std::make_unique<TagMimo>(), {}, {}, hold(0, 3 * kSec / 2));
  ASSERT_TRUE(node.has_value()) << node.error();
  run(f.derived, {f.a, f.b});
  // b's sample at 0.5 s is too old at 3 s, the one at 3.5 s at 6 s (the one at 6.5 s is still in the future).
  const Rows expected = {{1 * kSec, 1001}, {2 * kSec, 1002}, {4 * kSec, 2004}, {5 * kSec, 2005}};
  EXPECT_EQ(collectRows(f.engine, f.derived.outputTopics(*node)[0]), expected);
}

TEST(MimoHoldJoinTest, FieldsOfOneMessageGiveTheExactJoinsRowsAndANullCarriesThePreviousValue) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  DataWriter writer = engine.createWriter();
  const auto schema =
      makeStruct("xy", {makePrimitive("x", PrimitiveType::kFloat64), makePrimitive("y", PrimitiveType::kFloat64)});
  TopicDescriptor td;
  td.name = "xy";
  td.schema_id = *writer.registerSchema("xy", schema);
  td.dataset_id = ds;
  const PJ::TopicId tid = *writer.registerTopic(ds, td);
  for (int i = 0; i < 5; ++i) {
    (void)writer.beginRow(tid, i * kSec);
    writer.set(tid, 0, static_cast<double>(i));
    if (i != 2) {  // y is null at 2 s
      writer.set(tid, 1, static_cast<double>(10 + i));
    }
    (void)writer.finishRow(tid);
  }
  engine.commitChunks(writer.flushAll());

  auto exact = derived.addMimoTransform({tid, tid}, {"exact"}, ds, std::make_unique<TagMimo>(), {0, 1});
  auto held = derived.addMimoTransform({tid, tid}, {"held"}, ds, std::make_unique<TagMimo>(), {0, 1}, {}, hold());
  ASSERT_TRUE(exact.has_value()) << exact.error();
  ASSERT_TRUE(held.has_value()) << held.error();
  run(derived, {tid});

  const Rows exact_rows = {{0, 10000}, {1 * kSec, 11001}, {3 * kSec, 13003}, {4 * kSec, 14004}};
  const Rows held_rows = {{0, 10000}, {1 * kSec, 11001}, {2 * kSec, 11002}, {3 * kSec, 13003}, {4 * kSec, 14004}};
  EXPECT_EQ(collectRows(engine, derived.outputTopics(*exact)[0]), exact_rows);
  EXPECT_EQ(collectRows(engine, derived.outputTopics(*held)[0]), held_rows);
}

TEST(MimoHoldJoinTest, AHeldSampleBehindTheWatermarkReplaysTheNode) {
  TwoTopics f;
  f.fill();
  int resets = 0;
  auto node = f.derived.addMimoTransform({f.a, f.b}, {"out"}, f.ds, std::make_unique<TagMimo>(&resets), {}, {}, hold());
  ASSERT_TRUE(node.has_value()) << node.error();
  run(f.derived, {f.a, f.b});

  // A late b sample at 2.5 s changes the rows at 3 s; the node replays and matches one bulk run over the same data.
  appendRows(f.engine, f.b, {{5 * kSec / 2, 9.0}});
  run(f.derived, {f.b});
  EXPECT_EQ(resets, 1);

  const Rows expected = {{1 * kSec, 1001}, {2 * kSec, 1002}, {3 * kSec, 9003},
                         {4 * kSec, 2004}, {5 * kSec, 2005}, {6 * kSec, 2006}};
  EXPECT_EQ(collectRows(f.engine, f.derived.outputTopics(*node)[0]), expected);
}

TEST(MimoHoldJoinTest, StreamingWithALaggingHeldInputMatchesOneBulkRunWithoutReplays) {
  // Bulk: everything committed, then one run.
  Rows a_rows;
  Rows b_rows;
  for (int i = 0; i < 200; ++i) {
    a_rows.emplace_back(i * kSec / 10, i);  // 10 Hz
  }
  for (int i = 0; i < 27; ++i) {
    b_rows.emplace_back(i * 3 * kSec / 4 + kSec / 20, 100 + i);  // 1.33 Hz, offset
  }

  Rows bulk;
  {
    DataEngine engine;
    IncrementalEngine derived(engine);
    const PJ::DatasetId ds = makeDataset(engine);
    const PJ::TopicId a = makeScalarTopic(engine, ds, "a");
    const PJ::TopicId b = makeScalarTopic(engine, ds, "b");
    appendRows(engine, a, a_rows);
    appendRows(engine, b, b_rows);
    auto node = derived.addMimoTransform({a, b}, {"out"}, ds, std::make_unique<TagMimo>(), {}, {}, hold());
    ASSERT_TRUE(node.has_value()) << node.error();
    run(derived, {a, b});
    bulk = collectRows(engine, derived.outputTopics(*node)[0]);
  }
  ASSERT_FALSE(bulk.empty());

  // Streaming: a arrives in step, b one second late, one commit and one run per 0.5 s of data.
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId a = makeScalarTopic(engine, ds, "a");
  const PJ::TopicId b = makeScalarTopic(engine, ds, "b");
  int resets = 0;
  auto node = derived.addMimoTransform({a, b}, {"out"}, ds, std::make_unique<TagMimo>(&resets), {}, {}, hold());
  ASSERT_TRUE(node.has_value()) << node.error();
  std::size_t ai = 0;
  std::size_t bi = 0;
  for (PJ::Timestamp now = kSec / 2; now <= 21 * kSec; now += kSec / 2) {
    Rows a_batch;
    while (ai < a_rows.size() && a_rows[ai].first < now) {
      a_batch.push_back(a_rows[ai++]);
    }
    Rows b_batch;
    while (bi < b_rows.size() && b_rows[bi].first < now - kSec) {
      b_batch.push_back(b_rows[bi++]);
    }
    if (!a_batch.empty()) {
      appendRows(engine, a, a_batch);
    }
    if (!b_batch.empty()) {
      appendRows(engine, b, b_batch);
    }
    run(derived, {a, b});
  }
  EXPECT_EQ(collectRows(engine, derived.outputTopics(*node)[0]), bulk);
  EXPECT_EQ(resets, 0);
}

TEST(MimoHoldJoinTest, RecomputeRebuildsTheHeldValues) {
  TwoTopics f;
  f.fill();
  auto node = f.derived.addMimoTransform({f.a, f.b}, {"out"}, f.ds, std::make_unique<TagMimo>(), {}, {}, hold());
  ASSERT_TRUE(node.has_value()) << node.error();
  run(f.derived, {f.a, f.b});
  const Rows before = collectRows(f.engine, f.derived.outputTopics(*node)[0]);
  ASSERT_TRUE(f.derived.recomputeBatch(*node).has_value());
  EXPECT_EQ(collectRows(f.engine, f.derived.outputTopics(*node)[0]), before);
}

// Text inputs are held by value: the row reads the string after the chunk it came from was read under another lock.
class LabelLengthMimo : public IMIMOTransform {
 public:
  std::vector<StorageKind> outputKinds(PJ::Span<const StorageKind> /*input_kinds*/) const override {
    return {StorageKind::kFloat64};
  }
  bool calculate(
      PJ::Timestamp time, PJ::Span<const VarValue> inputs, PJ::Timestamp& out_time,
      std::vector<VarValue>& output) override {
    out_time = time;
    output[0] = std::get<double>(inputs[0]) + 1000.0 * static_cast<double>(std::get<std::string>(inputs[1]).size());
    return true;
  }
};

TEST(MimoHoldJoinTest, HoldsATextInput) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId a = makeScalarTopic(engine, ds, "a");
  PJ::TopicId mode;
  {
    DataWriter writer = engine.createWriter();
    TopicDescriptor td;
    td.name = "mode";
    td.schema_id = *writer.registerSchema("mode", makePrimitive("value", PrimitiveType::kString));
    td.dataset_id = ds;
    mode = *writer.registerTopic(ds, td);
    for (const auto& [ts, label] : std::vector<std::pair<PJ::Timestamp, std::string>>{{0, "ab"}, {2 * kSec, "abcd"}}) {
      (void)writer.beginRow(mode, ts);
      writer.set(mode, 0, std::string_view(label));
      (void)writer.finishRow(mode);
    }
    engine.commitChunks(writer.flushAll());
  }
  appendRows(engine, a, {{1 * kSec, 1}, {2 * kSec, 2}, {3 * kSec, 3}});

  auto node = derived.addMimoTransform({a, mode}, {"out"}, ds, std::make_unique<LabelLengthMimo>(), {}, {}, hold());
  ASSERT_TRUE(node.has_value()) << node.error();
  run(derived, {a, mode});
  const Rows expected = {{1 * kSec, 2001}, {2 * kSec, 4002}};
  EXPECT_EQ(collectRows(engine, derived.outputTopics(*node)[0]), expected);
}

TEST(MimoHoldJoinTest, RejectsAClockInputOutOfRangeAndANegativeMaxAge) {
  TwoTopics f;
  EXPECT_FALSE(
      f.derived.addMimoTransform({f.a, f.b}, {"c"}, f.ds, std::make_unique<TagMimo>(), {}, {}, hold(2)).has_value());
  EXPECT_FALSE(f.derived.addMimoTransform({f.a, f.b}, {"m"}, f.ds, std::make_unique<TagMimo>(), {}, {}, hold(0, -1))
                   .has_value());
}

}  // namespace
}  // namespace PJ
