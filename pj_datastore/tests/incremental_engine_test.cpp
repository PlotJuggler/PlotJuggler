// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_datastore/incremental_engine.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "pj_base/dataset.hpp"
#include "pj_base/type_tree.hpp"
#include "pj_base/types.hpp"
#include "pj_datastore/builtin_transforms.hpp"
#include "pj_datastore/chunk.hpp"
#include "pj_datastore/column_buffer.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/query.hpp"
#include "pj_datastore/topic_storage.hpp"
#include "pj_datastore/writer.hpp"

namespace PJ {
namespace {

static PJ::DatasetId makeDataset(DataEngine& engine, const std::string& name = "test") {
  auto id_or = engine.createDataset(PJ::DatasetDescriptor{.source_name = name, .time_domain_id = 0});
  return *id_or;
}

// Write `n` rows to a float64 scalar topic with value = slope * (t_ns / 1e9).
// Commits the chunk. Returns the TopicId.
// Timestamps: 0, step_ns, 2*step_ns, ...
static PJ::TopicId makeLinearTopic(
    DataEngine& engine, PJ::DatasetId dataset_id, double slope, int n, PJ::Timestamp step_ns = 1'000'000'000LL) {
  DataWriter writer = engine.createWriter();
  auto handle_or = writer.registerScalarSeries(dataset_id, "src", PJ::NumericType::kFloat64);
  PJ::TopicId tid = handle_or->topic_id;
  for (int i = 0; i < n; ++i) {
    PJ::Timestamp ts = static_cast<PJ::Timestamp>(i) * step_ns;
    double v = slope * (static_cast<double>(i) * static_cast<double>(step_ns) * 1e-9);
    writer.appendScalar(*handle_or, ts, v);
  }
  // commitChunks returns the changed topic ids; pass them directly to onSourceCommitted.
  engine.commitChunks(writer.flushAll());
  return tid;
}

// Append `n` more rows to an existing scalar topic (continuing timestamps from start_i).
static void appendLinearRows(
    DataEngine& engine, PJ::TopicId src_topic_id, double slope, int n, int start_i,
    PJ::Timestamp step_ns = 1'000'000'000LL) {
  DataWriter writer = engine.createWriter();
  for (int i = start_i; i < start_i + n; ++i) {
    PJ::Timestamp ts = static_cast<PJ::Timestamp>(i) * step_ns;
    double v = slope * (static_cast<double>(i) * static_cast<double>(step_ns) * 1e-9);
    auto s = writer.beginRow(src_topic_id, ts);
    (void)s;
    writer.set(src_topic_id, 0, v);
    auto s2 = writer.finishRow(src_topic_id);
    (void)s2;
  }
  engine.commitChunks(writer.flushAll());
}

static std::vector<double> collectValues(DataEngine& engine, PJ::TopicId topic_id) {
  const TopicStorage* storage = engine.getTopicStorage(topic_id);
  if (!storage) {
    return {};
  }
  std::vector<double> out;
  auto cursor = rangeQuery(storage->sealedChunks(), 0, std::numeric_limits<PJ::Timestamp>::max());
  cursor.forEach([&](const SampleRow& row) { out.push_back(row.chunk->readNumericAsDouble(0, row.row_index)); });
  return out;
}

// Wrapper: on_source_committed from an initializer list (std::span can't take {}).
static void notify(IncrementalEngine& derived, std::initializer_list<PJ::TopicId> topics) {
  std::vector<PJ::TopicId> v(topics);
  derived.onSourceCommitted(v);
}

static std::vector<std::pair<PJ::Timestamp, double>> collectRows(DataEngine& engine, PJ::TopicId topic_id) {
  const TopicStorage* storage = engine.getTopicStorage(topic_id);
  if (!storage) {
    return {};
  }
  std::vector<std::pair<PJ::Timestamp, double>> out;
  auto cursor = rangeQuery(storage->sealedChunks(), 0, std::numeric_limits<PJ::Timestamp>::max());
  cursor.forEach(
      [&](const SampleRow& row) { out.emplace_back(row.timestamp, row.chunk->readNumericAsDouble(0, row.row_index)); });
  return out;
}

TEST(DerivativeTransformTest, SkipsFirstRow) {
  DerivativeTransform op;
  PJ::Timestamp t = 0;
  VarValue v = 0.0;
  EXPECT_FALSE(op.calculate(0, VarValue{0.0}, t, v));
}

TEST(DerivativeTransformTest, CorrectDerivative_ConstantRate) {
  DerivativeTransform op;
  PJ::Timestamp out_t;
  VarValue out_v = 0.0;

  // slope = 3.0, step = 1s → dy/dt should be 3.0
  EXPECT_FALSE(op.calculate(0, VarValue{0.0}, out_t, out_v));
  EXPECT_TRUE(op.calculate(1'000'000'000LL, VarValue{3.0}, out_t, out_v));
  EXPECT_EQ(out_t, 1'000'000'000LL);
  EXPECT_NEAR(std::get<double>(out_v), 3.0, 1e-9);

  EXPECT_TRUE(op.calculate(2'000'000'000LL, VarValue{6.0}, out_t, out_v));
  EXPECT_NEAR(std::get<double>(out_v), 3.0, 1e-9);
}

TEST(DerivativeTransformTest, ZeroDt_DoesNotDivideByZero) {
  // dt = 0 should produce 0.0, not inf/nan
  DerivativeTransform op;
  PJ::Timestamp out_t;
  VarValue out_v = 0.0;
  EXPECT_FALSE(op.calculate(0, VarValue{1.0}, out_t, out_v));
  EXPECT_TRUE(op.calculate(0, VarValue{2.0}, out_t, out_v));
  EXPECT_EQ(std::get<double>(out_v), 0.0);
}

TEST(DerivativeTransformTest, Reset_ClearsState) {
  DerivativeTransform op;
  PJ::Timestamp out_t;
  VarValue out_v = 0.0;

  // First pass
  EXPECT_FALSE(op.calculate(0, VarValue{0.0}, out_t, out_v));
  EXPECT_TRUE(op.calculate(1'000'000'000LL, VarValue{5.0}, out_t, out_v));

  // After reset, first row must be suppressed again
  op.reset();
  EXPECT_FALSE(op.calculate(0, VarValue{0.0}, out_t, out_v));
  EXPECT_TRUE(op.calculate(1'000'000'000LL, VarValue{5.0}, out_t, out_v));
  EXPECT_NEAR(std::get<double>(out_v), 5.0, 1e-9);
}

TEST(DerivativeTransformTest, OutputKind_IsFloat64) {
  DerivativeTransform op;
  EXPECT_EQ(op.outputKind(StorageKind::kFloat64), StorageKind::kFloat64);
  EXPECT_EQ(op.outputKind(StorageKind::kFloat32), StorageKind::kFloat64);
  EXPECT_EQ(op.outputKind(StorageKind::kInt64), StorageKind::kFloat64);
}

TEST(IncrementalEngineTest, AddTransform_CreatesOutputTopic) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  auto node_or = derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  PJ::NodeId node = *node_or;
  EXPECT_TRUE(derived.hasNode(node));

  auto out_topics = derived.outputTopics(node);
  ASSERT_EQ(out_topics.size(), 1u);
  EXPECT_NE(engine.getTopicStorage(out_topics[0]), nullptr);
}

TEST(IncrementalEngineTest, AddTransform_DuplicateOutputName_Fails) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  ASSERT_TRUE(derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>()).has_value());
  auto r = derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>());
  EXPECT_FALSE(r.has_value());
}

TEST(IncrementalEngineTest, AddTransform_UnknownInputTopic_Fails) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  auto r = derived.addSisoTransform(9999u, "deriv", ds, std::make_unique<DerivativeTransform>());
  EXPECT_FALSE(r.has_value());
}

// Field selection: bind a SISO node to one column of a multi-column topic

// Pass-through SISO: emits the (float64) input value unchanged, so a test can
// assert exactly which input column the node read.
class IdentityTransform : public ISISOTransform {
 public:
  bool calculate(PJ::Timestamp time, const VarValue& input, PJ::Timestamp& out_time, VarValue& out_value) override {
    out_time = time;
    out_value = std::get<double>(input);
    return true;
  }
};

// Doubles the (float64) input value — used to verify an in-place op swap.
class ScaleByTwoTransform : public ISISOTransform {
 public:
  bool calculate(PJ::Timestamp time, const VarValue& input, PJ::Timestamp& out_time, VarValue& out_value) override {
    out_time = time;
    out_value = 2.0 * std::get<double>(input);
    return true;
  }
};

// Records reset order while otherwise passing samples through unchanged.
class ResetTracingIdentityTransform : public ISISOTransform {
 public:
  ResetTracingIdentityTransform(std::string label, std::vector<std::string>& reset_trace)
      : label_(std::move(label)), reset_trace_(reset_trace) {}

  void reset() override {
    reset_trace_.push_back(label_);
  }

  bool calculate(PJ::Timestamp time, const VarValue& input, PJ::Timestamp& out_time, VarValue& out_value) override {
    out_time = time;
    out_value = input;
    return true;
  }

 private:
  std::string label_;
  std::vector<std::string>& reset_trace_;
};

// Emits the first N rows (identity), then goes sticky-failed: calculate() returns false and
// failed()==true thereafter — models a Luau filter that errors mid-stream. reset() rearms it.
class FailAfterNTransform : public ISISOTransform {
 public:
  explicit FailAfterNTransform(int n) : n_(n) {}
  void reset() override {
    seen_ = 0;
    failed_ = false;
  }
  bool calculate(PJ::Timestamp time, const VarValue& input, PJ::Timestamp& out_time, VarValue& out_value) override {
    if (seen_ >= n_) {
      failed_ = true;
      return false;
    }
    ++seen_;
    out_time = time;
    out_value = std::get<double>(input);
    return true;
  }
  [[nodiscard]] bool failed() const override {
    return failed_;
  }
  [[nodiscard]] const std::string& error() const override {
    static const std::string kErr = "FailAfterNTransform: boom";
    return kErr;
  }

 private:
  int n_;
  int seen_ = 0;
  bool failed_ = false;
};

// Build a committed 3-column float64 topic "xyz". For row i in [0,n):
//   col0 (x) = i, col1 (y) = 100+i, col2 (z) = 200+i; ts = 1000+i (ascending).
static PJ::TopicId make_three_column_topic(DataEngine& engine, PJ::DatasetId ds, int n) {
  DataWriter writer = engine.createWriter();
  auto schema = makeStruct(
      "xyz", {makePrimitive("x", PrimitiveType::kFloat64), makePrimitive("y", PrimitiveType::kFloat64),
              makePrimitive("z", PrimitiveType::kFloat64)});
  PJ::SchemaId schema_id = *writer.registerSchema("xyz", schema);
  TopicDescriptor td;
  td.name = "xyz_topic";
  td.schema_id = schema_id;
  td.dataset_id = ds;
  PJ::TopicId tid = *writer.registerTopic(ds, td);
  for (int i = 0; i < n; ++i) {
    PJ::Timestamp ts = 1000 + i;
    (void)writer.beginRow(tid, ts);
    writer.set(tid, 0, static_cast<double>(i));
    writer.set(tid, 1, static_cast<double>(100 + i));
    writer.set(tid, 2, static_cast<double>(200 + i));
    (void)writer.finishRow(tid);
  }
  engine.commitChunks(writer.flushAll());
  return tid;
}

TEST(IncrementalEngineFieldSelectTest, SisoBindsSelectedColumn) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = make_three_column_topic(engine, ds, 5);

  // Bind to column 1 (y = 100+i) of a 3-column topic.
  auto node_or =
      derived.addSisoTransform(tid, "y_id", ds, std::make_unique<IdentityTransform>(), /*input_column_index=*/1);
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto vals = collectValues(engine, derived.outputTopics(*node_or)[0]);
  ASSERT_EQ(vals.size(), 5u);
  for (int i = 0; i < 5; ++i) {
    EXPECT_DOUBLE_EQ(vals[static_cast<std::size_t>(i)], static_cast<double>(100 + i));  // col 1, not col 0 (=i)
  }
}

TEST(IncrementalEngineFieldSelectTest, SisoColumnOutOfRange_Fails) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = make_three_column_topic(engine, ds, 3);

  // Only columns 0..2 exist; column 3 is out of range.
  auto r = derived.addSisoTransform(tid, "bad", ds, std::make_unique<IdentityTransform>(), /*input_column_index=*/3);
  EXPECT_FALSE(r.has_value());
}

TEST(IncrementalEngineFieldSelectTest, SisoDefaultColumnIsZero) {
  // Existing call sites pass no column index → must still bind column 0.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = make_three_column_topic(engine, ds, 4);

  auto node_or = derived.addSisoTransform(tid, "x_id", ds, std::make_unique<IdentityTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto vals = collectValues(engine, derived.outputTopics(*node_or)[0]);
  ASSERT_EQ(vals.size(), 4u);
  for (int i = 0; i < 4; ++i) {
    EXPECT_DOUBLE_EQ(vals[static_cast<std::size_t>(i)], static_cast<double>(i));  // col 0
  }
}

TEST(IncrementalEngineFieldSelectTest, InputBindingState_SisoResolveRestoreAndReplay) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId dataset = makeDataset(engine);
  PJ::TopicId input_topic = make_three_column_topic(engine, dataset, 4);

  auto node = derived.addSisoTransform(input_topic, "selected", dataset, std::make_unique<IdentityTransform>(), 1);
  ASSERT_TRUE(node.has_value()) << node.error();

  auto original = derived.inputBindingState(*node);
  ASSERT_TRUE(original.has_value()) << original.error();
  EXPECT_EQ(original->columns, (std::vector<std::size_t>{1}));
  EXPECT_EQ(original->kinds, (std::vector<StorageKind>{StorageKind::kFloat64}));

  auto resolved = derived.resolvedInputBindingState(*node, {2});
  ASSERT_TRUE(resolved.has_value()) << resolved.error();
  EXPECT_EQ(resolved->columns, (std::vector<std::size_t>{2}));
  EXPECT_EQ(resolved->kinds, (std::vector<StorageKind>{StorageKind::kFloat64}));
  ASSERT_TRUE(derived.restoreInputBindingState(*node, *resolved).has_value());

  auto restored = derived.inputBindingState(*node);
  ASSERT_TRUE(restored.has_value()) << restored.error();
  EXPECT_EQ(restored->columns, resolved->columns);
  EXPECT_EQ(restored->kinds, resolved->kinds);
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectValues(engine, derived.outputTopics(*node)[0]), (std::vector<double>{200, 201, 202, 203}));
}

TEST(IncrementalEngineFieldSelectTest, InputBindingState_RejectsInvalidRequests) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId dataset = makeDataset(engine);
  PJ::TopicId input_topic = make_three_column_topic(engine, dataset, 1);
  auto node = derived.addSisoTransform(input_topic, "selected", dataset, std::make_unique<IdentityTransform>());
  ASSERT_TRUE(node.has_value()) << node.error();

  EXPECT_FALSE(derived.inputBindingState(9999u).has_value());
  EXPECT_FALSE(derived.resolvedInputBindingState(9999u, {0}).has_value());
  EXPECT_FALSE(derived.resolvedInputBindingState(*node, {}).has_value());
  EXPECT_FALSE(derived.resolvedInputBindingState(*node, {3}).has_value());
  EXPECT_FALSE(derived.restoreInputBindingState(*node, IncrementalEngine::InputBindingState{}).has_value());
  EXPECT_FALSE(derived.restoreInputBindingState(9999u, IncrementalEngine::InputBindingState{}).has_value());
}

TEST(IncrementalEngineFieldSelectTest, ReplaceSisoTransform_InPlaceRecompute) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = make_three_column_topic(engine, ds, 5);

  // Identity on column 1 (y = 100+i).
  auto node_or = derived.addSisoTransform(tid, "y", ds, std::make_unique<IdentityTransform>(), 1);
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  ASSERT_TRUE(derived.scheduleAll().has_value());
  const PJ::TopicId out_tid = derived.outputTopics(*node_or)[0];

  auto before = collectValues(engine, out_tid);
  ASSERT_EQ(before.size(), 5u);
  EXPECT_DOUBLE_EQ(before[0], 100.0);

  // Swap identity for a doubling op: same node, same output topic id, recomputed.
  auto status = derived.replaceSisoTransform(*node_or, std::make_unique<ScaleByTwoTransform>());
  ASSERT_TRUE(status.has_value()) << status.error();
  EXPECT_EQ(derived.outputTopics(*node_or)[0], out_tid);

  auto after = collectValues(engine, out_tid);
  ASSERT_EQ(after.size(), 5u);
  for (int i = 0; i < 5; ++i) {
    EXPECT_DOUBLE_EQ(after[static_cast<std::size_t>(i)], 2.0 * static_cast<double>(100 + i));
  }
}

// A filter that errors mid-stream must NOT commit its truncated prefix as if it were
// valid data: a batch that ends in failure is dropped entirely (Status carries the error).
TEST(IncrementalEngineFieldSelectTest, PartialFailure_DoesNotCommitTruncatedOutput) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = make_three_column_topic(engine, ds, 5);  // col0 = {0,1,2,3,4}

  auto node = derived.addSisoTransform(tid, "fail", ds, std::make_unique<FailAfterNTransform>(2));
  ASSERT_TRUE(node.has_value()) << node.error();

  EXPECT_FALSE(derived.scheduleAll().has_value());                             // failure surfaced as Status
  EXPECT_TRUE(collectValues(engine, derived.outputTopics(*node)[0]).empty());  // no truncated 2-row prefix
}

// An in-place op swap is transactional. A failed candidate must not leave either
// its truncated prefix or an empty graph: the known-good op and output are replayed.
TEST(IncrementalEngineFieldSelectTest, ReplaceSisoTransform_FailureRestoresPreviousOutput) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = make_three_column_topic(engine, ds, 5);

  auto node = derived.addSisoTransform(tid, "scale", ds, std::make_unique<ScaleByTwoTransform>());
  ASSERT_TRUE(node.has_value()) << node.error();
  ASSERT_TRUE(derived.scheduleAll().has_value());
  const PJ::TopicId out_tid = derived.outputTopics(*node)[0];
  ASSERT_EQ(collectValues(engine, out_tid).size(), 5u);  // healthy output first

  EXPECT_FALSE(derived.replaceSisoTransform(*node, std::make_unique<FailAfterNTransform>(2)).has_value());
  EXPECT_EQ(collectValues(engine, out_tid), (std::vector<double>{0, 2, 4, 6, 8}));
}

// Editing a filter that feeds another filter must refresh the whole downstream chain,
// not just the edited node. x -> A -> B; swap A's op and assert B reflects the new A output.
TEST(IncrementalEngineFieldSelectTest, ReplaceSisoTransform_RecomputesDownstreamChain) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId x = make_three_column_topic(engine, ds, 5);  // col0 = {0,1,2,3,4}

  auto a = derived.addSisoTransform(x, "A", ds, std::make_unique<IdentityTransform>());
  ASSERT_TRUE(a.has_value()) << a.error();
  const PJ::TopicId a_out = derived.outputTopics(*a)[0];
  auto b = derived.addSisoTransform(a_out, "B", ds, std::make_unique<IdentityTransform>());
  ASSERT_TRUE(b.has_value()) << b.error();
  const PJ::TopicId b_out = derived.outputTopics(*b)[0];
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_EQ(collectValues(engine, a_out), (std::vector<double>{0, 1, 2, 3, 4}));
  EXPECT_EQ(collectValues(engine, b_out), (std::vector<double>{0, 1, 2, 3, 4}));

  // Swap A identity -> doubling. The downstream B must follow to {0,2,4,6,8}, not stay stale.
  ASSERT_TRUE(derived.replaceSisoTransform(*a, std::make_unique<ScaleByTwoTransform>()).has_value());
  EXPECT_EQ(collectValues(engine, a_out), (std::vector<double>{0, 2, 4, 6, 8}));
  EXPECT_EQ(collectValues(engine, b_out), (std::vector<double>{0, 2, 4, 6, 8}));
  EXPECT_EQ(collectValues(engine, b_out).size(), 5u);  // exact N — guards a future incremental-append regression
}

TEST(IncrementalEngineFieldSelectTest, ReplaceSisoTransform_RejectsBadNode) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  EXPECT_FALSE(derived.replaceSisoTransform(9999u, std::make_unique<IdentityTransform>()).has_value());
}

// Labels each sample "low" / "high": a text output column.
class LabelTransform : public ISISOTransform {
 public:
  [[nodiscard]] StorageKind outputKind(StorageKind /*input_kind*/) const override {
    return StorageKind::kString;
  }
  bool calculate(PJ::Timestamp time, const VarValue& input, PJ::Timestamp& out_time, VarValue& out_value) override {
    out_time = time;
    out_value = std::get<double>(input) < 102.0 ? std::string("low") : std::string("high");
    return true;
  }
};

TEST(IncrementalEngineFieldSelectTest, StringOutputWritesTextColumn) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = make_three_column_topic(engine, ds, 4);  // y = 100..103

  auto node = derived.addSisoTransform(tid, "label", ds, std::make_unique<LabelTransform>(), 1);
  ASSERT_TRUE(node.has_value()) << node.error();
  ASSERT_TRUE(derived.scheduleAll().has_value());
  const PJ::TopicId out = derived.outputTopics(*node)[0];

  std::vector<std::string> labels;
  const TopicStorage* storage = engine.getTopicStorage(out);
  ASSERT_NE(storage, nullptr);
  auto cursor = rangeQuery(storage->sealedChunks(), 0, std::numeric_limits<PJ::Timestamp>::max());
  cursor.forEach([&](const SampleRow& row) { labels.emplace_back(row.chunk->readString(0, row.row_index)); });
  EXPECT_EQ(labels, (std::vector<std::string>{"low", "low", "high", "high"}));
}

// Emits 1.5, NaN, 1e30, 7.0 for the first four samples: only the last is a value an integer column holds.
class InexactIntegerTransform : public ISISOTransform {
 public:
  [[nodiscard]] StorageKind outputKind(StorageKind /*input_kind*/) const override {
    return StorageKind::kInt64;
  }
  bool calculate(PJ::Timestamp time, const VarValue& /*input*/, PJ::Timestamp& out_time, VarValue& out_value) override {
    static constexpr std::array<double, 4> kOut = {1.5, std::numeric_limits<double>::quiet_NaN(), 1e30, 7.0};
    out_time = time;
    out_value = kOut[next_++ % kOut.size()];
    return true;
  }
  void reset() override {
    next_ = 0;
  }

 private:
  std::size_t next_ = 0;
};

// An integer output column takes a computed double only when it is exact: casting NaN or an out-of-range double to an
// integer is undefined, and truncating 1.5 would store a value the transform never produced.
TEST(IncrementalEngineFieldSelectTest, IntegerOutputStoresExactValuesOrNull) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = make_three_column_topic(engine, ds, 4);

  auto node = derived.addSisoTransform(tid, "ints", ds, std::make_unique<InexactIntegerTransform>(), 1);
  ASSERT_TRUE(node.has_value()) << node.error();
  ASSERT_TRUE(derived.scheduleAll().has_value());
  const TopicStorage* storage = engine.getTopicStorage(derived.outputTopics(*node)[0]);
  ASSERT_NE(storage, nullptr);
  std::vector<std::optional<int64_t>> stored;
  auto cursor = rangeQuery(storage->sealedChunks(), 0, std::numeric_limits<PJ::Timestamp>::max());
  cursor.forEach([&](const SampleRow& row) {
    stored.push_back(
        row.chunk->isNull(0, row.row_index) ? std::nullopt
                                            : std::optional(row.chunk->readNumericAsInt64(0, row.row_index)));
  });
  EXPECT_EQ(stored, (std::vector<std::optional<int64_t>>{std::nullopt, std::nullopt, std::nullopt, 7}));
}

// The output column keeps its kind across a replacement, so text in a number column would read as 0 and numbers in a
// text column would vanish: switching between the two is refused and the old op keeps running.
TEST(IncrementalEngineFieldSelectTest, ReplaceSisoTransform_RefusesSwitchBetweenTextAndNumbers) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = make_three_column_topic(engine, ds, 3);

  auto number = derived.addSisoTransform(tid, "y", ds, std::make_unique<IdentityTransform>(), 1);
  ASSERT_TRUE(number.has_value()) << number.error();
  ASSERT_TRUE(derived.scheduleAll().has_value());
  const auto to_text = derived.replaceSisoTransform(*number, std::make_unique<LabelTransform>());
  ASSERT_FALSE(to_text.has_value());
  EXPECT_NE(to_text.error().find("text"), std::string::npos) << to_text.error();
  EXPECT_EQ(collectValues(engine, derived.outputTopics(*number)[0]), (std::vector<double>{100.0, 101.0, 102.0}));

  auto text = derived.addSisoTransform(tid, "label", ds, std::make_unique<LabelTransform>(), 1);
  ASSERT_TRUE(text.has_value()) << text.error();
  const auto to_number = derived.replaceSisoTransform(*text, std::make_unique<IdentityTransform>());
  ASSERT_FALSE(to_number.has_value());
  EXPECT_NE(to_number.error().find("text"), std::string::npos) << to_number.error();
}

TEST(IncrementalEngineTest, TopologicalOrder_SingleNode) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::NodeId n = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  auto order = derived.topologicalOrder();
  ASSERT_EQ(order.size(), 1u);
  EXPECT_EQ(order[0], n);
}

TEST(IncrementalEngineTest, TopologicalOrder_Chain_ABOrder) {
  // A → B: output of A is input of B. Order must be [A, B].
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::NodeId a = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  PJ::TopicId a_out = derived.outputTopics(a)[0];
  PJ::NodeId b = *derived.addSisoTransform(a_out, "d2", ds, std::make_unique<DerivativeTransform>());

  auto order = derived.topologicalOrder();
  ASSERT_EQ(order.size(), 2u);
  EXPECT_EQ(order[0], a);
  EXPECT_EQ(order[1], b);
}

TEST(IncrementalEngineTest, TopologicalOrder_Fork) {
  // A → B and A → C: A must appear before both B and C.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::NodeId a = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  PJ::TopicId a_out = derived.outputTopics(a)[0];
  PJ::NodeId b = *derived.addSisoTransform(a_out, "d2", ds, std::make_unique<DerivativeTransform>());
  PJ::NodeId c = *derived.addSisoTransform(a_out, "d3", ds, std::make_unique<DerivativeTransform>());

  auto order = derived.topologicalOrder();
  ASSERT_EQ(order.size(), 3u);
  EXPECT_EQ(order[0], a);
  EXPECT_NE(std::find(order.begin(), order.end(), b), order.end());
  EXPECT_NE(std::find(order.begin(), order.end(), c), order.end());
}

TEST(IncrementalEngineTest, DirtyPropagation_SourceChanged) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::NodeId n = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());

  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  appendLinearRows(engine, src, 1.0, 5, 5);
  notify(derived, {src});

  // Node must be dirty again — schedule should produce more rows
  auto before = collectValues(engine, derived.outputTopics(n)[0]).size();
  ASSERT_TRUE(derived.scheduleAll().has_value());
  auto after = collectValues(engine, derived.outputTopics(n)[0]).size();
  EXPECT_GT(after, before);
}

TEST(IncrementalEngineTest, DirtyPropagation_Chain) {
  // A → B: committing source dirtifies A; schedule runs A and dirtifies B;
  // subsequent schedule runs B.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::NodeId a = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  PJ::TopicId a_out = derived.outputTopics(a)[0];
  PJ::NodeId b = *derived.addSisoTransform(a_out, "d2", ds, std::make_unique<DerivativeTransform>());

  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_FALSE(collectValues(engine, derived.outputTopics(a)[0]).empty());
  EXPECT_FALSE(collectValues(engine, derived.outputTopics(b)[0]).empty());
}

TEST(IncrementalEngineTest, Schedule_ProducesCorrectDerivative) {
  // slope=2.0, step=1s, 11 rows → derivative is always 2.0 (10 rows output)
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 2.0, 11);
  PJ::NodeId node = *derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto vals = collectValues(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(vals.size(), 10u);
  for (double v : vals) {
    EXPECT_NEAR(v, 2.0, 1e-6);
  }
}

TEST(IncrementalEngineTest, Schedule_SecondCallNoNewChunks_NoOp) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::NodeId node = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto count1 = collectValues(engine, derived.outputTopics(node)[0]).size();

  // No new data — second schedule should not change output count
  ASSERT_TRUE(derived.scheduleAll().has_value());
  auto count2 = collectValues(engine, derived.outputTopics(node)[0]).size();
  EXPECT_EQ(count1, count2);
}

TEST(IncrementalEngineTest, Schedule_Lazy_SkipsInactiveNode) {
  // Two independent source nodes. schedule({a}) should not run b.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src1 = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::TopicId src2 = makeLinearTopic(engine, ds, 2.0, 5);

  PJ::NodeId a = *derived.addSisoTransform(src1, "da", ds, std::make_unique<DerivativeTransform>());
  PJ::NodeId b = *derived.addSisoTransform(src2, "db", ds, std::make_unique<DerivativeTransform>());

  notify(derived, {src1, src2});
  // Only process node A
  ASSERT_TRUE(derived.scheduleActive({a}).has_value());

  auto a_vals = collectValues(engine, derived.outputTopics(a)[0]);
  auto b_vals = collectValues(engine, derived.outputTopics(b)[0]);

  EXPECT_FALSE(a_vals.empty());  // A was processed
  EXPECT_TRUE(b_vals.empty());   // B was skipped
}

TEST(IncrementalEngineTest, Schedule_Chain_BothNodesRun) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 12);
  PJ::NodeId a = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  PJ::TopicId a_out = derived.outputTopics(a)[0];
  PJ::NodeId b = *derived.addSisoTransform(a_out, "d2", ds, std::make_unique<DerivativeTransform>());

  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  // A: 11 derivative rows of linear → all constant
  auto a_vals = collectValues(engine, derived.outputTopics(a)[0]);
  EXPECT_EQ(a_vals.size(), 11u);

  // B: derivative of constant → all zero (10 rows, first suppressed)
  auto b_vals = collectValues(engine, derived.outputTopics(b)[0]);
  EXPECT_EQ(b_vals.size(), 10u);
  for (double v : b_vals) {
    EXPECT_NEAR(v, 0.0, 1e-6);
  }
}

TEST(IncrementalEngineTest, RecomputeBatch_ClearsAndRegenerates) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 6);
  PJ::NodeId node = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto before = collectValues(engine, derived.outputTopics(node)[0]);
  ASSERT_FALSE(before.empty());

  // recompute_batch replays from scratch and produces the same result
  ASSERT_TRUE(derived.recomputeBatch(node).has_value());

  auto after = collectValues(engine, derived.outputTopics(node)[0]);
  EXPECT_EQ(before.size(), after.size());
  for (std::size_t i = 0; i < before.size(); ++i) {
    EXPECT_NEAR(before[i], after[i], 1e-9);
  }
}

// A successful recompute REPLACES the output rather than appending to it: growing the input
// and recomputing must yield exactly the new row count, not old-plus-new.
TEST(IncrementalEngineTest, RecomputeBatch_SuccessReplacesOutputRatherThanAppending) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::NodeId node = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  ASSERT_TRUE(derived.scheduleAll().has_value());
  const PJ::TopicId out_tid = derived.outputTopics(node)[0];
  ASSERT_EQ(collectValues(engine, out_tid).size(), 5u);

  appendLinearRows(engine, src, 1.0, 2, /*start_i=*/5);
  ASSERT_TRUE(derived.recomputeBatch(node).has_value());

  // 7 values (0..6), never 12 (5 stale + 7 fresh) — the detached prior output must be
  // discarded on success, not merged back in alongside the freshly-replayed rows.
  EXPECT_EQ(collectValues(engine, out_tid), (std::vector<double>{0, 1, 2, 3, 4, 5, 6}));
}

// A sticky-failing processor (one that keeps failing regardless of input, e.g. a broken Luau filter) must not empty
// output that was correct going into the failed recompute: recomputeBatch's contract is that a failed replay leaves
// a node's output exactly as it was before the call.
TEST(IncrementalEngineTest, RecomputeBatch_StickyFailureRestoresPriorOutputValues) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::NodeId node = *derived.addSisoTransform(src, "sticky", ds, std::make_unique<FailAfterNTransform>(5));
  ASSERT_TRUE(derived.scheduleAll().has_value());  // exactly 5 rows: the op is not yet sticky-failed

  const PJ::TopicId out_tid = derived.outputTopics(node)[0];
  const std::vector<double> before = collectValues(engine, out_tid);
  ASSERT_EQ(before, (std::vector<double>{0, 1, 2, 3, 4}));

  // Grow the input past the op's success threshold, then recompute directly: reset() rearms
  // the sticky op, the full replay reproduces rows 0..4 and fails on row 5.
  appendLinearRows(engine, src, 1.0, 2, /*start_i=*/5);
  EXPECT_FALSE(derived.recomputeBatch(node).has_value());

  // The failed replay must not commit a truncated prefix and must not empty the prior output either: the exact
  // pre-call values survive.
  EXPECT_EQ(collectValues(engine, out_tid), before);
}

// Identity pass-through that THROWS once it has emitted `throw_after` rows — models a
// transform (a script binding, an allocation) that raises instead of reporting the failure
// through failed(). disarm() makes it a plain identity again.
class ThrowAfterNTransform : public ISISOTransform {
 public:
  explicit ThrowAfterNTransform(int throw_after) : throw_after_(throw_after) {}

  void reset() override {
    seen_ = 0;
  }

  void disarm() {
    throw_after_ = -1;
  }

  bool calculate(PJ::Timestamp time, const VarValue& input, PJ::Timestamp& out_time, VarValue& out_value) override {
    if (throw_after_ >= 0 && seen_ >= throw_after_) {
      throw std::runtime_error("ThrowAfterNTransform: boom");
    }
    ++seen_;
    out_time = time;
    out_value = std::get<double>(input);
    return true;
  }

 private:
  int throw_after_;
  int seen_ = 0;
};

// The failure guarantee must hold for an EXCEPTION out of calculate(), not just for an error
// Status: the detached output is owned by a guard whose destructor runs while unwinding.
// Without it the prior chunks die with the stack frame and the topic stays empty forever.
TEST(IncrementalEngineTest, RecomputeBatch_ThrowingTransformRestoresPriorOutputAndReplaysOnce) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  auto owned_op = std::make_unique<ThrowAfterNTransform>(5);
  ThrowAfterNTransform* op = owned_op.get();
  PJ::NodeId node = *derived.addSisoTransform(src, "throwing", ds, std::move(owned_op));
  ASSERT_TRUE(derived.scheduleAll().has_value());  // 5 rows: the 6th call is the one that throws

  const PJ::TopicId out_tid = derived.outputTopics(node)[0];
  const std::vector<double> before = collectValues(engine, out_tid);
  ASSERT_EQ(before, (std::vector<double>{0, 1, 2, 3, 4}));

  // Grow the input past the throw threshold and replay: row 5 throws mid-replay.
  appendLinearRows(engine, src, 1.0, 2, /*start_i=*/5);
  EXPECT_THROW(
      {
        auto ignored = derived.recomputeBatch(node);
        (void)ignored;
      },
      std::runtime_error);
  EXPECT_EQ(collectValues(engine, out_tid), before);

  // The throw left the node's watermarks rewound while its output was rolled back, so the
  // next pass must REPLACE the output, not append a second copy of the replayed history.
  op->disarm();
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectValues(engine, out_tid), (std::vector<double>{0, 1, 2, 3, 4, 5, 6}));
}

TEST(IncrementalEngineTest, RecomputeBatch_MultipleRootsRecomputesDiamondOnceInTopologicalOrder) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId dataset = makeDataset(engine);
  PJ::TopicId source = makeLinearTopic(engine, dataset, 1.0, 4);
  std::vector<std::string> reset_trace;

  PJ::NodeId node_a = *derived.addSisoTransform(
      source, "A", dataset, std::make_unique<ResetTracingIdentityTransform>("A", reset_trace));
  PJ::TopicId output_a = derived.outputTopics(node_a)[0];
  PJ::NodeId node_b = *derived.addSisoTransform(
      output_a, "B", dataset, std::make_unique<ResetTracingIdentityTransform>("B", reset_trace));
  PJ::NodeId node_c = *derived.addSisoTransform(
      output_a, "C", dataset, std::make_unique<ResetTracingIdentityTransform>("C", reset_trace));

  class ResetTracingSumTransform : public IMIMOTransform {
   public:
    explicit ResetTracingSumTransform(std::vector<std::string>& reset_trace) : reset_trace_(reset_trace) {}

    void reset() override {
      reset_trace_.push_back("D");
    }

    std::vector<StorageKind> outputKinds(PJ::Span<const StorageKind> /*input_kinds*/) const override {
      return {StorageKind::kFloat64};
    }

    bool calculate(
        PJ::Timestamp time, PJ::Span<const VarValue> inputs, PJ::Timestamp& out_time,
        std::vector<VarValue>& output) override {
      out_time = time;
      output[0] = std::get<double>(inputs[0]) + std::get<double>(inputs[1]);
      return true;
    }

   private:
    std::vector<std::string>& reset_trace_;
  };

  PJ::NodeId node_d = *derived.addMimoTransform(
      {derived.outputTopics(node_b)[0], derived.outputTopics(node_c)[0]}, {"D"}, dataset,
      std::make_unique<ResetTracingSumTransform>(reset_trace));
  ASSERT_TRUE(derived.scheduleAll().has_value());

  reset_trace.clear();
  const std::vector<PJ::NodeId> roots = {node_a, node_c};
  ASSERT_TRUE(derived.recomputeBatch(roots).has_value());
  EXPECT_EQ(reset_trace, (std::vector<std::string>{"A", "B", "C", "D"}));
  EXPECT_EQ(collectValues(engine, derived.outputTopics(node_d)[0]), (std::vector<double>{0, 2, 4, 6}));
}

TEST(IncrementalEngineTest, SameNamedTopicsInDifferentDatasetsStayDependencyIsolated) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId first_dataset = makeDataset(engine, "first");
  PJ::DatasetId second_dataset = makeDataset(engine, "second");
  PJ::TopicId first_source = makeLinearTopic(engine, first_dataset, 1.0, 5);
  PJ::TopicId second_source = makeLinearTopic(engine, second_dataset, 1.0, 5);

  PJ::NodeId first_root =
      *derived.addSisoTransform(first_source, "same_root", first_dataset, std::make_unique<IdentityTransform>());
  PJ::NodeId second_root =
      *derived.addSisoTransform(second_source, "same_root", second_dataset, std::make_unique<IdentityTransform>());
  PJ::NodeId first_child = *derived.addSisoTransform(
      derived.outputTopics(first_root)[0], "same_child", first_dataset, std::make_unique<IdentityTransform>());
  PJ::NodeId second_child = *derived.addSisoTransform(
      derived.outputTopics(second_root)[0], "same_child", second_dataset, std::make_unique<IdentityTransform>());
  ASSERT_TRUE(derived.scheduleAll().has_value());

  const std::size_t first_count_before = collectValues(engine, derived.outputTopics(first_child)[0]).size();
  const std::size_t second_count_before = collectValues(engine, derived.outputTopics(second_child)[0]).size();
  appendLinearRows(engine, first_source, 1.0, 1, 5);
  notify(derived, {first_source});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_EQ(collectValues(engine, derived.outputTopics(first_child)[0]).size(), first_count_before + 1);
  EXPECT_EQ(collectValues(engine, derived.outputTopics(second_child)[0]).size(), second_count_before);
}

TEST(IncrementalEngineTest, Parity_SingleChunk) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 3.0, 11);
  PJ::NodeId node = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  auto incremental = collectValues(engine, derived.outputTopics(node)[0]);

  ASSERT_TRUE(derived.recomputeBatch(node).has_value());
  auto batch = collectValues(engine, derived.outputTopics(node)[0]);

  ASSERT_EQ(incremental.size(), batch.size());
  for (std::size_t i = 0; i < batch.size(); ++i) {
    EXPECT_NEAR(incremental[i], batch[i], 1e-9) << "mismatch at row " << i;
  }
}

TEST(IncrementalEngineTest, Parity_TwoChunks_CrossBoundary) {
  // The cross-chunk boundary row is the key correctness test: state must carry
  // over naturally in the incremental path.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  // Chunk 1: 20 rows
  PJ::TopicId src = makeLinearTopic(engine, ds, 2.0, 20);
  PJ::NodeId node = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  appendLinearRows(engine, src, 2.0, 20, 20);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto incremental = collectValues(engine, derived.outputTopics(node)[0]);

  ASSERT_TRUE(derived.recomputeBatch(node).has_value());
  auto batch = collectValues(engine, derived.outputTopics(node)[0]);

  ASSERT_EQ(incremental.size(), batch.size());
  for (std::size_t i = 0; i < batch.size(); ++i) {
    EXPECT_NEAR(incremental[i], batch[i], 1e-9) << "mismatch at row " << i;
  }
}

TEST(IncrementalEngineTest, Parity_ThreeChunks) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 5.0, 10);
  PJ::NodeId node = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  appendLinearRows(engine, src, 5.0, 10, 10);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  appendLinearRows(engine, src, 5.0, 10, 20);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto incremental = collectValues(engine, derived.outputTopics(node)[0]);

  ASSERT_TRUE(derived.recomputeBatch(node).has_value());
  auto batch = collectValues(engine, derived.outputTopics(node)[0]);

  ASSERT_EQ(incremental.size(), batch.size());
  for (std::size_t i = 0; i < batch.size(); ++i) {
    EXPECT_NEAR(incremental[i], batch[i], 1e-9) << "mismatch at row " << i;
  }
}

// commit_chunks returns deduplicated changed topic IDs usable directly with
// on_source_committed — the streaming frame-loop pattern.
TEST(IncrementalEngineTest, CommitCycle_ReturnValueDrivesNotify) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  DataWriter writer = engine.createWriter();
  auto handle = *writer.registerScalarSeries(ds, "sig", PJ::NumericType::kFloat64);
  PJ::TopicId src = handle.topic_id;

  PJ::NodeId node = *derived.addSisoTransform(src, "d_sig", ds, std::make_unique<DerivativeTransform>());
  PJ::TopicId out = derived.outputTopics(node)[0];

  for (int i = 0; i < 5; ++i) {
    writer.appendScalar(handle, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
  }
  derived.onSourceCommitted(engine.commitChunks(writer.flushAll()));
  ASSERT_TRUE(derived.scheduleAll().has_value());
  auto after_frame1 = collectValues(engine, out).size();
  EXPECT_GT(after_frame1, 0u);

  for (int i = 5; i < 10; ++i) {
    writer.appendScalar(handle, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
  }
  derived.onSourceCommitted(engine.commitChunks(writer.flushAll()));
  ASSERT_TRUE(derived.scheduleAll().has_value());
  auto after_frame2 = collectValues(engine, out).size();
  EXPECT_GT(after_frame2, after_frame1);

  // Verify return value: single topic flushed → exactly one ID returned.
  for (int i = 10; i < 13; ++i) {
    writer.appendScalar(handle, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
  }
  auto changed = engine.commitChunks(writer.flushAll());
  ASSERT_EQ(changed.size(), 1u);
  EXPECT_EQ(changed[0], src);
}

// add_siso_transform must work on a series created via register_scalar_series even when no chunk has been
// committed yet (fewer rows than max_chunk_rows, or no flush/commit called at all).
TEST(IncrementalEngineTest, AddTransform_NoCommittedChunks_Succeeds) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  DataWriter writer = engine.createWriter();
  auto handle = *writer.registerScalarSeries(ds, "tiny_series", PJ::NumericType::kFloat64);
  PJ::TopicId src = handle.topic_id;

  // Write 3 rows (well below default max_chunk_rows=1024) — no commit.
  for (int i = 0; i < 3; ++i) {
    writer.appendScalar(handle, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
  }

  // add_siso_transform must succeed without any committed chunks in storage.
  auto result = derived.addSisoTransform(src, "d_tiny", ds, std::make_unique<DerivativeTransform>());
  EXPECT_TRUE(result.has_value()) << "Expected success, got: " << (result.has_value() ? "" : result.error());
}

// SumMimoTransform: N inputs → 1 output (sum of all inputs as double).
class SumMimoTransform : public IMIMOTransform {
 public:
  std::vector<StorageKind> outputKinds(PJ::Span<const StorageKind> /*input_kinds*/) const override {
    return {StorageKind::kFloat64};
  }

  bool calculate(
      PJ::Timestamp time, PJ::Span<const VarValue> inputs, PJ::Timestamp& out_time,
      std::vector<VarValue>& output) override {
    out_time = time;
    double sum = 0.0;
    for (const auto& v : inputs) {
      sum += std::get<double>(v);
    }
    output[0] = sum;
    return true;
  }
};

// DiffMimoTransform: 2 inputs → 1 output (inputs[0] - inputs[1]).
class DiffMimoTransform : public IMIMOTransform {
 public:
  std::vector<StorageKind> outputKinds(PJ::Span<const StorageKind> /*input_kinds*/) const override {
    return {StorageKind::kFloat64};
  }

  bool calculate(
      PJ::Timestamp time, PJ::Span<const VarValue> inputs, PJ::Timestamp& out_time,
      std::vector<VarValue>& output) override {
    out_time = time;
    output[0] = std::get<double>(inputs[0]) - std::get<double>(inputs[1]);
    return true;
  }
};

// A MIMO sum whose failure latch SURVIVES reset(), like a filter whose script stopped
// compiling: every run reports the failure before consuming any input. heal() clears it.
class LatchedFailureSumMimoTransform : public IMIMOTransform {
 public:
  std::vector<StorageKind> outputKinds(PJ::Span<const StorageKind> /*input_kinds*/) const override {
    return {StorageKind::kFloat64};
  }

  bool calculate(
      PJ::Timestamp time, PJ::Span<const VarValue> inputs, PJ::Timestamp& out_time,
      std::vector<VarValue>& output) override {
    out_time = time;
    double sum = 0.0;
    for (const auto& value : inputs) {
      sum += std::get<double>(value);
    }
    output[0] = sum;
    return !failed_;
  }

  [[nodiscard]] bool failed() const override {
    return failed_;
  }

  [[nodiscard]] const std::string& error() const override {
    static const std::string kErr = "LatchedFailureSumMimoTransform: broken";
    return kErr;
  }

  void fail() {
    failed_ = true;
  }

  void heal() {
    failed_ = false;
  }

 private:
  bool failed_ = false;
};

// A recompute rewinds the node's watermarks before replaying, so a replay that fails and
// rolls the output back leaves watermarks that no longer describe the retained rows. The
// incremental path APPENDS, so an ordinary scheduling pass afterwards would replay the whole
// history on top of the rolled-back rows and double them. Such a node must stay on the full
// (output-replacing) recompute path until a replay finally succeeds.
TEST(IncrementalEngineTest, FailedRecomputeRollback_LaterSchedulePassReplacesOutputInsteadOfAppending) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = make_three_column_topic(engine, ds, 5);
  auto owned_op = std::make_unique<LatchedFailureSumMimoTransform>();
  LatchedFailureSumMimoTransform* op = owned_op.get();
  PJ::NodeId node = *derived.addMimoTransform({src, src}, {"sum"}, ds, std::move(owned_op), {0, 1});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  const PJ::TopicId out_tid = derived.outputTopics(node)[0];
  const std::vector<double> before = collectValues(engine, out_tid);
  ASSERT_EQ(before, (std::vector<double>{100, 102, 104, 106, 108}));

  // The op breaks (its latch survives reset()) and a recompute is attempted: it fails before
  // consuming any input, so the rollback restores the good rows over rewound watermarks.
  op->fail();
  EXPECT_FALSE(derived.recomputeBatch(node).has_value());
  EXPECT_EQ(collectValues(engine, out_tid), before);

  // The op recovers and an ordinary scheduling pass runs it: five rows, never ten.
  op->heal();
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectValues(engine, out_tid), before);
}

TEST(MimoTransformTest, InputBindingState_MimoResolveAndRestore) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId dataset = makeDataset(engine);
  PJ::TopicId input_topic = make_three_column_topic(engine, dataset, 3);
  auto node = derived.addMimoTransform(
      {input_topic, input_topic}, {"sum"}, dataset, std::make_unique<SumMimoTransform>(), {0, 1});
  ASSERT_TRUE(node.has_value()) << node.error();

  auto original = derived.inputBindingState(*node);
  ASSERT_TRUE(original.has_value()) << original.error();
  EXPECT_EQ(original->columns, (std::vector<std::size_t>{0, 1}));
  EXPECT_EQ(original->kinds, (std::vector<StorageKind>{StorageKind::kFloat64, StorageKind::kFloat64}));

  auto resolved = derived.resolvedInputBindingState(*node, {1, 2});
  ASSERT_TRUE(resolved.has_value()) << resolved.error();
  ASSERT_TRUE(derived.restoreInputBindingState(*node, *resolved).has_value());
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectValues(engine, derived.outputTopics(*node)[0]), (std::vector<double>{300, 302, 304}));
}

static std::vector<std::pair<PJ::Timestamp, double>> collectRowsCol(
    DataEngine& engine, PJ::TopicId topic_id, std::size_t col = 0) {
  const TopicStorage* storage = engine.getTopicStorage(topic_id);
  if (!storage) {
    return {};
  }
  std::vector<std::pair<PJ::Timestamp, double>> out;
  auto cursor = rangeQuery(storage->sealedChunks(), 0, std::numeric_limits<PJ::Timestamp>::max());
  cursor.forEach([&](const SampleRow& row) {
    out.emplace_back(row.timestamp, row.chunk->readNumericAsDouble(col, row.row_index));
  });
  return out;
}

TEST(MimoTransformTest, AddMimo_CreatesOutputTopic) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 5);

  auto node_or = derived.addMimoTransform({t1, t2}, {"sum_out"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();

  PJ::NodeId node = *node_or;
  EXPECT_TRUE(derived.hasNode(node));
  auto outs = derived.outputTopics(node);
  ASSERT_EQ(outs.size(), 1u);
  EXPECT_NE(engine.getTopicStorage(outs[0]), nullptr);
}

TEST(MimoTransformTest, AddMimo_UnknownInputTopic_Fails) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  auto r = derived.addMimoTransform({9999u}, {"out"}, ds, std::make_unique<SumMimoTransform>());
  EXPECT_FALSE(r.has_value());
}

TEST(MimoTransformTest, AddMimo_DuplicateOutputName_Fails) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 5);

  ASSERT_TRUE(derived.addMimoTransform({t1, t2}, {"dup"}, ds, std::make_unique<SumMimoTransform>()).has_value());
  // Same output name in same dataset must fail.
  auto r = derived.addMimoTransform({t1, t2}, {"dup"}, ds, std::make_unique<SumMimoTransform>());
  EXPECT_FALSE(r.has_value());
}

TEST(MimoTransformTest, AddMimo_MultipleOutputTopics) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 5);

  // DiffMimoTransform produces 1 output; use two separate nodes for two outputs.
  auto node_or = derived.addMimoTransform({t1, t2}, {"diff_out"}, ds, std::make_unique<DiffMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  ASSERT_EQ(derived.outputTopics(*node_or).size(), 1u);
}

TEST(MimoTransformTest, JoinSemantics_OnlyMatchingTimestamps) {
  // Topic A: t=0,1,2,3,4 s (all 5 timestamps)
  // Topic B: t=0,2,4 s     (3 timestamps, a subset)
  // Sum at t=0: 0+0=0, t=2: 2+4=6, t=4: 4+8=12
  // t=1 and t=3 are in A but not B → no output row.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId ta;
  {
    DataWriter w = engine.createWriter();
    auto h = *w.registerScalarSeries(ds, "a", PJ::NumericType::kFloat64);
    ta = h.topic_id;
    for (int i = 0; i < 5; ++i) {
      w.appendScalar(h, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
    }
    engine.commitChunks(w.flushAll());
  }

  PJ::TopicId tb;
  {
    DataWriter w = engine.createWriter();
    auto h = *w.registerScalarSeries(ds, "b", PJ::NumericType::kFloat64);
    tb = h.topic_id;
    for (int i = 0; i < 3; ++i) {
      w.appendScalar(h, static_cast<PJ::Timestamp>(i * 2) * 1'000'000'000LL, static_cast<double>(i * 2 * 2));
    }
    engine.commitChunks(w.flushAll());
  }

  auto node_or = derived.addMimoTransform({ta, tb}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();

  notify(derived, {ta, tb});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto rows = collectRowsCol(engine, derived.outputTopics(*node_or)[0]);
  ASSERT_EQ(rows.size(), 3u);               // only t=0,2,4 produce output
  EXPECT_NEAR(rows[0].second, 0.0, 1e-9);   // 0+0
  EXPECT_NEAR(rows[1].second, 6.0, 1e-9);   // 2+4
  EXPECT_NEAR(rows[2].second, 12.0, 1e-9);  // 4+8
}

TEST(MimoTransformTest, JoinSemantics_NoCommonTimestamps_NoOutput) {
  // A: t=0,1 s;  B: t=2,3 s → no overlap → no output rows
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId ta;
  {
    DataWriter w = engine.createWriter();
    auto h = *w.registerScalarSeries(ds, "a2", PJ::NumericType::kFloat64);
    ta = h.topic_id;
    for (int i = 0; i < 2; ++i) {
      w.appendScalar(h, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
    }
    engine.commitChunks(w.flushAll());
  }
  PJ::TopicId tb;
  {
    DataWriter w = engine.createWriter();
    auto h = *w.registerScalarSeries(ds, "b2", PJ::NumericType::kFloat64);
    tb = h.topic_id;
    for (int i = 2; i < 4; ++i) {
      w.appendScalar(h, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
    }
    engine.commitChunks(w.flushAll());
  }

  auto node_or = derived.addMimoTransform({ta, tb}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  notify(derived, {ta, tb});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_TRUE(collectValues(engine, derived.outputTopics(*node_or)[0]).empty());
}

TEST(MimoTransformTest, Schedule_ProducesCorrectSum) {
  // Two topics with the same timestamps (0,1,2,...,9 seconds).
  // A[i] = 1.0 * i, B[i] = 2.0 * i. Sum[i] = 3.0 * i.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 10);

  auto node_or = derived.addMimoTransform({t1, t2}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  PJ::TopicId out = derived.outputTopics(*node_or)[0];

  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto rows = collectRowsCol(engine, out);
  ASSERT_EQ(rows.size(), 10u);
  for (int i = 0; i < 10; ++i) {
    double expected = 3.0 * static_cast<double>(i);  // (1.0 + 2.0) * i
    EXPECT_NEAR(rows[i].second, expected, 1e-9) << "row " << i;
  }
}

TEST(MimoTransformTest, Schedule_IncrementalTwoChunks) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 10);

  auto node_or = derived.addMimoTransform({t1, t2}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  PJ::TopicId out = derived.outputTopics(*node_or)[0];

  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  std::size_t after_first = collectValues(engine, out).size();
  EXPECT_EQ(after_first, 10u);

  appendLinearRows(engine, t1, 1.0, 10, 10);
  appendLinearRows(engine, t2, 2.0, 10, 10);
  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  std::size_t after_second = collectValues(engine, out).size();
  EXPECT_EQ(after_second, 20u);
}

TEST(MimoTransformTest, Parity_IncrementalMatchesBatch_SingleChunk) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 3.0, 10);

  auto node_or = derived.addMimoTransform({t1, t2}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  PJ::NodeId node = *node_or;
  PJ::TopicId out = derived.outputTopics(node)[0];

  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  auto incremental = collectValues(engine, out);

  ASSERT_TRUE(derived.recomputeBatch(node).has_value());
  auto batch = collectValues(engine, out);

  ASSERT_EQ(incremental.size(), batch.size());
  for (std::size_t i = 0; i < batch.size(); ++i) {
    EXPECT_NEAR(incremental[i], batch[i], 1e-9) << "mismatch at row " << i;
  }
}

TEST(MimoTransformTest, Parity_IncrementalMatchesBatch_MultipleChunks) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 10);

  auto node_or = derived.addMimoTransform({t1, t2}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  PJ::NodeId node = *node_or;
  PJ::TopicId out = derived.outputTopics(node)[0];

  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  appendLinearRows(engine, t1, 1.0, 10, 10);
  appendLinearRows(engine, t2, 2.0, 10, 10);
  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto incremental = collectValues(engine, out);

  ASSERT_TRUE(derived.recomputeBatch(node).has_value());
  auto batch = collectValues(engine, out);

  ASSERT_EQ(incremental.size(), batch.size());
  for (std::size_t i = 0; i < batch.size(); ++i) {
    EXPECT_NEAR(incremental[i], batch[i], 1e-9) << "mismatch at row " << i;
  }
}

TEST(MimoTransformTest, ChainedSisoThenMimo) {
  // Compute derivative of two source series (SISO), then sum the derivatives (MIMO).
  // src1: y = 2*t → dy/dt = 2.0
  // src2: y = 3*t → dy/dt = 3.0
  // MIMO sum = 5.0 for each output row.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src1 = makeLinearTopic(engine, ds, 2.0, 11);
  PJ::TopicId src2 = makeLinearTopic(engine, ds, 3.0, 11);

  PJ::NodeId n1 = *derived.addSisoTransform(src1, "d1", ds, std::make_unique<DerivativeTransform>());
  PJ::NodeId n2 = *derived.addSisoTransform(src2, "d2", ds, std::make_unique<DerivativeTransform>());
  PJ::TopicId d1_out = derived.outputTopics(n1)[0];
  PJ::TopicId d2_out = derived.outputTopics(n2)[0];

  auto node_or = derived.addMimoTransform({d1_out, d2_out}, {"sum_deriv"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  PJ::TopicId sum_out = derived.outputTopics(*node_or)[0];

  notify(derived, {src1, src2});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto vals = collectValues(engine, sum_out);
  EXPECT_FALSE(vals.empty());
  for (double v : vals) {
    EXPECT_NEAR(v, 5.0, 1e-6);
  }
}

// When topic A has two rows at t=5 (equal timestamps are permitted by the
// engine), the N-way join must produce exactly one output row at t=5 using
// consistent (last-write-wins) values — NOT two output rows at t=5 (duplicate).
TEST(MimoTransformTest, DuplicateTimestamp_ProducesOneOutputRow) {
  // Topic A: t=0,5,5,10 ns — t=5 appears twice (values 1.0 and 2.0)
  // Topic B: t=0,5,10 ns   — normal, no duplicates
  // Expected join at t=0,5,10 → 3 output rows.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId ta;
  {
    DataWriter w = engine.createWriter();
    auto h = *w.registerScalarSeries(ds, "a_dup", PJ::NumericType::kFloat64);
    ta = h.topic_id;
    w.appendScalar(h, 0LL, 0.0);
    w.appendScalar(h, 5LL, 1.0);  // first row at t=5
    w.appendScalar(h, 5LL, 2.0);  // second row at t=5 (equal timestamp allowed)
    w.appendScalar(h, 10LL, 3.0);
    engine.commitChunks(w.flushAll());
  }

  PJ::TopicId tb;
  {
    DataWriter w = engine.createWriter();
    auto h = *w.registerScalarSeries(ds, "b_dup", PJ::NumericType::kFloat64);
    tb = h.topic_id;
    w.appendScalar(h, 0LL, 10.0);
    w.appendScalar(h, 5LL, 20.0);
    w.appendScalar(h, 10LL, 30.0);
    engine.commitChunks(w.flushAll());
  }

  auto node_or = derived.addMimoTransform({ta, tb}, {"sum_dup"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();

  notify(derived, {ta, tb});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto rows = collectRowsCol(engine, derived.outputTopics(*node_or)[0]);
  // Must produce exactly 3 rows (t=0, t=5, t=10), not 4.
  ASSERT_EQ(rows.size(), 3u) << "Duplicate timestamp in input caused duplicate output rows";
  EXPECT_NEAR(rows[0].second, 10.0, 1e-9);  // 0+10
  // t=5: last-write-wins for A → 2.0; B=20.0 → sum=22.0
  EXPECT_NEAR(rows[1].second, 22.0, 1e-9);
  EXPECT_NEAR(rows[2].second, 33.0, 1e-9);  // 3+30
}

// Parity with staggered inputs: A advances ahead of B across chunk boundaries.
// This tests the watermark's correctness when topic rates differ.
TEST(MimoTransformTest, Parity_StaggeredChunks_IncrementalMatchesBatch) {
  // Chunk 1: A commits t=0..9 (10 rows), B commits t=0,2,4,6,8 (5 rows, even only)
  // Chunk 2: A commits t=10..14 (5 rows), B commits t=10,12,14 (3 rows, even only)
  // Expected joins: t=0,2,4,6,8,10,12,14 (8 rows)
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  DataWriter wa = engine.createWriter();
  auto ha = *wa.registerScalarSeries(ds, "stag_a", PJ::NumericType::kFloat64);
  PJ::TopicId ta = ha.topic_id;

  DataWriter wb = engine.createWriter();
  auto hb = *wb.registerScalarSeries(ds, "stag_b", PJ::NumericType::kFloat64);
  PJ::TopicId tb = hb.topic_id;

  auto node_or = derived.addMimoTransform({ta, tb}, {"stag_sum"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  PJ::NodeId node = *node_or;
  PJ::TopicId out = derived.outputTopics(node)[0];

  for (int i = 0; i < 10; ++i) {
    wa.appendScalar(ha, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
  }
  for (int i = 0; i < 5; ++i) {
    wb.appendScalar(hb, static_cast<PJ::Timestamp>(i * 2) * 1'000'000'000LL, static_cast<double>(i * 2));
  }
  derived.onSourceCommitted(engine.commitChunks(wa.flushAll()));
  derived.onSourceCommitted(engine.commitChunks(wb.flushAll()));
  ASSERT_TRUE(derived.scheduleAll().has_value());

  for (int i = 10; i < 15; ++i) {
    wa.appendScalar(ha, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
  }
  for (int i = 5; i < 8; ++i) {
    wb.appendScalar(hb, static_cast<PJ::Timestamp>(i * 2) * 1'000'000'000LL, static_cast<double>(i * 2));
  }
  derived.onSourceCommitted(engine.commitChunks(wa.flushAll()));
  derived.onSourceCommitted(engine.commitChunks(wb.flushAll()));
  ASSERT_TRUE(derived.scheduleAll().has_value());

  auto incremental = collectRowsCol(engine, out);
  ASSERT_EQ(incremental.size(), 8u) << "Expected 8 joined rows (even timestamps 0..14)";

  ASSERT_TRUE(derived.recomputeBatch(node).has_value());
  auto batch = collectRowsCol(engine, out);

  ASSERT_EQ(incremental.size(), batch.size());
  for (std::size_t i = 0; i < batch.size(); ++i) {
    EXPECT_EQ(incremental[i].first, batch[i].first) << "timestamp mismatch at row " << i;
    EXPECT_NEAR(incremental[i].second, batch[i].second, 1e-9) << "value mismatch at row " << i;
  }
}

// A stateful MIMO transform that accumulates a running sum across calls.
// recompute_batch must call reset() and produce the same result as incremental.
class AccumulatingSumMimoTransform : public IMIMOTransform {
 public:
  std::vector<StorageKind> outputKinds(PJ::Span<const StorageKind> /*input_kinds*/) const override {
    return {StorageKind::kFloat64};
  }

  void reset() override {
    running_sum_ = 0.0;
  }

  bool calculate(
      PJ::Timestamp time, PJ::Span<const VarValue> inputs, PJ::Timestamp& out_time,
      std::vector<VarValue>& output) override {
    out_time = time;
    running_sum_ += std::get<double>(inputs[0]) + std::get<double>(inputs[1]);
    output[0] = running_sum_;
    return true;
  }

 private:
  double running_sum_ = 0.0;
};

TEST(MimoTransformTest, StatefulTransform_RecomputeBatchCallsReset) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 1.0, 5);

  auto node_or = derived.addMimoTransform({t1, t2}, {"acc"}, ds, std::make_unique<AccumulatingSumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  PJ::NodeId node = *node_or;
  PJ::TopicId out = derived.outputTopics(node)[0];

  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  auto incremental = collectValues(engine, out);

  // recompute_batch must reset the transform and produce identical output
  ASSERT_TRUE(derived.recomputeBatch(node).has_value());
  auto batch = collectValues(engine, out);

  ASSERT_EQ(incremental.size(), batch.size());
  for (std::size_t i = 0; i < batch.size(); ++i) {
    EXPECT_NEAR(incremental[i], batch[i], 1e-9) << "mismatch at row " << i;
  }
}

// Notifying about only one of two MIMO inputs should cause the node to run
// but find no new data from the other input and produce no output.
// The watermark must NOT advance, so future data from the other input can match.
TEST(MimoTransformTest, PartialNotify_DoesNotAdvanceWatermark) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  DataWriter w1 = engine.createWriter();
  auto h1 = *w1.registerScalarSeries(ds, "p1", PJ::NumericType::kFloat64);
  PJ::TopicId t1 = h1.topic_id;

  DataWriter w2 = engine.createWriter();
  auto h2 = *w2.registerScalarSeries(ds, "p2", PJ::NumericType::kFloat64);
  PJ::TopicId t2 = h2.topic_id;

  auto node_or = derived.addMimoTransform({t1, t2}, {"partial_sum"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  PJ::TopicId out = derived.outputTopics(*node_or)[0];

  // Commit t1 only, notify only t1
  for (int i = 0; i < 5; ++i) {
    w1.appendScalar(h1, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i));
  }
  derived.onSourceCommitted(engine.commitChunks(w1.flushAll()));
  ASSERT_TRUE(derived.scheduleAll().has_value());

  // No output: t2 has no data yet
  EXPECT_TRUE(collectValues(engine, out).empty());

  for (int i = 0; i < 5; ++i) {
    w2.appendScalar(h2, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL, static_cast<double>(i * 2));
  }
  derived.onSourceCommitted(engine.commitChunks(w2.flushAll()));
  ASSERT_TRUE(derived.scheduleAll().has_value());

  // Now all 5 joins should be found (watermark was NOT advanced by the first schedule)
  auto rows = collectRowsCol(engine, out);
  ASSERT_EQ(rows.size(), 5u) << "Watermark advanced incorrectly; missed joins after lazy topic";
  for (int i = 0; i < 5; ++i) {
    EXPECT_NEAR(rows[i].second, static_cast<double>(i) + static_cast<double>(i * 2), 1e-9);
  }
}

class WrongOutputKindsMimoTransform : public IMIMOTransform {
 public:
  std::vector<StorageKind> outputKinds(PJ::Span<const StorageKind> /*input_kinds*/) const override {
    return {StorageKind::kFloat64, StorageKind::kFloat64};  // returns 2 but caller expects 1
  }

  bool calculate(PJ::Timestamp, PJ::Span<const VarValue>, PJ::Timestamp&, std::vector<VarValue>&) override {
    return false;
  }
};

TEST(MimoTransformTest, WrongOutputKindsCount_Fails) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 5);
  // One output topic name but op returns two kinds → error
  auto r = derived.addMimoTransform({t1}, {"single_out"}, ds, std::make_unique<WrongOutputKindsMimoTransform>());
  EXPECT_FALSE(r.has_value());
}

TEST(MimoTransformTest, TopologicalOrder_MimoComesAfterSiso) {
  // n1: src→d1, n2: src→d2, n_mimo: (d1,d2)→sum. Order: n1,n2 before n_mimo.
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::NodeId n1 = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  PJ::NodeId n2 = *derived.addSisoTransform(src, "d2", ds, std::make_unique<DerivativeTransform>());
  PJ::TopicId d1_out = derived.outputTopics(n1)[0];
  PJ::TopicId d2_out = derived.outputTopics(n2)[0];

  PJ::NodeId n_mimo = *derived.addMimoTransform({d1_out, d2_out}, {"sum"}, ds, std::make_unique<SumMimoTransform>());

  auto order = derived.topologicalOrder();
  ASSERT_EQ(order.size(), 3u);

  auto pos = [&](PJ::NodeId id) {
    return static_cast<std::size_t>(std::find(order.begin(), order.end(), id) - order.begin());
  };
  EXPECT_LT(pos(n1), pos(n_mimo));
  EXPECT_LT(pos(n2), pos(n_mimo));
}

// Identity SISO transform: passes value through unchanged, preserving StorageKind.
class Uint64IdentityTransform : public ISISOTransform {
 public:
  StorageKind outputKind(StorageKind input_kind) const override {
    return input_kind;
  }

  bool calculate(PJ::Timestamp time, const VarValue& input, PJ::Timestamp& out_time, VarValue& out_value) override {
    out_time = time;
    out_value = input;
    return true;
  }
};

TEST(IncrementalEngine, Uint64PrecisionRoundTrip) {
  DataEngine engine;
  auto ds = makeDataset(engine);

  // Create a uint64 scalar topic with values that exceed double precision (>2^53)
  // and exceed int64_t range (>INT64_MAX).
  DataWriter writer = engine.createWriter();
  auto handle_or = writer.registerScalarSeries(ds, "u64_src", PJ::NumericType::kUint64);
  ASSERT_TRUE(handle_or.has_value());
  PJ::TopicId src_tid = handle_or->topic_id;

  const std::vector<uint64_t> test_values = {
      0ULL,
      42ULL,
      (1ULL << 53) + 1,                     // first value not exactly representable as double
      std::numeric_limits<int64_t>::max(),  // INT64_MAX
      static_cast<uint64_t>(std::numeric_limits<int64_t>::max()) + 1,  // INT64_MAX + 1
      std::numeric_limits<uint64_t>::max(),                            // UINT64_MAX
  };

  for (std::size_t i = 0; i < test_values.size(); ++i) {
    auto ts = static_cast<PJ::Timestamp>(i * 1'000'000'000LL);
    writer.appendScalar(*handle_or, ts, test_values[i]);
  }
  engine.commitChunks(writer.flushAll());

  IncrementalEngine derived(engine);
  auto node_or = derived.addSisoTransform(src_tid, "u64_out", ds, std::make_unique<Uint64IdentityTransform>());
  ASSERT_TRUE(node_or.has_value());

  derived.onSourceCommitted({&src_tid, 1});
  auto s = derived.scheduleAll();
  ASSERT_TRUE(s.has_value()) << s.error();

  auto out_topics = derived.outputTopics(*node_or);
  ASSERT_EQ(out_topics.size(), 1u);

  const TopicStorage* out_storage = engine.getTopicStorage(out_topics[0]);
  ASSERT_NE(out_storage, nullptr);
  const auto& chunks = out_storage->sealedChunks();
  ASSERT_EQ(chunks.size(), 1u);
  ASSERT_EQ(chunks[0].stats.row_count, test_values.size());

  for (std::size_t i = 0; i < test_values.size(); ++i) {
    uint64_t actual = chunks[0].readNumericAsUint64(0, i);
    EXPECT_EQ(actual, test_values[i]) << "Mismatch at row " << i;
  }
}

// Late (out-of-order) input commits: transforms have a strict sequential contract (ascending timestamps, state
// across calls), so an input commit that lands at or before a node's already-processed watermark cannot be applied
// incrementally: the node must reset and fully replay its now-time-sorted input.

// Append one row (ts, value) to an existing scalar topic and commit.
static void appendRow(DataEngine& engine, PJ::TopicId topic_id, PJ::Timestamp ts, double value) {
  DataWriter writer = engine.createWriter();
  auto s = writer.beginRow(topic_id, ts);
  (void)s;
  writer.set(topic_id, 0, value);
  auto s2 = writer.finishRow(topic_id);
  (void)s2;
  engine.commitChunks(writer.flushAll());
}

// Chunk ids are drawn at seal, so a writer can commit a chunk after another writer's newer one. The node must still
// read it: it skips chunks whose id is at or below what it already consumed.
TEST(IncrementalEngineTest, ChunkSealedBeforeACommittedOneStillReachesTheNode) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId src = makeLinearTopic(engine, ds, 2.0, 5);  // t = 0..4 s
  PJ::NodeId node = *derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  DataWriter held_writer = engine.createWriter();
  ASSERT_TRUE(held_writer.beginRow(src, 10'000'000'000LL).has_value());
  held_writer.set(src, 0, 20.0);
  ASSERT_TRUE(held_writer.finishRow(src).has_value());
  auto held = held_writer.flushAll();  // sealed: its id is now older than the next chunk's

  appendLinearRows(engine, src, 2.0, 5, /*start_i=*/5);  // t = 5..9 s
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  engine.commitChunks(std::move(held));
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  const auto rows = collectRowsCol(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(rows.size(), 10u);
  EXPECT_EQ(rows.back().first, 10'000'000'000LL);
}

TEST(IncrementalEngineTest, SisoLateInputCommitTriggersFullRecompute) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  // Rows at t = 0..4 s on a slope-2 line: derivative is 2.0 everywhere.
  PJ::TopicId src = makeLinearTopic(engine, ds, 2.0, 5);
  PJ::NodeId node = *derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectValues(engine, derived.outputTopics(node)[0]).size(), 4u);

  // Late commit BEFORE the processed watermark: (2.5 s, 100.0), far off the line.
  appendRow(engine, src, 2'500'000'000LL, 100.0);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  // Correct output = derivative over the merged, time-sorted input
  // {0:0, 1:2, 2:4, 2.5:100, 3:6, 4:8}. A stateful incremental run that feeds
  // the late row after t=4 (or skips it) produces different values.
  const std::vector<std::pair<PJ::Timestamp, double>> expected = {
      {1'000'000'000LL, 2.0},    {2'000'000'000LL, 2.0}, {2'500'000'000LL, 192.0},
      {3'000'000'000LL, -188.0}, {4'000'000'000LL, 2.0},
  };
  const auto rows = collectRowsCol(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(rows.size(), expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_EQ(rows[i].first, expected[i].first) << "timestamp at row " << i;
    EXPECT_NEAR(rows[i].second, expected[i].second, 1e-6) << "value at row " << i;
  }
}

// A late commit fully recomputes A and cascades into B. When only B fails, the error
// is B's: A's rebuilt output is complete, so A must not report B's failure.
TEST(IncrementalEngineTest, LateInputRecomputeRecordsADownstreamFailureOnTheFailingNodeOnly) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::NodeId a = *derived.addSisoTransform(src, "a", ds, std::make_unique<IdentityTransform>());
  PJ::NodeId b =
      *derived.addSisoTransform(derived.outputTopics(a)[0], "b", ds, std::make_unique<FailAfterNTransform>(5));
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_TRUE(derived.nodeError(b).empty());

  appendRow(engine, src, 2'500'000'000LL, 100.0);  // behind A's watermark: full recompute of A, then B
  notify(derived, {src});
  EXPECT_FALSE(derived.scheduleAll().has_value());

  EXPECT_EQ(collectValues(engine, derived.outputTopics(a)[0]).size(), 6u);
  EXPECT_TRUE(derived.nodeError(a).empty()) << derived.nodeError(a);
  EXPECT_EQ(derived.nodeError(b), "FailAfterNTransform: boom");
}

TEST(MimoTransformTest, MimoLateInputCommitTriggersFullRecompute) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  // Matching timestamps t = 0..4 s on both inputs; sum = 3t.
  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 5);
  PJ::NodeId node = *derived.addMimoTransform({t1, t2}, {"sum_out"}, ds, std::make_unique<SumMimoTransform>());
  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectRowsCol(engine, derived.outputTopics(node)[0]).size(), 5u);

  // Late commits BEFORE the watermark: both inputs gain a row at t = 2.5 s.
  appendRow(engine, t1, 2'500'000'000LL, 10.0);
  appendRow(engine, t2, 2'500'000'000LL, 20.0);
  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  // The joined timestamp set now includes 2.5 s; a timestamp-watermark
  // incremental run silently drops it.
  const std::vector<std::pair<PJ::Timestamp, double>> expected = {
      {0, 0.0},
      {1'000'000'000LL, 3.0},
      {2'000'000'000LL, 6.0},
      {2'500'000'000LL, 30.0},
      {3'000'000'000LL, 9.0},
      {4'000'000'000LL, 12.0},
  };
  const auto rows = collectRowsCol(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(rows.size(), expected.size());
  for (std::size_t i = 0; i < expected.size(); ++i) {
    EXPECT_EQ(rows[i].first, expected[i].first) << "timestamp at row " << i;
    EXPECT_NEAR(rows[i].second, expected[i].second, 1e-6) << "value at row " << i;
  }
}

// A chunk takes its id when it is sealed, and a writer can hold a sealed chunk before it
// commits it. A late chunk can therefore reach one input after another input's newer
// chunk was consumed, and must still replay the node.
TEST(MimoTransformTest, MimoLateChunkWithAnOlderIdTriggersFullRecompute) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 5);
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 5);
  PJ::NodeId node = *derived.addMimoTransform({t1, t2}, {"sum_out"}, ds, std::make_unique<SumMimoTransform>());
  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  DataWriter held = engine.createWriter();
  ASSERT_TRUE(held.beginRow(t1, 2'500'000'000LL).has_value());
  held.set(t1, 0, 10.0);
  ASSERT_TRUE(held.finishRow(t1).has_value());
  auto sealed_first = held.flushAll();
  appendRow(engine, t2, 2'500'000'000LL, 20.0);
  notify(derived, {t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  engine.commitChunks(std::move(sealed_first));
  notify(derived, {t1});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  const auto rows = collectRowsCol(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(rows.size(), 6u);
  EXPECT_EQ(rows[3].first, 2'500'000'000LL);
  EXPECT_NEAR(rows[3].second, 30.0, 1e-6);
}

// Retention evicts a chunk one input sealed before another input's consumed chunk: the node never read it, so it
// records a gap, though the evicted id is below the newest id the node consumed across its inputs.
TEST(MimoTransformTest, MimoEvictionOfAnOlderIdUnreadChunkRecordsAGap) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 5);  // t = 0..4 s
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 5);
  PJ::NodeId node = *derived.addMimoTransform({t1, t2}, {"sum_out"}, ds, std::make_unique<SumMimoTransform>());
  notify(derived, {t1, t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  DataWriter held = engine.createWriter();
  ASSERT_TRUE(held.beginRow(t1, 5'000'000'000LL).has_value());
  held.set(t1, 0, 5.0);
  ASSERT_TRUE(held.finishRow(t1).has_value());
  auto sealed_first = held.flushAll();
  appendLinearRows(engine, t2, 2.0, 5, /*start_i=*/5);  // t = 5..9 s, a newer id the node consumes
  notify(derived, {t2});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  engine.commitChunks(std::move(sealed_first));  // t1's 5 s row, never read by the node
  appendLinearRows(engine, t1, 1.0, 10, /*start_i=*/20);
  appendLinearRows(engine, t2, 2.0, 10, /*start_i=*/20);
  notify(derived, {t1, t2});
  engine.enforceRetention(9'000'000'000LL, ds);  // keeps 20..29 s on both inputs
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_EQ(derived.gaps(node).size(), 1u);
}

// A MIMO input whose column appears mid-stream: the early chunk has one column and the node reads column 1, so the
// old chunk's rows must be skipped, not read out of bounds (AddressSanitizer reports such a read).
TEST(MimoTransformTest, MidStreamColumn_OldChunkNotOutOfBounds) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  // Input A: schemaless topic; column "a" first (chunk with 1 column), then "b" added
  // mid-stream (chunk with 2 columns).
  DataWriter w = engine.createWriter();
  auto ta_or = w.registerTopic(ds, TopicDescriptor{.name = "multi", .schema_id = 0, .dataset_id = ds});
  ASSERT_TRUE(ta_or.has_value()) << ta_or.error();
  const PJ::TopicId ta = *ta_or;
  ASSERT_TRUE(w.ensureColumn(ta, "a", PJ::PrimitiveType::kFloat64).has_value());
  for (int i = 0; i < 3; ++i) {  // ts 0,1,2 — column 0 only
    const PJ::Timestamp ts = static_cast<PJ::Timestamp>(i) * 1'000'000'000LL;
    ASSERT_TRUE(w.beginRow(ta, ts).has_value());
    w.set<double>(ta, 0, static_cast<double>(i));
    ASSERT_TRUE(w.finishRow(ta).has_value());
  }
  engine.commitChunks(w.flushAll());  // seals chunk A (1 column)

  DataWriter w2 = engine.createWriter();
  ASSERT_TRUE(w2.ensureColumn(ta, "b", PJ::PrimitiveType::kFloat64).has_value());  // 2nd column, seals layout
  for (int i = 3; i < 6; ++i) {                                                    // ts 3,4,5 — columns 0 and 1
    const PJ::Timestamp ts = static_cast<PJ::Timestamp>(i) * 1'000'000'000LL;
    ASSERT_TRUE(w2.beginRow(ta, ts).has_value());
    w2.set<double>(ta, 0, static_cast<double>(i));
    w2.set<double>(ta, 1, 10.0 * static_cast<double>(i));
    ASSERT_TRUE(w2.finishRow(ta).has_value());
  }
  engine.commitChunks(w2.flushAll());  // chunk B (2 columns)

  // Input B: single scalar topic, ts 0..5 (overlaps A on every timestamp).
  const PJ::TopicId tb = makeLinearTopic(engine, ds, 2.0, 6);

  // MIMO reads column 1 of A (valid in the current 2-column schema) and column 0 of B.
  auto node_or =
      derived.addMimoTransform({ta, tb}, {"sum"}, ds, std::make_unique<SumMimoTransform>(), /*input_columns=*/{1, 0});
  ASSERT_TRUE(node_or.has_value()) << node_or.error();

  notify(derived, {ta, tb});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  // ts 0,1,2 map to chunk A which lacks column 1 → those rows are skipped; only ts
  // 3,4,5 produce output (sum of A.b + B.value).
  const auto rows = collectRowsCol(engine, derived.outputTopics(*node_or)[0]);
  EXPECT_EQ(rows.size(), 3u);
}

// Topic "xy" with float64 x, y: rows at 1000/1001/1002, x null at 1001.
static PJ::TopicId makeXyTopicWithNullX(DataEngine& engine, PJ::DatasetId ds) {
  DataWriter writer = engine.createWriter();
  PJ::SchemaId schema_id = *writer.registerSchema(
      "xy",
      makeStruct("xy", {makePrimitive("x", PrimitiveType::kFloat64), makePrimitive("y", PrimitiveType::kFloat64)}));
  TopicDescriptor td;
  td.name = "xy_topic";
  td.schema_id = schema_id;
  td.dataset_id = ds;
  PJ::TopicId tid = *writer.registerTopic(ds, td);
  const std::optional<double> xs[] = {1.0, std::nullopt, 3.0};
  for (int i = 0; i < 3; ++i) {
    (void)writer.beginRow(tid, 1000 + i);
    if (xs[i].has_value()) {
      writer.set(tid, 0, *xs[i]);
    }
    writer.set(tid, 1, 10.0 * (i + 1));
    (void)writer.finishRow(tid);  // an unset x is null
  }
  engine.commitChunks(writer.flushAll());
  return tid;
}

TEST(IncrementalEngineNullInputTest, SisoSkipsNullInputCells) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = makeXyTopicWithNullX(engine, ds);

  auto node_or = derived.addSisoTransform(tid, "x_id", ds, std::make_unique<IdentityTransform>(), 0);
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  ASSERT_TRUE(derived.scheduleAll().has_value());

  const auto rows = collectRows(engine, derived.outputTopics(*node_or)[0]);
  const std::vector<std::pair<PJ::Timestamp, double>> expected = {{1000, 1.0}, {1002, 3.0}};
  EXPECT_EQ(rows, expected);  // no fabricated 0.0 at 1001
}

TEST(IncrementalEngineNullInputTest, MimoSkipsJoinsWithANullInput) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId tid = makeXyTopicWithNullX(engine, ds);

  auto node_or = derived.addMimoTransform({tid, tid}, {"sum"}, ds, std::make_unique<SumMimoTransform>(), {0, 1});
  ASSERT_TRUE(node_or.has_value()) << node_or.error();
  ASSERT_TRUE(derived.scheduleAll().has_value());

  const auto rows = collectRows(engine, derived.outputTopics(*node_or)[0]);
  const std::vector<std::pair<PJ::Timestamp, double>> expected = {{1000, 11.0}, {1002, 33.0}};
  EXPECT_EQ(rows, expected);
}

TEST(IncrementalEngineRetentionTest, ReplayHonoursTheInputRetentionFloor) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);
  constexpr PJ::Timestamp kSec = 1'000'000'000LL;
  PJ::TopicId t1 = makeLinearTopic(engine, ds, 1.0, 5);  // one chunk, t = 0..4 s
  PJ::TopicId t2 = makeLinearTopic(engine, ds, 2.0, 5);
  engine.getTopicStorage(t1)->evictBefore(2 * kSec);  // the chunk straddles: rows 0..1 s are evicted
  ASSERT_EQ(engine.getTopicStorage(t1)->sealedChunks().size(), 1U);

  auto siso = derived.addSisoTransform(t1, "id", ds, std::make_unique<IdentityTransform>());
  auto mimo = derived.addMimoTransform({t1, t2}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  ASSERT_TRUE(siso.has_value() && mimo.has_value());
  ASSERT_TRUE(derived.scheduleAll().has_value());

  for (const PJ::NodeId node : {*siso, *mimo}) {
    const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
    ASSERT_EQ(rows.size(), 3U) << "node " << node;
    EXPECT_EQ(rows.front().first, 2 * kSec) << "node " << node;
  }
}

// Running sum — stateful, so a slice boundary that dropped, repeated or reordered a
// row changes every later value. Busy-waits `spin` per sample, so a row costs at least
// that much wall time however the scheduler treats the thread; sticky-fails after
// `fail_after` samples when set. calls() counts calculate() invocations and survives reset().
class SlowRunningSumTransform : public ISISOTransform {
 public:
  explicit SlowRunningSumTransform(std::chrono::microseconds spin = {}, int fail_after = -1)
      : spin_(spin), fail_after_(fail_after) {}
  void reset() override {
    sum_ = 0.0;
    seen_ = 0;
    failed_ = false;
  }
  bool calculate(PJ::Timestamp time, const VarValue& input, PJ::Timestamp& out_time, VarValue& out_value) override {
    ++calls_;
    const auto until = std::chrono::steady_clock::now() + spin_;
    while (std::chrono::steady_clock::now() < until) {}
    if (fail_after_ >= 0 && seen_ >= fail_after_) {
      failed_ = true;
      return false;
    }
    ++seen_;
    sum_ += std::get<double>(input);
    out_time = time;
    out_value = sum_;
    return true;
  }
  [[nodiscard]] bool failed() const override {
    return failed_;
  }
  [[nodiscard]] const std::string& error() const override {
    static const std::string kErr = "SlowRunningSumTransform: boom";
    return kErr;
  }
  [[nodiscard]] std::size_t calls() const {
    return calls_;
  }

 private:
  std::chrono::microseconds spin_;
  int fail_after_;
  std::size_t calls_ = 0;
  double sum_ = 0.0;
  int seen_ = 0;
  bool failed_ = false;
};

constexpr std::chrono::microseconds kSlowRow{20};
constexpr std::chrono::milliseconds kStepBudget{5};

// The most rows one step can feed. Each row costs at least kSlowRow of wall time, so a step
// that has fed N rows has spent at least N * kSlowRow: it cannot run past the budget by more
// than the engine's clock-check stride (kRowsPerDeadlineCheck = 16 in incremental_engine.cpp),
// however long the scheduler stalls the thread. The 64 rows are that stride with headroom: if
// the stride is ever raised past 64, this bound must follow it. Rows, not elapsed time, because a wall
// bound on a step is exactly what a loaded machine breaks.
constexpr std::size_t kMaxRowsPerStep = static_cast<std::size_t>(kStepBudget / kSlowRow) + 64;

struct StepLog {
  int steps = 0;
  std::size_t most_rows = 0;  // calculate() calls of the largest step; 0 without a probe
};

// Step `node` until it reports done; records the step count and, given the node's transform
// as `probe`, the rows fed by the largest step.
static StepLog materializeFully(
    IncrementalEngine& derived, PJ::NodeId node, std::chrono::nanoseconds budget,
    const SlowRunningSumTransform* probe = nullptr) {
  StepLog log;
  for (int guard = 0; guard < 100000; ++guard) {
    const std::size_t before = probe ? probe->calls() : 0;
    auto done = derived.materializeStep(node, budget);
    log.most_rows = std::max(log.most_rows, probe ? probe->calls() - before : 0);
    ++log.steps;
    EXPECT_TRUE(done.has_value()) << done.error();
    if (!done.has_value() || *done) {
      break;
    }
  }
  return log;
}

// Synchronous reference: a fresh running-sum node over `input`, run by scheduleAll().
static std::vector<std::pair<PJ::Timestamp, double>> synchronousRunningSum(
    DataEngine& engine, IncrementalEngine& derived, PJ::TopicId input, PJ::DatasetId ds, const std::string& name) {
  auto node = derived.addSisoTransform(input, name, ds, std::make_unique<SlowRunningSumTransform>());
  EXPECT_TRUE(node.has_value());
  EXPECT_TRUE(derived.scheduleAll().has_value());
  return collectRows(engine, derived.outputTopics(*node)[0]);
}

TEST(IncrementalEngineTimeSliceTest, StepsStayWithinBudgetAndMatchSynchronousReplay) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 4000);  // four 1024-row chunks
  auto transform = std::make_unique<SlowRunningSumTransform>(kSlowRow);
  const SlowRunningSumTransform* probe = transform.get();  // owned by the engine from here on
  auto node = derived.addSisoTransform(src, "sliced", ds, std::move(transform));
  ASSERT_TRUE(node.has_value());
  const PJ::TopicId out = derived.outputTopics(*node)[0];

  auto first = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(first.has_value());
  EXPECT_FALSE(*first);
  const std::size_t after_first = collectRows(engine, out).size();
  EXPECT_GT(after_first, 0u);
  EXPECT_LE(after_first, kMaxRowsPerStep);
  EXPECT_EQ(derived.deferredNodes(), std::vector<PJ::NodeId>{*node});

  // A deferred node is the stepper's: a scheduling pass leaves it untouched.
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, out).size(), after_first);

  const StepLog log = materializeFully(derived, *node, kStepBudget, probe);
  // 4000 rows x 20 us = 80 ms of work in 5 ms steps.
  EXPECT_GE(log.steps + 1, 8);
  EXPECT_LE(log.most_rows, kMaxRowsPerStep);
  EXPECT_EQ(collectRows(engine, out), synchronousRunningSum(engine, derived, src, ds, "sync"));
  EXPECT_TRUE(derived.deferredNodes().empty());

  auto again = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(again.has_value());
  EXPECT_TRUE(*again);
}

TEST(IncrementalEngineTimeSliceTest, InOrderAppendsDuringReplayAreConsumed) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 3000);
  auto node = derived.addSisoTransform(src, "sliced", ds, std::make_unique<SlowRunningSumTransform>(kSlowRow));
  ASSERT_TRUE(node.has_value());
  auto first = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(first.has_value());
  ASSERT_FALSE(*first);

  appendLinearRows(engine, src, 1.0, 500, 3000);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  materializeFully(derived, *node, kStepBudget);

  const auto rows = collectRows(engine, derived.outputTopics(*node)[0]);
  EXPECT_EQ(rows.size(), 3500u);
  EXPECT_EQ(rows, synchronousRunningSum(engine, derived, src, ds, "sync"));
}

TEST(IncrementalEngineTimeSliceTest, OutOfOrderAppendDuringReplayReplaysInFull) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 3000, /*step_ns=*/2);
  auto node = derived.addSisoTransform(src, "sliced", ds, std::make_unique<SlowRunningSumTransform>(kSlowRow));
  ASSERT_TRUE(node.has_value());
  auto first = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(first.has_value());
  ASSERT_FALSE(*first);

  // Odd timestamps interleave with the committed even ones: late input.
  DataWriter writer = engine.createWriter();
  for (int i = 0; i < 100; ++i) {
    ASSERT_TRUE(writer.beginRow(src, 2 * i + 1).has_value());
    writer.set(src, 0, 1000.0 + i);
    ASSERT_TRUE(writer.finishRow(src).has_value());
  }
  engine.commitChunks(writer.flushAll());
  notify(derived, {src});

  materializeFully(derived, *node, kStepBudget);
  const auto rows = collectRows(engine, derived.outputTopics(*node)[0]);
  EXPECT_EQ(rows.size(), 3100u);
  EXPECT_EQ(rows, synchronousRunningSum(engine, derived, src, ds, "sync"));
}

TEST(IncrementalEngineTimeSliceTest, RemovedNodeEndsTheReplay) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 3000);
  auto node = derived.addSisoTransform(src, "sliced", ds, std::make_unique<SlowRunningSumTransform>(kSlowRow));
  ASSERT_TRUE(node.has_value());
  auto first = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(first.has_value());
  ASSERT_FALSE(*first);

  ASSERT_TRUE(derived.removeNode(*node).has_value());
  EXPECT_FALSE(derived.materializeStep(*node, kStepBudget).has_value());
  // The name is free again and a new node over the same input replays normally.
  EXPECT_EQ(synchronousRunningSum(engine, derived, src, ds, "sliced").size(), 3000u);
}

TEST(IncrementalEngineTimeSliceTest, ReplaceDuringReplayFinishesWithTheNewOperator) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 3000);
  auto node = derived.addSisoTransform(src, "sliced", ds, std::make_unique<SlowRunningSumTransform>(kSlowRow));
  ASSERT_TRUE(node.has_value());
  auto first = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(first.has_value());
  ASSERT_FALSE(*first);

  ASSERT_TRUE(derived.replaceSisoTransform(*node, std::make_unique<ScaleByTwoTransform>()).has_value());
  auto done = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(done.has_value());
  EXPECT_TRUE(*done);
  const std::vector<double> values = collectValues(engine, derived.outputTopics(*node)[0]);
  ASSERT_EQ(values.size(), 3000u);
  for (std::size_t i = 0; i < values.size(); ++i) {
    EXPECT_DOUBLE_EQ(values[i], 2.0 * static_cast<double>(i));
  }
}

TEST(IncrementalEngineTimeSliceTest, ReplacedInputDataDuringReplayMatchesASynchronousNode) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::DatasetId out_ds = makeDataset(engine, "derived");
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 3000);
  auto sync_node = derived.addSisoTransform(src, "sync", out_ds, std::make_unique<SlowRunningSumTransform>());
  ASSERT_TRUE(sync_node.has_value());
  ASSERT_TRUE(derived.scheduleAll().has_value());
  auto node = derived.addSisoTransform(src, "sliced", out_ds, std::make_unique<SlowRunningSumTransform>(kSlowRow));
  ASSERT_TRUE(node.has_value());
  auto first = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(first.has_value());
  ASSERT_FALSE(*first);

  // Reload: the input's chunks are freed and new data (different values) lands.
  engine.clearDatasetChunks(ds);
  appendLinearRows(engine, src, 3.0, 2000, 0);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  materializeFully(derived, *node, kStepBudget);

  const auto rows = collectRows(engine, derived.outputTopics(*node)[0]);
  EXPECT_EQ(rows.size(), 2000u);
  EXPECT_EQ(rows, collectRows(engine, derived.outputTopics(*sync_node)[0]));
}

TEST(IncrementalEngineTimeSliceTest, FailingStepEndsTheReplayWithAnError) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 3000);
  auto node = derived.addSisoTransform(
      src, "sliced", ds, std::make_unique<SlowRunningSumTransform>(kSlowRow, /*fail_after=*/2500));
  ASSERT_TRUE(node.has_value());
  bool failed = false;
  for (int step = 0; step < 100000 && !failed; ++step) {
    auto done = derived.materializeStep(*node, kStepBudget);
    failed = !done.has_value();
    if (done.has_value() && *done) {
      break;
    }
  }
  EXPECT_TRUE(failed);
  // No longer deferred: the next pass is an ordinary (quiet) one.
  EXPECT_TRUE(derived.deferredNodes().empty());
  EXPECT_EQ(derived.nodeError(*node), "SlowRunningSumTransform: boom");
  auto after = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(after.has_value());
  EXPECT_TRUE(*after);
  // A step boundary can land exactly on the failing row on a slow machine: up to fail_after rows may be committed,
  // never one past it.
  EXPECT_LE(collectRows(engine, derived.outputTopics(*node)[0]).size(), 2500u);

  // The error stays with the node while its op is failed, and a successful replay clears it.
  appendLinearRows(engine, src, 1.0, 10, 3000);
  notify(derived, {src});
  EXPECT_FALSE(derived.scheduleAll().has_value());
  EXPECT_EQ(derived.nodeError(*node), "SlowRunningSumTransform: boom");
  ASSERT_TRUE(derived.replaceSisoTransform(*node, std::make_unique<ScaleByTwoTransform>()).has_value());
  EXPECT_TRUE(derived.nodeError(*node).empty());
}

// deferredNodes() is the one list of pending replays: creation order, and a node
// leaves it as soon as anything ends its replay — here a reload's binding restore,
// which queues a full replay for the next scheduling pass instead.
TEST(IncrementalEngineTimeSliceTest, DeferredNodesListPendingReplaysInCreationOrder) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 3000);
  auto first = derived.addSisoTransform(src, "first", ds, std::make_unique<SlowRunningSumTransform>(kSlowRow));
  auto second = derived.addSisoTransform(src, "second", ds, std::make_unique<SlowRunningSumTransform>(kSlowRow));
  ASSERT_TRUE(first.has_value());
  ASSERT_TRUE(second.has_value());
  EXPECT_TRUE(derived.deferredNodes().empty());
  auto second_step = derived.materializeStep(*second, kStepBudget);
  auto first_step = derived.materializeStep(*first, kStepBudget);
  ASSERT_TRUE(second_step.has_value() && first_step.has_value());
  ASSERT_FALSE(*second_step || *first_step);
  EXPECT_EQ(derived.deferredNodes(), (std::vector<PJ::NodeId>{*first, *second}));

  auto binding = derived.inputBindingState(*first);
  ASSERT_TRUE(binding.has_value());
  ASSERT_TRUE(derived.restoreInputBindingState(*first, *binding).has_value());
  EXPECT_EQ(derived.deferredNodes(), std::vector<PJ::NodeId>{*second});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  materializeFully(derived, *second, kStepBudget);
  EXPECT_TRUE(derived.deferredNodes().empty());

  const auto reference = synchronousRunningSum(engine, derived, src, ds, "sync");
  EXPECT_EQ(collectRows(engine, derived.outputTopics(*first)[0]), reference);
  EXPECT_EQ(collectRows(engine, derived.outputTopics(*second)[0]), reference);
}

TEST(IncrementalEngineTimeSliceTest, DownstreamNodeFollowsTheGrowingOutput) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 3000);
  auto node = derived.addSisoTransform(src, "sliced", ds, std::make_unique<SlowRunningSumTransform>(kSlowRow));
  ASSERT_TRUE(node.has_value());
  auto first = derived.materializeStep(*node, kStepBudget);
  ASSERT_TRUE(first.has_value());
  ASSERT_FALSE(*first);
  auto child =
      derived.addSisoTransform(derived.outputTopics(*node)[0], "child", ds, std::make_unique<ScaleByTwoTransform>());
  ASSERT_TRUE(child.has_value());
  for (int guard = 0; guard < 100000; ++guard) {
    auto done = derived.materializeStep(*node, kStepBudget);
    ASSERT_TRUE(done.has_value());
    ASSERT_TRUE(derived.scheduleAll().has_value());
    if (*done) {
      break;
    }
  }
  const auto parent_rows = collectRows(engine, derived.outputTopics(*node)[0]);
  const auto child_rows = collectRows(engine, derived.outputTopics(*child)[0]);
  ASSERT_EQ(child_rows.size(), 3000u);
  ASSERT_EQ(parent_rows.size(), 3000u);
  for (std::size_t i = 0; i < child_rows.size(); ++i) {
    EXPECT_EQ(child_rows[i].first, parent_rows[i].first);
    EXPECT_DOUBLE_EQ(child_rows[i].second, 2.0 * parent_rows[i].second);
  }
}

TEST(IncrementalEngineTest, FallingBehindRetentionSkipsToLiveAndRecordsTheGap) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  // Chunk A: ts 0..9s (10 rows, one flush -> one sealed chunk).
  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::NodeId node = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_TRUE(derived.gaps(node).empty());
  {
    const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
    ASSERT_EQ(rows.size(), 10u);
    EXPECT_EQ(rows.back().first, 9'000'000'000LL);  // watermark now at 9s
  }

  // Chunks B (10..19s) and C (20..29s), each a SEPARATE flush. Nothing schedules the
  // node in between; retention then evicts A (which the node consumed) and B (which it
  // never saw): t_max(29s) - window(9s) = keep_min 20s. B's rows are lost to the node, so
  // it records a gap from its watermark (9s) to the first retained timestamp (20s, C's
  // own start, so no chunk straddles the cutoff).
  appendLinearRows(engine, src, 1.0, 10, 10);
  appendLinearRows(engine, src, 1.0, 10, 20);
  notify(derived, {src});
  engine.enforceRetention(9'000'000'000LL, ds);

  ASSERT_TRUE(derived.scheduleAll().has_value());

  const auto gaps = derived.gaps(node);
  ASSERT_EQ(gaps.size(), 1u);
  EXPECT_EQ(gaps[0].from, 9'000'000'000LL);
  EXPECT_EQ(gaps[0].to, 20'000'000'000LL);

  // The op was reset and replayed only over what's still retained (chunk C) —
  // not a duplicate of chunk A's already-committed output.
  const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(rows.size(), 10u);
  EXPECT_EQ(rows.front().first, 20'000'000'000LL);
  EXPECT_EQ(rows.back().first, 29'000'000'000LL);

  // A further schedule with nothing new and no further eviction records no
  // additional gap.
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(derived.gaps(node).size(), 1u);
}

TEST(IncrementalEngineTest, FileDatasetNeverGaps) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::NodeId node = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_TRUE(derived.gaps(node).empty());

  // A file dataset never calls DataEngine::enforceRetention: more data
  // arrives, the node stays caught up, and no retention floor is ever raised
  // underneath it — so it can never satisfy the "fell behind retention" check.
  appendLinearRows(engine, src, 1.0, 50, 10);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_TRUE(derived.gaps(node).empty());

  const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
  EXPECT_EQ(rows.size(), 60u);  // every row processed incrementally, none skipped
}

TEST(IncrementalEngineTest, GapReplayDoesNotResurrectRowsBelowTheFloor) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  PJ::DatasetId ds = makeDataset(engine);

  // Chunk A: ts 0..9s (10 rows, one flush -> one sealed chunk).
  PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);
  PJ::NodeId siso = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  // A MIMO node over two copies of the same topic (default input_columns is
  // column 0 for every input), so the same "fell behind" gap logic is covered
  // for stageMimoRowsScan too.
  PJ::NodeId mimo = *derived.addMimoTransform({src, src}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  for (const PJ::NodeId node : {siso, mimo}) {
    EXPECT_TRUE(derived.gaps(node).empty()) << "node " << node;
    const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
    ASSERT_EQ(rows.size(), 10u) << "node " << node;
    EXPECT_EQ(rows.back().first, 9'000'000'000LL) << "node " << node;  // watermark now at 9s
  }

  // Chunk B: ts 10..19s, a SEPARATE flush -> a separate sealed chunk. Neither
  // node is scheduled against it before retention runs. The window is chosen
  // so the cutoff falls INSIDE chunk B, not at its start: t_max(19s) -
  // window(4s) = keep_min 15s. Chunk A is evicted wholesale (t_max 9s < 15s),
  // but chunk B (10..19s) straddles 15s and stays physically whole, with rows
  // 10..14s hidden below the retention floor though still physically present.
  appendLinearRows(engine, src, 1.0, 10, 10);
  notify(derived, {src});
  engine.enforceRetention(4'000'000'000LL, ds);
  ASSERT_EQ(engine.getTopicStorage(src)->retentionFloor(), 15'000'000'000LL);

  // Both nodes fell behind (watermark 9s < first-retained 15s), forcing a full replay.
  ASSERT_TRUE(derived.scheduleAll().has_value());

  for (const PJ::NodeId node : {siso, mimo}) {
    const auto gaps = derived.gaps(node);
    ASSERT_EQ(gaps.size(), 1u) << "node " << node;
    EXPECT_EQ(gaps[0].from, 9'000'000'000LL) << "node " << node;
    EXPECT_EQ(gaps[0].to, 15'000'000'000LL) << "node " << node;

    // The replay must not resurrect the logically evicted rows 10..14s that
    // are still physically in chunk B: exactly rows 15..19s (5 rows) survive.
    const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
    ASSERT_EQ(rows.size(), 5u) << "node " << node;
    for (const auto& row : rows) {
      EXPECT_GE(row.first, 15'000'000'000LL) << "node " << node;
    }
    EXPECT_EQ(rows.front().first, 15'000'000'000LL) << "node " << node;
    EXPECT_EQ(rows.back().first, 19'000'000'000LL) << "node " << node;
  }
}

// Counts resets: the engine resets an op only to replay its node from scratch.
class ResetCountingSumMimoTransform : public SumMimoTransform {
 public:
  explicit ResetCountingSumMimoTransform(int& resets) : resets_(resets) {}

  void reset() override {
    ++resets_;
  }

 private:
  int& resets_;
};

constexpr PJ::Timestamp kOneSecond = 1'000'000'000LL;

// A MIMO node joins on exact timestamps, so its join watermark stays at the start of
// time while an input has no rows, or while the inputs never coincide. That is not
// retention eviction: no gap, and no replay of the node.
TEST(IncrementalEngineTest, MimoNodeWithAnInputThatNeverReceivesRowsNeverGaps) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  DataWriter writer = engine.createWriter();
  const auto live = *writer.registerScalarSeries(ds, "live", PJ::NumericType::kFloat64);
  const auto idle = *writer.registerScalarSeries(ds, "idle", PJ::NumericType::kFloat64);
  int resets = 0;
  const PJ::NodeId node = *derived.addMimoTransform(
      {live.topic_id, idle.topic_id}, {"sum"}, ds, std::make_unique<ResetCountingSumMimoTransform>(resets));

  for (int tick = 0; tick < 5; ++tick) {
    writer.appendScalar(live, tick * kOneSecond, 1.0);
    engine.commitChunks(writer.flushAll());
    notify(derived, {live.topic_id});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  }

  EXPECT_TRUE(derived.gaps(node).empty());
  EXPECT_EQ(resets, 0);
  EXPECT_TRUE(collectRows(engine, derived.outputTopics(node)[0]).empty());
}

TEST(IncrementalEngineTest, MimoNodeOverSparseInputsNeverGapsAndJoinsOnce) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  DataWriter writer = engine.createWriter();
  const auto first = *writer.registerScalarSeries(ds, "first", PJ::NumericType::kFloat64);
  const auto second = *writer.registerScalarSeries(ds, "second", PJ::NumericType::kFloat64);
  int resets = 0;
  const PJ::NodeId node = *derived.addMimoTransform(
      {first.topic_id, second.topic_id}, {"sum"}, ds, std::make_unique<ResetCountingSumMimoTransform>(resets));

  // The inputs interleave without ever sharing a timestamp, then meet once at 10 s.
  for (int tick = 0; tick < 5; ++tick) {
    writer.appendScalar(first, 2 * tick * kOneSecond, 1.0);
    writer.appendScalar(second, (2 * tick + 1) * kOneSecond, 2.0);
    engine.commitChunks(writer.flushAll());
    notify(derived, {first.topic_id, second.topic_id});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  }
  writer.appendScalar(first, 10 * kOneSecond, 1.0);
  writer.appendScalar(second, 10 * kOneSecond, 2.0);
  engine.commitChunks(writer.flushAll());
  notify(derived, {first.topic_id, second.topic_id});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_TRUE(derived.gaps(node).empty());
  EXPECT_EQ(resets, 0);
  const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0].first, 10 * kOneSecond);
  EXPECT_DOUBLE_EQ(rows[0].second, 3.0);
}

// Null cells are no samples, so a column that has only ever held nulls leaves the
// node's feed watermark at the start of time while its chunks are all consumed.
TEST(IncrementalEngineTest, SisoNodeOverAnAllNullColumnNeverGaps) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  DataWriter writer = engine.createWriter();
  const auto series = *writer.registerScalarSeries(ds, "sparse", PJ::NumericType::kFloat64);
  std::vector<std::string> reset_trace;
  const PJ::NodeId node = *derived.addSisoTransform(
      series.topic_id, "id", ds, std::make_unique<ResetTracingIdentityTransform>("id", reset_trace));

  for (int tick = 0; tick < 5; ++tick) {
    ASSERT_TRUE(writer.beginRow(series.topic_id, tick * kOneSecond).has_value());  // column left null
    ASSERT_TRUE(writer.finishRow(series.topic_id).has_value());
    engine.commitChunks(writer.flushAll());
    notify(derived, {series.topic_id});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  }
  writer.appendScalar(series, 5 * kOneSecond, 7.0);
  engine.commitChunks(writer.flushAll());
  notify(derived, {series.topic_id});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_TRUE(derived.gaps(node).empty());
  EXPECT_TRUE(reset_trace.empty());
  const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0].first, 5 * kOneSecond);
}

// Retention that only drops chunks the node already consumed loses it nothing, even
// while a newer chunk is waiting: the node keeps its output and continues in place.
TEST(IncrementalEngineTest, EvictingOnlyChunksTheNodeConsumedIsNoGap) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);  // chunk A: 0..9 s
  std::vector<std::string> reset_trace;
  const PJ::NodeId node =
      *derived.addSisoTransform(src, "id", ds, std::make_unique<ResetTracingIdentityTransform>("id", reset_trace));
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  appendLinearRows(engine, src, 1.0, 10, 10);  // chunk B: 10..19 s, not yet consumed
  notify(derived, {src});
  engine.enforceRetention(9 * kOneSecond, ds);  // keep_min 10 s: A is gone, B is whole
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_TRUE(derived.gaps(node).empty());
  EXPECT_TRUE(reset_trace.empty());
  EXPECT_EQ(collectRows(engine, derived.outputTopics(node)[0]).size(), 20u);
}

// Input evicted down to nothing before the node ran is still a gap, and a single one:
// the node has accounted for the eviction once it has replayed what is retained.
TEST(IncrementalEngineTest, InputEvictedEntirelyBeforeTheNodeRanRecordsOneGap) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);  // chunk A: 0..9 s
  const PJ::NodeId node = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  appendLinearRows(engine, src, 1.0, 10, 10);  // chunk B: 10..19 s, never consumed
  engine.evictTopicHistory(src);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  const auto gaps = derived.gaps(node);
  ASSERT_EQ(gaps.size(), 1u);
  EXPECT_EQ(gaps[0].from, 9 * kOneSecond);
  EXPECT_EQ(gaps[0].to, 19 * kOneSecond + 1);  // nothing is retained: the gap runs to the retention floor

  appendLinearRows(engine, src, 1.0, 5, 20);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(derived.gaps(node).size(), 1u);
  EXPECT_EQ(collectRows(engine, derived.outputTopics(node)[0]).size(), 5u);
}

// A latched-failure MIMO sum that also counts the replays the engine gives it.
class ResetCountingLatchedFailureSumMimoTransform : public LatchedFailureSumMimoTransform {
 public:
  explicit ResetCountingLatchedFailureSumMimoTransform(int& resets) : resets_(resets) {}

  void reset() override {
    ++resets_;
  }

 private:
  int& resets_;
};

// A failed node consumes nothing, so input that keeps arriving while retention passes
// its frozen watermark is not "input it never saw": a gap would replay a node that
// fails again, on every tick.
TEST(IncrementalEngineTest, StickyFailedMimoNodeNeverGapsAsRetentionPassesItsWatermark) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  DataWriter writer = engine.createWriter();
  const auto first = *writer.registerScalarSeries(ds, "first", PJ::NumericType::kFloat64);
  const auto second = *writer.registerScalarSeries(ds, "second", PJ::NumericType::kFloat64);
  int resets = 0;
  auto op = std::make_unique<ResetCountingLatchedFailureSumMimoTransform>(resets);
  ResetCountingLatchedFailureSumMimoTransform* failing = op.get();
  const PJ::NodeId node = *derived.addMimoTransform({first.topic_id, second.topic_id}, {"sum"}, ds, std::move(op));

  for (int tick = 0; tick < 9; ++tick) {
    writer.appendScalar(first, tick * kOneSecond, 1.0);
    writer.appendScalar(second, tick * kOneSecond, 2.0);
    engine.commitChunks(writer.flushAll());
    notify(derived, {first.topic_id, second.topic_id});
    if (tick == 1) {
      failing->fail();
    }
    const bool scheduled = derived.scheduleAll().has_value();
    EXPECT_EQ(scheduled, tick < 1) << "tick " << tick;
    engine.enforceRetention(kOneSecond, ds);
  }

  EXPECT_TRUE(derived.gaps(node).empty());
  EXPECT_EQ(resets, 0);
  EXPECT_FALSE(derived.nodeError(node).empty());
}

// The values of a running sum over the consecutive integers [first_value, last_value].
static std::vector<double> runningSums(int first_value, int last_value) {
  std::vector<double> sums;
  double total = 0.0;
  for (int value = first_value; value <= last_value; ++value) {
    total += value;
    sums.push_back(total);
  }
  return sums;
}

// One time-sliced step with no time to spend: feeds 15 rows (the clock is read at the
// 16th) and leaves the node deferred inside whatever chunk it reached.
static void stepOnce(IncrementalEngine& derived, PJ::NodeId node) {
  const auto done = derived.materializeStep(node, std::chrono::nanoseconds{0});
  ASSERT_TRUE(done.has_value()) << done.error();
  ASSERT_FALSE(*done);
}

// A node that fed only part of its first chunk has completed no chunk (watermark 0).
// When retention drops that chunk, the rows it had not fed are lost: a gap, and the
// accumulator must not carry on across the hole.
TEST(IncrementalEngineTimeSliceTest, ResumeChunkDroppedBeforeItWasFinishedRecordsTheGapAndRestartsTheAccumulator) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 40);  // one chunk: 0..39 s
  const auto node = derived.addSisoTransform(src, "sum", ds, std::make_unique<SlowRunningSumTransform>());
  ASSERT_TRUE(node.has_value());
  stepOnce(derived, *node);  // fed 0..14 s

  appendLinearRows(engine, src, 1.0, 10, 40);  // 40..49 s
  notify(derived, {src});
  engine.enforceRetention(9 * kOneSecond, ds);  // keep_min 40 s: the chunk the step stopped inside is gone
  materializeFully(derived, *node, std::chrono::milliseconds{100});

  const auto gaps = derived.gaps(*node);
  ASSERT_EQ(gaps.size(), 1u);
  EXPECT_EQ(gaps[0].from, 14 * kOneSecond);
  EXPECT_EQ(gaps[0].to, 40 * kOneSecond);
  EXPECT_EQ(collectValues(engine, derived.outputTopics(*node)[0]), runningSums(40, 49));
}

// The floor cutting into the rows the node has not fed yet loses them just the same,
// though their chunk stays.
TEST(IncrementalEngineTimeSliceTest, FloorCuttingTheUnfedRowsOfTheResumeChunkRecordsTheGap) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 40);  // one chunk: 0..39 s
  const auto node = derived.addSisoTransform(src, "sum", ds, std::make_unique<SlowRunningSumTransform>());
  ASSERT_TRUE(node.has_value());
  stepOnce(derived, *node);  // fed 0..14 s

  appendLinearRows(engine, src, 1.0, 10, 40);  // 40..49 s
  notify(derived, {src});
  engine.enforceRetention(29 * kOneSecond, ds);  // floor 20 s: rows 15..19 s of the resume chunk are hidden
  materializeFully(derived, *node, std::chrono::milliseconds{100});

  const auto gaps = derived.gaps(*node);
  ASSERT_EQ(gaps.size(), 1u);
  EXPECT_EQ(gaps[0].from, 14 * kOneSecond);
  EXPECT_EQ(gaps[0].to, 20 * kOneSecond);
  EXPECT_EQ(collectValues(engine, derived.outputTopics(*node)[0]), runningSums(20, 49));
}

// The floor cutting only the rows the node has already fed loses it nothing: it
// carries on from where it stopped, accumulator intact.
TEST(IncrementalEngineTimeSliceTest, FloorCuttingOnlyTheFedPrefixOfTheResumeChunkIsNoGap) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);  // chunk A: 0..9 s
  appendLinearRows(engine, src, 1.0, 10, 10);                    // chunk B: 10..19 s
  const auto node = derived.addSisoTransform(src, "sum", ds, std::make_unique<SlowRunningSumTransform>());
  ASSERT_TRUE(node.has_value());
  stepOnce(derived, *node);  // fed A and 10..14 s of B

  appendLinearRows(engine, src, 1.0, 10, 20);  // chunk C: 20..29 s
  notify(derived, {src});
  engine.enforceRetention(17 * kOneSecond, ds);  // floor 12 s: A is gone, B's fed prefix is hidden
  ASSERT_EQ(engine.getTopicStorage(src)->retentionFloor(), 12 * kOneSecond);
  materializeFully(derived, *node, std::chrono::milliseconds{100});

  EXPECT_TRUE(derived.gaps(*node).empty());
  EXPECT_EQ(collectValues(engine, derived.outputTopics(*node)[0]), runningSums(0, 29));
}

// The staging engine a paused stream writes into: the primary's dataset and topic
// name, with chunks of its own.
struct PauseTail {
  explicit PauseTail(PJ::DatasetId dataset_id) : dataset(dataset_id) {
    EXPECT_TRUE(engine.createDataset(PJ::DatasetDescriptor{.source_name = "test", .time_domain_id = 0}, dataset_id)
                    .has_value());
    handle = *writer.registerScalarSeries(dataset_id, "src", PJ::NumericType::kFloat64);
  }

  /// Commits rows [first_row, first_row + rows) at one second apart as one chunk.
  void append(int first_row, int rows) {
    for (int row = first_row; row < first_row + rows; ++row) {
      writer.appendScalar(handle, row * kOneSecond, static_cast<double>(row));
    }
    engine.commitChunks(writer.flushAll());
  }

  PJ::DatasetId dataset;
  DataEngine engine;
  DataWriter writer{engine.createWriter()};
  PJ::ScalarSeriesHandle handle{};
};

// A pause longer than the window ends with the tail buffer trimmed: the rows it lost
// are rows the node never saw, so resuming is the "fell behind retention" case, not a
// seamless continuation across the hole.
TEST(IncrementalEngineTest, ResumeAfterAPauseLongerThanTheWindowRecordsOneGapAndReplaysTheRetainedRows) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);  // 0..9 s, consumed before the pause
  const PJ::NodeId node = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  PauseTail tail(ds);
  tail.append(10, 10);
  tail.append(20, 10);
  tail.engine.enforceRetention(9 * kOneSecond, ds);  // keep_min 20 s: 10..19 s were never fed
  ASSERT_TRUE(tail.engine.flushTo(engine).has_value());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  const auto gaps = derived.gaps(node);
  ASSERT_EQ(gaps.size(), 1u);
  EXPECT_EQ(gaps[0].from, 9 * kOneSecond);
  EXPECT_EQ(gaps[0].to, 20 * kOneSecond);
  const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(rows.size(), 10u);
  EXPECT_EQ(rows.front().first, 20 * kOneSecond);
  EXPECT_EQ(rows.back().first, 29 * kOneSecond);
}

// A chunk the tail's floor cuts into stays physically whole; its sub-floor rows must
// stay hidden once it is merged into the primary.
TEST(IncrementalEngineTest, ResumeKeepsTheTailFloorSoSubFloorRowsStayHidden) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);  // 0..9 s

  PauseTail tail(ds);
  tail.append(10, 10);
  tail.append(20, 10);
  tail.engine.enforceRetention(14 * kOneSecond, ds);  // floor 15 s: the 10..19 s chunk is cut, not dropped
  ASSERT_TRUE(tail.engine.flushTo(engine).has_value());

  const TopicStorage* storage = engine.getTopicStorage(src);
  EXPECT_EQ(storage->retentionFloor(), 15 * kOneSecond);
  EXPECT_EQ(storage->timeMin(), 15 * kOneSecond);
  const PJ::NodeId node = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
  ASSERT_EQ(rows.size(), 15u);
  EXPECT_EQ(rows.front().first, 15 * kOneSecond);
}

// Retention that only ever cuts into the front chunk the node already consumed is the
// steady state of a stream that keeps up, tick after tick: no gap, no replay.
TEST(IncrementalEngineTest, SteadyStreamingThroughAConsumedStraddledFrontChunkNeverGaps) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);
  std::vector<std::string> siso_resets;
  int mimo_resets = 0;
  const PJ::NodeId siso =
      *derived.addSisoTransform(src, "id", ds, std::make_unique<ResetTracingIdentityTransform>("id", siso_resets));
  const PJ::NodeId mimo =
      *derived.addMimoTransform({src, src}, {"sum"}, ds, std::make_unique<ResetCountingSumMimoTransform>(mimo_resets));
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  for (int tick = 1; tick <= 30; ++tick) {
    appendLinearRows(engine, src, 1.0, 10, 10 * tick);
    notify(derived, {src});
    ASSERT_TRUE(derived.scheduleAll().has_value());
    engine.enforceRetention(25 * kOneSecond, ds);  // the cutoff lands inside a chunk, every tick
  }

  for (const PJ::NodeId node : {siso, mimo}) {
    EXPECT_TRUE(derived.gaps(node).empty()) << "node " << node;
    const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
    ASSERT_FALSE(rows.empty()) << "node " << node;
    EXPECT_EQ(rows.back().first, 309 * kOneSecond) << "node " << node;  // kept up with the newest row
  }
  EXPECT_TRUE(siso_resets.empty());
  EXPECT_EQ(mimo_resets, 0);
}

// The gap list is a diagnostic trail: the newest 16, oldest dropped.
TEST(IncrementalEngineTest, OnlyTheSixteenNewestGapsAreKept) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 10);  // 0..9 s
  const PJ::NodeId node = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  for (int round = 1; round <= 17; ++round) {
    appendLinearRows(engine, src, 1.0, 5, 10 * round);      // never fed: retention drops it
    appendLinearRows(engine, src, 1.0, 5, 10 * round + 5);  // the retained tail
    notify(derived, {src});
    engine.enforceRetention(4 * kOneSecond, ds);
    ASSERT_TRUE(derived.scheduleAll().has_value());
  }

  const auto gaps = derived.gaps(node);
  ASSERT_EQ(gaps.size(), 16u);
  EXPECT_EQ(gaps.front().from, 19 * kOneSecond);  // round 2: round 1's gap was dropped
  EXPECT_EQ(gaps.front().to, 25 * kOneSecond);
  EXPECT_EQ(gaps.back().from, 169 * kOneSecond);  // round 17
  EXPECT_EQ(gaps.back().to, 175 * kOneSecond);
}

// The engine asks an op whether it failed once or more on every run of its node, so the
// number of failed() calls grows exactly when the node runs.
class RunCountingIdentityTransform : public IdentityTransform {
 public:
  explicit RunCountingIdentityTransform(int& failed_queries) : failed_queries_(failed_queries) {}

  [[nodiscard]] bool failed() const override {
    ++failed_queries_;
    return false;
  }

 private:
  int& failed_queries_;
};

class RunCountingSumMimoTransform : public SumMimoTransform {
 public:
  explicit RunCountingSumMimoTransform(int& failed_queries) : failed_queries_(failed_queries) {}

  [[nodiscard]] bool failed() const override {
    ++failed_queries_;
    return false;
  }

 private:
  int& failed_queries_;
};

// A streaming tick announces every topic although only some received rows. A node whose
// inputs hold no chunk beyond its watermark must cost nothing, however many chunks the
// inputs retain; one new row brings it, and the node chained behind it, back.
TEST(IncrementalEngineTest, NodesWithNothingNewAreNotRunByAnIdlePass) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  for (int chunk = 1; chunk < 60; ++chunk) {
    appendLinearRows(engine, src, 1.0, 5, 5 * chunk);
  }
  int siso_queries = 0;
  int chained_queries = 0;
  int mimo_queries = 0;
  const PJ::NodeId siso =
      *derived.addSisoTransform(src, "siso", ds, std::make_unique<RunCountingIdentityTransform>(siso_queries));
  const PJ::TopicId siso_out = derived.outputTopics(siso)[0];
  const PJ::NodeId chained = *derived.addSisoTransform(
      siso_out, "chained", ds, std::make_unique<RunCountingIdentityTransform>(chained_queries));
  const PJ::NodeId mimo =
      *derived.addMimoTransform({src, src}, {"sum"}, ds, std::make_unique<RunCountingSumMimoTransform>(mimo_queries));
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectRows(engine, derived.outputTopics(chained)[0]).size(), 300u);
  ASSERT_GT(siso_queries, 0);
  ASSERT_GT(chained_queries, 0);
  ASSERT_GT(mimo_queries, 0);
  const int siso_before = siso_queries;
  const int chained_before = chained_queries;
  const int mimo_before = mimo_queries;

  for (int tick = 0; tick < 10; ++tick) {
    notify(derived, {src, siso_out});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  }
  EXPECT_EQ(siso_queries, siso_before);
  EXPECT_EQ(chained_queries, chained_before);
  EXPECT_EQ(mimo_queries, mimo_before);

  appendLinearRows(engine, src, 1.0, 5, 300);
  notify(derived, {src, siso_out});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_GT(siso_queries, siso_before);
  EXPECT_GT(chained_queries, chained_before);
  EXPECT_GT(mimo_queries, mimo_before);
  EXPECT_EQ(collectRows(engine, derived.outputTopics(chained)[0]).size(), 305u);
  EXPECT_EQ(collectRows(engine, derived.outputTopics(mimo)[0]).size(), 305u);
}

// The node did nothing for a while; a row behind its watermark is still late input and
// still replays it in time order.
TEST(IncrementalEngineTest, LateWriteIntoAnIdleNodeStillReplaysIt) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 2.0, 5);
  std::vector<std::string> siso_resets;
  int mimo_resets = 0;
  const PJ::NodeId siso =
      *derived.addSisoTransform(src, "deriv", ds, std::make_unique<ResetTracingIdentityTransform>("id", siso_resets));
  const PJ::NodeId mimo =
      *derived.addMimoTransform({src, src}, {"sum"}, ds, std::make_unique<ResetCountingSumMimoTransform>(mimo_resets));
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  for (int tick = 0; tick < 5; ++tick) {
    notify(derived, {src});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  }
  ASSERT_TRUE(siso_resets.empty());
  ASSERT_EQ(mimo_resets, 0);

  appendRow(engine, src, 2'500'000'000LL, 100.0);  // behind both watermarks
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_EQ(siso_resets.size(), 1u);
  EXPECT_EQ(mimo_resets, 1);
  for (const PJ::NodeId node : {siso, mimo}) {
    const auto rows = collectRows(engine, derived.outputTopics(node)[0]);
    ASSERT_EQ(rows.size(), 6u) << "node " << node;
    EXPECT_EQ(rows[3].first, 2'500'000'000LL) << "node " << node;
  }
}

// A reloaded input is emptied and written again. Chunk ids come from one process-wide
// counter, so the refill sits above the node's watermark and cannot be mistaken for
// data it consumed.
TEST(IncrementalEngineTest, ClearedAndRefilledInputIsRecomputed) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  const PJ::NodeId siso = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  const PJ::NodeId mimo = *derived.addMimoTransform({src, src}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  for (int tick = 0; tick < 3; ++tick) {
    notify(derived, {src});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  }

  engine.clearDatasetChunks(ds);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());  // nothing to read: the outputs stay as they were
  appendLinearRows(engine, src, 3.0, 3, 0);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_EQ(collectValues(engine, derived.outputTopics(siso)[0]), (std::vector<double>{0.0, 3.0, 6.0}));
  EXPECT_EQ(collectValues(engine, derived.outputTopics(mimo)[0]), (std::vector<double>{0.0, 6.0, 12.0}));
}

// A chunk is sealed when it fills but reaches its topic only when its writer flushes, so
// a chunk of one input can be committed after a newer-numbered chunk of another input.
// The join must still see it.
TEST(IncrementalEngineTest, MimoNodeSeesAChunkCommittedAfterAnotherInputsNewerChunk) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  DataWriter writer_first = engine.createWriter();
  DataWriter writer_second = engine.createWriter();
  const auto first = *writer_first.registerScalarSeries(ds, "first", PJ::NumericType::kFloat64);
  const auto second = *writer_second.registerScalarSeries(ds, "second", PJ::NumericType::kFloat64);
  const PJ::NodeId node =
      *derived.addMimoTransform({first.topic_id, second.topic_id}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  for (int row = 0; row < 5; ++row) {
    writer_first.appendScalar(first, row * kOneSecond, 1.0);
    writer_second.appendScalar(second, row * kOneSecond, 2.0);
  }
  auto first_chunks = writer_first.flushAll();  // sealed first, so numbered lower, but not committed yet
  engine.commitChunks(writer_second.flushAll());
  notify(derived, {second.topic_id});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_TRUE(collectRows(engine, derived.outputTopics(node)[0]).empty());

  engine.commitChunks(std::move(first_chunks));
  notify(derived, {first.topic_id});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_EQ(collectValues(engine, derived.outputTopics(node)[0]), (std::vector<double>(5, 3.0)));
}

// A failed node keeps answering with its error on an idle pass, as it always did.
TEST(IncrementalEngineTest, StickyFailedNodeStillReportsItsErrorOnAnIdlePass) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeLinearTopic(engine, ds, 1.0, 5);
  const PJ::NodeId siso = *derived.addSisoTransform(src, "fails", ds, std::make_unique<FailAfterNTransform>(2));
  notify(derived, {src});
  ASSERT_FALSE(derived.scheduleAll().has_value());
  ASSERT_EQ(derived.nodeError(siso), "FailAfterNTransform: boom");

  notify(derived, {src});
  EXPECT_FALSE(derived.scheduleAll().has_value());
  EXPECT_EQ(derived.nodeError(siso), "FailAfterNTransform: boom");
}

// ---------------------------------------------------------------------------
// Input committed unsealed: a topic's last chunk gains rows under its id
// ---------------------------------------------------------------------------

// As appendLinearRows(), committed as a source does: the rows extend the topic's last chunk.
static void appendLinearRowsGrowing(
    DataEngine& engine, PJ::TopicId topic, double slope, int n, int start_i, PJ::Timestamp step_ns = 1'000'000'000LL) {
  DataWriter writer = engine.createWriter();
  for (int i = start_i; i < start_i + n; ++i) {
    const PJ::Timestamp ts = static_cast<PJ::Timestamp>(i) * step_ns;
    ASSERT_TRUE(writer.beginRow(topic, ts).has_value());
    writer.set(topic, 0, slope * (static_cast<double>(i) * static_cast<double>(step_ns) * 1e-9));
    ASSERT_TRUE(writer.finishRow(topic).has_value());
  }
  (void)writer.commitRows();
}

static PJ::TopicId makeEmptyTopic(DataEngine& engine, PJ::DatasetId dataset, const std::string& name) {
  DataWriter writer = engine.createWriter();
  return writer.registerScalarSeries(dataset, name, PJ::NumericType::kFloat64)->topic_id;
}

TEST(IncrementalEngineGrowingChunkTest, SisoFeedsEachRowAChunkGainsOnce) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyTopic(engine, ds, "src");
  const PJ::NodeId node = *derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];

  // One row a commit, as a slow topic of a stream: the source stays one chunk.
  constexpr int kRows = 40;
  for (int i = 0; i < kRows; ++i) {
    appendLinearRowsGrowing(engine, src, 2.0, 1, i);
    notify(derived, {src});
    ASSERT_TRUE(derived.scheduleAll().has_value());
    ASSERT_EQ(collectValues(engine, out).size(), static_cast<std::size_t>(i)) << "after row " << i;
  }
  ASSERT_EQ(engine.getTopicStorage(src)->sealedChunks().size(), 1U);

  const auto rows = collectRows(engine, out);
  ASSERT_EQ(rows.size(), static_cast<std::size_t>(kRows - 1));
  for (std::size_t i = 0; i < rows.size(); ++i) {
    EXPECT_EQ(rows[i].first, static_cast<PJ::Timestamp>(i + 1) * 1'000'000'000LL);
    EXPECT_NEAR(rows[i].second, 2.0, 1e-6);
  }
  // The output is committed the same way, so it is one chunk too.
  EXPECT_EQ(engine.getTopicStorage(out)->sealedChunks().size(), 1U);
}

TEST(IncrementalEngineGrowingChunkTest, AnIdleNodeRunsWhenItsInputChunkGainsRows) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyTopic(engine, ds, "src");
  const PJ::NodeId node = *derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];

  appendLinearRowsGrowing(engine, src, 1.0, 5, 0);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectValues(engine, out).size(), 4U);

  // No new chunk id: only the rows of the chunk the node already read.
  appendLinearRowsGrowing(engine, src, 1.0, 3, 5);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectValues(engine, out).size(), 7U);

  // And nothing more when nothing was added.
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectValues(engine, out).size(), 7U);
}

TEST(IncrementalEngineGrowingChunkTest, ChainedNodesFollowAGrowingOutput) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyTopic(engine, ds, "src");
  const PJ::NodeId first = *derived.addSisoTransform(src, "d1", ds, std::make_unique<DerivativeTransform>());
  const PJ::NodeId second =
      *derived.addSisoTransform(derived.outputTopics(first)[0], "d2", ds, std::make_unique<DerivativeTransform>());

  for (int i = 0; i < 30; ++i) {
    appendLinearRowsGrowing(engine, src, 3.0, 1, i);
    notify(derived, {src});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  }
  // The second derivative of a line: 28 zeros, each once.
  const auto values = collectValues(engine, derived.outputTopics(second)[0]);
  ASSERT_EQ(values.size(), 28U);
  for (const double v : values) {
    EXPECT_NEAR(v, 0.0, 1e-6);
  }
}

TEST(IncrementalEngineGrowingChunkTest, MimoJoinsTheRowsItsInputChunksGain) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId a = makeEmptyTopic(engine, ds, "a");
  const PJ::TopicId b = makeEmptyTopic(engine, ds, "b");
  const PJ::NodeId node = *derived.addMimoTransform({a, b}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];

  for (int i = 0; i < 20; ++i) {
    // The inputs advance in separate commits: a row joins only once both hold its timestamp.
    appendLinearRowsGrowing(engine, a, 1.0, 1, i);
    notify(derived, {a});
    ASSERT_TRUE(derived.scheduleAll().has_value());
    ASSERT_EQ(collectValues(engine, out).size(), static_cast<std::size_t>(i));
    appendLinearRowsGrowing(engine, b, 2.0, 1, i);
    notify(derived, {b});
    ASSERT_TRUE(derived.scheduleAll().has_value());
    ASSERT_EQ(collectValues(engine, out).size(), static_cast<std::size_t>(i + 1));
  }
  const auto rows = collectRows(engine, out);
  ASSERT_EQ(rows.size(), 20U);
  for (std::size_t i = 0; i < rows.size(); ++i) {
    EXPECT_EQ(rows[i].first, static_cast<PJ::Timestamp>(i) * 1'000'000'000LL);
    EXPECT_NEAR(rows[i].second, 3.0 * static_cast<double>(i), 1e-6);
  }
}

TEST(IncrementalEngineGrowingChunkTest, ALateRowReplaysTheNode) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyTopic(engine, ds, "src");
  const PJ::NodeId node = *derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];

  // Rows 0, 2, 4 seconds, then the one at 3 seconds arrives.
  for (const int i : {0, 2, 4}) {
    appendLinearRowsGrowing(engine, src, 1.0, 1, i);
    notify(derived, {src});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  }
  ASSERT_EQ(collectValues(engine, out).size(), 2U);
  appendLinearRowsGrowing(engine, src, 1.0, 1, 3);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  // As if the rows had come in order: one derivative per row after the first, each 1.0.
  const auto rows = collectRows(engine, out);
  ASSERT_EQ(rows.size(), 3U);
  EXPECT_EQ(rows[0].first, 2'000'000'000LL);
  EXPECT_EQ(rows[1].first, 3'000'000'000LL);
  EXPECT_EQ(rows[2].first, 4'000'000'000LL);
  for (const auto& row : rows) {
    EXPECT_NEAR(row.second, 1.0, 1e-6);
  }

  // The late row's chunk is the last now; rows after it extend that chunk and are fed once.
  appendLinearRowsGrowing(engine, src, 1.0, 1, 5);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectValues(engine, out).size(), 4U);
}

// Topic "xy" with float64 x, y and no row.
static PJ::TopicId makeEmptyXyTopic(DataEngine& engine, PJ::DatasetId ds) {
  DataWriter writer = engine.createWriter();
  const PJ::SchemaId schema_id = *writer.registerSchema(
      "xy",
      makeStruct("xy", {makePrimitive("x", PrimitiveType::kFloat64), makePrimitive("y", PrimitiveType::kFloat64)}));
  TopicDescriptor td;
  td.name = "xy_topic";
  td.schema_id = schema_id;
  td.dataset_id = ds;
  return *writer.registerTopic(ds, td);
}

// A topic of two publishers, each stamping its own rows: x at 100, y at 110, then x at 105. The late row is merged
// into the chunk, which takes a new id; the node on x has fed that chunk's first row and nothing after it, so the
// chunk starts exactly at the node's watermark. Read from its first row it would feed x at 100 again.
TEST(IncrementalEngineGrowingChunkTest, AChunkMergedWithALateRowDoesNotRepeatTheRowsTheNodeFed) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyXyTopic(engine, ds);
  const PJ::NodeId node = *derived.addSisoTransform(src, "x_id", ds, std::make_unique<IdentityTransform>(), 0);
  const PJ::TopicId out = derived.outputTopics(node)[0];
  DataWriter writer = engine.createWriter();
  const auto commit_cell = [&](PJ::Timestamp ts, std::size_t column, double value) {
    ASSERT_TRUE(writer.beginRow(src, ts).has_value());
    writer.set(src, column, value);
    ASSERT_TRUE(writer.finishRow(src).has_value());
    (void)writer.commitRows();
    notify(derived, {src});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  };

  commit_cell(100, 0, 1.0);
  commit_cell(110, 1, 7.0);
  const auto& chunks = engine.getTopicStorage(src)->sealedChunks();
  ASSERT_EQ(chunks.size(), 1U);
  const PJ::ChunkId before = chunks.back().id;

  commit_cell(105, 0, 2.0);
  ASSERT_EQ(chunks.size(), 1U);
  ASSERT_NE(chunks.back().id, before) << "the late row is merged in, under a new id";
  const std::vector<std::pair<PJ::Timestamp, double>> expected = {{100, 1.0}, {105, 2.0}};
  EXPECT_EQ(collectRows(engine, out), expected);

  // A second late row, into the chunk that already replaced one.
  commit_cell(102, 0, 1.5);
  const std::vector<std::pair<PJ::Timestamp, double>> after_second = {{100, 1.0}, {102, 1.5}, {105, 2.0}};
  EXPECT_EQ(collectRows(engine, out), after_second);
}

// The same for a node a time-sliced step left inside the chunk: the rows it fed so far all carry the chunk's first
// timestamp.
TEST(IncrementalEngineGrowingChunkTest, AChunkMergedWhileAStepWasInsideItDoesNotRepeatTheRowsTheNodeFed) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyXyTopic(engine, ds);
  DataWriter writer = engine.createWriter();
  const auto add_row = [&](PJ::Timestamp ts, double x) {
    ASSERT_TRUE(writer.beginRow(src, ts).has_value());
    writer.set(src, 0, x);
    ASSERT_TRUE(writer.finishRow(src).has_value());
  };
  constexpr int kSameStamp = 600;  // more rows than a step feeds between two looks at its deadline
  for (int i = 0; i < kSameStamp; ++i) {
    add_row(100, static_cast<double>(i));
  }
  add_row(200, 1000.0);
  (void)writer.commitRows();
  const PJ::NodeId node = *derived.addSisoTransform(src, "x_id", ds, std::make_unique<IdentityTransform>(), 0);
  const PJ::TopicId out = derived.outputTopics(node)[0];

  // A step too short to finish: it stops inside the chunk, among the rows stamped 100.
  const auto done = derived.materializeStep(node, std::chrono::nanoseconds(1));
  ASSERT_TRUE(done.has_value()) << done.error();
  ASSERT_FALSE(*done);
  const std::size_t fed = collectRows(engine, out).size();
  ASSERT_GT(fed, 0U);
  ASSERT_LT(fed, static_cast<std::size_t>(kSameStamp));

  const PJ::ChunkId before = engine.getTopicStorage(src)->sealedChunks().back().id;
  add_row(150, 500.0);  // late: merged into the chunk, which takes a new id
  (void)writer.commitRows();
  ASSERT_NE(engine.getTopicStorage(src)->sealedChunks().back().id, before);
  notify(derived, {src});
  const auto finished = derived.materializeStep(node, std::chrono::seconds(30));
  ASSERT_TRUE(finished.has_value()) << finished.error();
  ASSERT_TRUE(*finished);

  const auto rows = collectRows(engine, out);
  ASSERT_EQ(rows.size(), static_cast<std::size_t>(kSameStamp + 2));
  for (int i = 0; i < kSameStamp; ++i) {
    ASSERT_EQ(rows[static_cast<std::size_t>(i)], std::make_pair(PJ::Timestamp{100}, static_cast<double>(i)));
  }
  EXPECT_EQ(rows[kSameStamp], std::make_pair(PJ::Timestamp{150}, 500.0));
  EXPECT_EQ(rows[kSameStamp + 1], std::make_pair(PJ::Timestamp{200}, 1000.0));
}

// A chunk that took a new id long ago is like any other to a node that meets it under that id: a step that stops
// inside it resumes there, and does not start over.
TEST(IncrementalEngineGrowingChunkTest, AStepInsideAChunkThatWasMergedEarlierResumesWhereItStopped) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyXyTopic(engine, ds);
  DataWriter writer = engine.createWriter();
  const auto add_row = [&](PJ::Timestamp ts, double x) {
    ASSERT_TRUE(writer.beginRow(src, ts).has_value());
    writer.set(src, 0, x);
    ASSERT_TRUE(writer.finishRow(src).has_value());
  };
  constexpr int kRows = 400;
  for (int i = 0; i < kRows; ++i) {
    add_row(100 + 2 * i, static_cast<double>(i));
  }
  (void)writer.commitRows();
  add_row(101, 0.5);  // late: the chunk is merged under a new id before any node reads it
  (void)writer.commitRows();
  ASSERT_NE(engine.getTopicStorage(src)->sealedChunks().back().replaced_id, 0U);

  std::vector<std::string> resets;
  const PJ::NodeId node =
      *derived.addSisoTransform(src, "x_id", ds, std::make_unique<ResetTracingIdentityTransform>("x_id", resets), 0);
  const PJ::TopicId out = derived.outputTopics(node)[0];
  const std::size_t resets_at_start = resets.size();
  std::size_t steps = 0;
  for (; steps < 10'000; ++steps) {
    const auto done = derived.materializeStep(node, std::chrono::nanoseconds(1));
    ASSERT_TRUE(done.has_value()) << done.error();
    if (*done) {
      break;
    }
  }
  EXPECT_GT(steps, 5U) << "the replay stayed in slices";
  EXPECT_EQ(resets.size(), resets_at_start) << "and never started over";
  const auto rows = collectRows(engine, out);
  ASSERT_EQ(rows.size(), static_cast<std::size_t>(kRows + 1));
  EXPECT_EQ(rows[1], std::make_pair(PJ::Timestamp{101}, 0.5));
  EXPECT_EQ(rows.back(), std::make_pair(PJ::Timestamp{100 + 2 * (kRows - 1)}, static_cast<double>(kRows - 1)));
}

// A chunk that is new, and not one that replaced another, may start exactly at the node's last fed timestamp: its
// rows are fed after it, with no replay.
TEST(IncrementalEngineGrowingChunkTest, ANewChunkStartingAtTheWatermarkIsFedWithoutAReplay) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyXyTopic(engine, ds);
  std::vector<std::string> resets;
  const PJ::NodeId node =
      *derived.addSisoTransform(src, "x_id", ds, std::make_unique<ResetTracingIdentityTransform>("x_id", resets), 0);
  const PJ::TopicId out = derived.outputTopics(node)[0];
  DataWriter writer = engine.createWriter();
  const auto commit_sealed = [&](PJ::Timestamp ts, double x) {
    ASSERT_TRUE(writer.beginRow(src, ts).has_value());
    writer.set(src, 0, x);
    ASSERT_TRUE(writer.finishRow(src).has_value());
    engine.commitChunks(writer.flushAll());  // a chunk of its own
    notify(derived, {src});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  };
  commit_sealed(100, 1.0);
  const std::size_t resets_after_first = resets.size();
  commit_sealed(100, 2.0);

  ASSERT_EQ(engine.getTopicStorage(src)->sealedChunks().size(), 2U);
  EXPECT_EQ(resets.size(), resets_after_first);
  const std::vector<std::pair<PJ::Timestamp, double>> expected = {{100, 1.0}, {100, 2.0}};
  EXPECT_EQ(collectRows(engine, out), expected);
}

// A MIMO node gathers by timestamp, so a merged chunk gives it each row once too.
TEST(IncrementalEngineGrowingChunkTest, AChunkMergedWithALateRowIsJoinedOnceByAMimoNode) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId a = makeEmptyTopic(engine, ds, "a");
  const PJ::TopicId b = makeEmptyTopic(engine, ds, "b");
  const PJ::NodeId node = *derived.addMimoTransform({a, b}, {"sum"}, ds, std::make_unique<SumMimoTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];
  DataWriter writer = engine.createWriter();
  const auto commit_value = [&](PJ::TopicId topic, PJ::Timestamp ts, double value) {
    ASSERT_TRUE(writer.beginRow(topic, ts).has_value());
    writer.set(topic, 0, value);
    ASSERT_TRUE(writer.finishRow(topic).has_value());
    (void)writer.commitRows();
    notify(derived, {topic});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  };
  for (const PJ::Timestamp ts : {100, 110, 105}) {
    commit_value(b, ts, 10.0);
  }
  commit_value(a, 100, 1.0);
  commit_value(a, 110, 3.0);
  const PJ::ChunkId before = engine.getTopicStorage(a)->sealedChunks().back().id;
  commit_value(a, 105, 2.0);  // late: merged into a's chunk under a new id
  ASSERT_NE(engine.getTopicStorage(a)->sealedChunks().back().id, before);

  const std::vector<std::pair<PJ::Timestamp, double>> expected = {{100, 11.0}, {105, 12.0}, {110, 13.0}};
  EXPECT_EQ(collectRows(engine, out), expected);
}

TEST(IncrementalEngineGrowingChunkTest, RowsAChunkGainedAndRetentionHidBeforeTheNodeReadThemAreAGap) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyTopic(engine, ds, "src");
  const PJ::NodeId node = *derived.addSisoTransform(src, "id", ds, std::make_unique<IdentityTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];

  appendLinearRowsGrowing(engine, src, 1.0, 5, 0);  // 0..4 s
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectValues(engine, out).size(), 5U);

  // The same chunk gains 5..9 s, and retention hides everything before 8 s before the node runs.
  appendLinearRowsGrowing(engine, src, 1.0, 5, 5);
  ASSERT_EQ(engine.getTopicStorage(src)->sealedChunks().size(), 1U);
  notify(derived, {src});
  engine.enforceRetention(1'000'000'000LL, ds);  // newest 9 s - 1 s window

  ASSERT_TRUE(derived.scheduleAll().has_value());
  const auto gaps = derived.gaps(node);
  ASSERT_EQ(gaps.size(), 1U);
  EXPECT_EQ(gaps[0].from, 4'000'000'000LL);
  EXPECT_EQ(gaps[0].to, 8'000'000'000LL);
  const auto rows = collectRows(engine, out);
  ASSERT_EQ(rows.size(), 2U);
  EXPECT_EQ(rows.front().first, 8'000'000'000LL);
  EXPECT_EQ(rows.back().first, 9'000'000'000LL);

  // Retention reaching rows the node did read is no gap.
  appendLinearRowsGrowing(engine, src, 1.0, 1, 10);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  engine.enforceRetention(1'000'000'000LL, ds);
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(derived.gaps(node).size(), 1U);
}

TEST(IncrementalEngineGrowingChunkTest, ATimeSlicedReplayResumesInsideAChunkThatKeepsGrowing) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId src = makeEmptyTopic(engine, ds, "src");
  appendLinearRowsGrowing(engine, src, 1.0, 200, 0);
  const PJ::NodeId node = *derived.addSisoTransform(src, "deriv", ds, std::make_unique<DerivativeTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];

  // Steps too short to finish, with rows landing in the same chunk between them.
  int next = 200;
  for (int step = 0; step < 2000 && collectValues(engine, out).size() < static_cast<std::size_t>(next - 1); ++step) {
    ASSERT_TRUE(derived.materializeStep(node, std::chrono::microseconds(1)).has_value());
    if (next < 260) {
      appendLinearRowsGrowing(engine, src, 1.0, 1, next++);
      notify(derived, {src});
    }
  }
  notify(derived, {src});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  const auto rows = collectRows(engine, out);
  ASSERT_EQ(rows.size(), static_cast<std::size_t>(next - 1));
  for (std::size_t i = 0; i < rows.size(); ++i) {
    ASSERT_EQ(rows[i].first, static_cast<PJ::Timestamp>(i + 1) * 1'000'000'000LL) << "row " << i;
  }
}

// ---------------------------------------------------------------------------
// Hold join: one row per sample of the first input, the others at their newest sample at or before it
// ---------------------------------------------------------------------------

class HoldSumMimoTransform : public SumMimoTransform {
 public:
  JoinPolicy joinPolicy() const override {
    return JoinPolicy::kHold;
  }
};

using Rows = std::vector<std::pair<PJ::Timestamp, double>>;

static void appendRows(DataEngine& engine, PJ::TopicId topic, const Rows& rows) {
  DataWriter writer = engine.createWriter();
  for (const auto& [ts, value] : rows) {
    ASSERT_TRUE(writer.beginRow(topic, ts).has_value());
    writer.set(topic, 0, value);
    ASSERT_TRUE(writer.finishRow(topic).has_value());
  }
  engine.commitChunks(writer.flushAll());
}

static PJ::TopicId makeTopic(DataEngine& engine, PJ::DatasetId dataset, const std::string& name, const Rows& rows) {
  DataWriter writer = engine.createWriter();
  const auto handle = *writer.registerScalarSeries(dataset, name, PJ::NumericType::kFloat64);
  for (const auto& [ts, value] : rows) {
    writer.appendScalar(handle, ts, value);
  }
  engine.commitChunks(writer.flushAll());
  return handle.topic_id;
}

// `fast` has a sample every 10 units, `slow` two samples that fall between them.
struct HoldJoinFixture {
  DataEngine engine;
  IncrementalEngine derived{engine};
  PJ::DatasetId ds = makeDataset(engine);
  PJ::TopicId fast = makeTopic(engine, ds, "fast", {{0, 0.0}, {10, 1.0}, {20, 2.0}, {30, 3.0}, {40, 4.0}});
  PJ::TopicId slow = makeTopic(engine, ds, "slow", {{5, 100.0}, {25, 200.0}});
  PJ::NodeId node = 0;
  PJ::TopicId out = 0;

  void addNode() {
    auto added = derived.addMimoTransform({fast, slow}, {"sum"}, ds, std::make_unique<HoldSumMimoTransform>());
    ASSERT_TRUE(added.has_value()) << added.error();
    node = *added;
    out = derived.outputTopics(node)[0];
  }

  void run(std::initializer_list<PJ::TopicId> changed) {
    notify(derived, changed);
    auto status = derived.scheduleAll();
    ASSERT_TRUE(status.has_value()) << status.error();
  }

  Rows rows() {
    return collectRows(engine, out);
  }
};

TEST(MimoHoldJoinTest, EachRowReadsTheNewestSampleAtOrBeforeIt) {
  HoldJoinFixture f;
  f.addNode();
  f.run({f.fast, f.slow});
  // No row at 0: `slow` has no sample yet.
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 203.0}, {40, 204.0}}));
}

TEST(MimoHoldJoinTest, ASampleAtTheSameTimestampIsTheOneRead) {
  HoldJoinFixture f;
  appendRows(f.engine, f.slow, {{40, 300.0}});
  f.addNode();
  f.run({f.fast, f.slow});
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 203.0}, {40, 304.0}}));
}

TEST(MimoHoldJoinTest, LaterCommitsContinueFromTheHeldSample) {
  HoldJoinFixture f;
  f.addNode();
  f.run({f.fast, f.slow});
  appendRows(f.engine, f.fast, {{50, 5.0}});
  f.run({f.fast});  // nothing new on `slow`: its last sample is held
  appendRows(f.engine, f.slow, {{55, 300.0}});
  appendRows(f.engine, f.fast, {{60, 6.0}});
  f.run({f.fast, f.slow});
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 203.0}, {40, 204.0}, {50, 205.0}, {60, 306.0}}));
}

TEST(MimoHoldJoinTest, TheHeldSampleOutlivesItsChunk) {
  HoldJoinFixture f;
  f.addNode();
  f.run({f.fast, f.slow});
  f.engine.evictTopicHistory(f.slow);
  ASSERT_TRUE(collectRows(f.engine, f.slow).empty());
  appendRows(f.engine, f.fast, {{50, 5.0}});
  f.run({f.fast});
  EXPECT_EQ(f.rows().back(), (std::pair<PJ::Timestamp, double>{50, 205.0}));
  EXPECT_TRUE(f.derived.gaps(f.node).empty());
}

TEST(MimoHoldJoinTest, ASampleArrivingLateReplaysTheRowsAfterIt) {
  HoldJoinFixture f;
  f.addNode();
  f.run({f.fast, f.slow});
  appendRows(f.engine, f.slow, {{15, 150.0}});  // older than rows already written
  f.run({f.slow});
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 152.0}, {30, 203.0}, {40, 204.0}}));
}

TEST(MimoHoldJoinTest, AFirstInputSampleArrivingLateReplays) {
  HoldJoinFixture f;
  f.addNode();
  f.run({f.fast, f.slow});
  appendRows(f.engine, f.fast, {{35, 3.5}});
  f.run({f.fast});
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 203.0}, {35, 203.5}, {40, 204.0}}));
}

TEST(MimoHoldJoinTest, ALiveDatasetUsesTheNewestSampleUntilOneArrivesLateThenWaitsTwiceItsLag) {
  HoldJoinFixture f;
  f.derived.setDatasetLive(f.ds, true);
  f.addNode();
  f.run({f.fast, f.slow});
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 203.0}, {40, 204.0}}));

  // 28 lands 12 behind the newest row: the node replays, and from now on a row waits 24 behind `fast`'s newest sample
  // for `slow`, unless `slow` already has a sample at or after it.
  appendRows(f.engine, f.slow, {{28, 250.0}, {45, 300.0}});
  f.run({f.slow});
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 253.0}, {40, 254.0}}));

  appendRows(f.engine, f.fast, {{50, 5.0}, {60, 6.0}});
  f.run({f.fast});
  EXPECT_EQ(f.rows().size(), 4u) << "50 and 60 are past `slow`'s newest sample and within 24 of `fast`'s";

  appendRows(f.engine, f.fast, {{80, 8.0}});
  f.run({f.fast});
  EXPECT_EQ(f.rows().size(), 5u) << "50 is now 30 behind `fast`'s newest sample, 60 only 20";

  f.derived.setDatasetLive(f.ds, false);  // the stream ended: nothing more can arrive
  ASSERT_TRUE(f.derived.scheduleAll().has_value());
  EXPECT_EQ(
      f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 253.0}, {40, 254.0}, {50, 305.0}, {60, 306.0}, {80, 308.0}}));
}

// A live input published once (a latched topic): its sample is the newest for every later row, written at once.
TEST(MimoHoldJoinTest, AQuietLiveInputLetsRowsThroughAtOnce) {
  HoldJoinFixture f;
  f.derived.setDatasetLive(f.ds, true);
  f.addNode();
  f.run({f.fast, f.slow});
  appendRows(f.engine, f.fast, {{50, 5.0}, {60, 6.0}});
  f.run({f.fast});
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 203.0}, {40, 204.0}, {50, 205.0}, {60, 206.0}}));
}

// The first sample of a live input fills the rows that waited for it, however old its stamp: it says nothing about how
// late the input's samples arrive, so later rows do not wait.
TEST(MimoHoldJoinTest, AFirstSampleStampedBeforeTheWaitingRowsLeavesNoWait) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  derived.setDatasetLive(ds, true);
  const PJ::TopicId fast = makeTopic(engine, ds, "fast", {{0, 0.0}, {10, 1.0}, {20, 2.0}});
  const PJ::TopicId slow = makeTopic(engine, ds, "slow", {});
  const PJ::NodeId node =
      *derived.addMimoTransform({fast, slow}, {"sum"}, ds, std::make_unique<HoldSumMimoTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];
  notify(derived, {fast});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_TRUE(collectRows(engine, out).empty());

  appendRows(engine, slow, {{-100, 100.0}});
  notify(derived, {slow});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectRows(engine, out), (Rows{{0, 100.0}, {10, 101.0}, {20, 102.0}}));

  appendRows(engine, fast, {{30, 3.0}});
  notify(derived, {fast});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, out).back(), (std::pair<PJ::Timestamp, double>{30, 103.0}));
}

// A live input sends its held sample again with its old stamp (a latched topic on reconnect): the node replays, but no
// sample newer than the held one came late, so rows still go through at once.
TEST(MimoHoldJoinTest, ASampleSentAgainReplaysWithoutAddingAWait) {
  HoldJoinFixture f;
  f.derived.setDatasetLive(f.ds, true);
  f.addNode();
  f.run({f.fast, f.slow});
  appendRows(f.engine, f.slow, {{25, 200.0}});
  f.run({f.slow});
  appendRows(f.engine, f.fast, {{50, 5.0}});
  f.run({f.fast});
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 203.0}, {40, 204.0}, {50, 205.0}}));
}

TEST(MimoHoldJoinTest, ALiveDatasetWritesNothingUntilEveryOtherInputHasASample) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  derived.setDatasetLive(ds, true);
  const PJ::TopicId fast = makeTopic(engine, ds, "fast", {{0, 0.0}, {10, 1.0}});
  const PJ::TopicId slow = makeTopic(engine, ds, "slow", {});
  const PJ::NodeId node =
      *derived.addMimoTransform({fast, slow}, {"sum"}, ds, std::make_unique<HoldSumMimoTransform>());
  notify(derived, {fast});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_TRUE(collectRows(engine, derived.outputTopics(node)[0]).empty());

  appendRows(engine, slow, {{10, 100.0}});
  notify(derived, {slow});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, derived.outputTopics(node)[0]), (Rows{{10, 101.0}}));
}

TEST(MimoHoldJoinTest, AFullRecomputeGivesTheSameRows) {
  HoldJoinFixture f;
  f.addNode();
  f.run({f.fast, f.slow});
  const Rows incremental = f.rows();
  ASSERT_TRUE(f.derived.recomputeBatch(f.node).has_value());
  EXPECT_EQ(f.rows(), incremental);
}

// A caller that reads the output once (a preview) gets the rows held for a live input; the runs after it wait again.
TEST(MimoHoldJoinTest, ReleasedRowsAreWrittenOnceThenTheNodeWaitsAgain) {
  HoldJoinFixture f;
  f.derived.setDatasetLive(f.ds, true);
  f.addNode();
  f.run({f.fast, f.slow});
  EXPECT_FALSE(f.derived.releaseHeldRows(f.node)) << "nothing waits before a sample arrives late";
  appendRows(f.engine, f.slow, {{28, 250.0}, {45, 300.0}});  // 28 is 12 late: rows now wait 24
  f.run({f.slow});
  appendRows(f.engine, f.fast, {{50, 5.0}, {60, 6.0}});
  f.run({f.fast});
  ASSERT_EQ(f.rows().size(), 4u);

  ASSERT_TRUE(f.derived.releaseHeldRows(f.node));
  ASSERT_TRUE(f.derived.scheduleAll().has_value());
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {20, 102.0}, {30, 253.0}, {40, 254.0}, {50, 305.0}, {60, 306.0}}));
  EXPECT_FALSE(f.derived.releaseHeldRows(f.node)) << "nothing waits any more";

  appendRows(f.engine, f.fast, {{70, 7.0}});
  f.run({f.fast});
  EXPECT_EQ(f.rows().size(), 6u) << "70 waits again: past `slow`'s newest sample, within 24 of `fast`'s";
}

TEST(MimoHoldJoinTest, AFirstInputTimestampHeldTwiceGivesOneRowFromTheLastCommitted) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId fast = makeTopic(engine, ds, "fast", {{0, 0.0}, {10, 1.0}, {10, 1.5}, {20, 2.0}});
  const PJ::TopicId slow = makeTopic(engine, ds, "slow", {{5, 100.0}});
  const PJ::NodeId node =
      *derived.addMimoTransform({fast, slow}, {"sum"}, ds, std::make_unique<HoldSumMimoTransform>());
  notify(derived, {fast, slow});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, derived.outputTopics(node)[0]), (Rows{{10, 101.5}, {20, 102.0}}));
}

// The rows before a third input's first sample are skipped, while the second input still advances through them.
TEST(MimoHoldJoinTest, ThreeInputsWriteFromTheLastFirstSample) {
  HoldJoinFixture f;
  const PJ::TopicId late = makeTopic(f.engine, f.ds, "late", {{22, 1000.0}});
  const PJ::NodeId node =
      *f.derived.addMimoTransform({f.fast, f.slow, late}, {"sum"}, f.ds, std::make_unique<HoldSumMimoTransform>());
  notify(f.derived, {f.fast, f.slow, late});
  ASSERT_TRUE(f.derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(f.engine, f.derived.outputTopics(node)[0]), (Rows{{30, 1203.0}, {40, 1204.0}}));
}

class HoldSumDiffMimoTransform : public IMIMOTransform {
 public:
  JoinPolicy joinPolicy() const override {
    return JoinPolicy::kHold;
  }
  std::vector<StorageKind> outputKinds(PJ::Span<const StorageKind> /*input_kinds*/) const override {
    return {StorageKind::kFloat64, StorageKind::kFloat64};
  }
  bool calculate(
      PJ::Timestamp time, PJ::Span<const VarValue> inputs, PJ::Timestamp& out_time,
      std::vector<VarValue>& output) override {
    out_time = time;
    output[0] = std::get<double>(inputs[0]) + std::get<double>(inputs[1]);
    output[1] = std::get<double>(inputs[0]) - std::get<double>(inputs[1]);
    return true;
  }
};

TEST(MimoHoldJoinTest, AGroupedOutputWritesEveryColumnOfARow) {
  HoldJoinFixture f;
  const PJ::NodeId node = *f.derived.addMimoTransform(
      {f.fast, f.slow}, {"sum", "diff"}, f.ds, std::make_unique<HoldSumDiffMimoTransform>(), {}, "pair");
  f.run({f.fast, f.slow});
  const std::vector<PJ::TopicId> outputs = f.derived.outputTopics(node);
  ASSERT_EQ(outputs.size(), 1u);
  EXPECT_EQ(collectRowsCol(f.engine, outputs[0], 0), (Rows{{10, 101.0}, {20, 102.0}, {30, 203.0}, {40, 204.0}}));
  EXPECT_EQ(collectRowsCol(f.engine, outputs[0], 1), (Rows{{10, -99.0}, {20, -98.0}, {30, -197.0}, {40, -196.0}}));
}

// Inputs in two live datasets: the end of one stream writes only the rows the other no longer holds back.
TEST(MimoHoldJoinTest, TheEndOfOneStreamReleasesOnlyWhatTheOtherAllows) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId fast_ds = makeDataset(engine);
  const PJ::DatasetId slow_ds = makeDataset(engine);
  const PJ::DatasetId other_ds = makeDataset(engine);
  const PJ::TopicId fast = makeTopic(engine, fast_ds, "fast", {{0, 0.0}, {10, 1.0}, {20, 2.0}, {30, 3.0}, {40, 4.0}});
  const PJ::TopicId slow = makeTopic(engine, slow_ds, "slow", {{5, 100.0}, {25, 200.0}});
  const PJ::TopicId other = makeTopic(engine, other_ds, "other", {{5, 1000.0}, {35, 2000.0}});
  derived.setDatasetLive(slow_ds, true);
  derived.setDatasetLive(other_ds, true);
  const PJ::NodeId node =
      *derived.addMimoTransform({fast, slow, other}, {"sum"}, fast_ds, std::make_unique<HoldSumMimoTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];
  notify(derived, {fast, slow, other});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectRows(engine, out), (Rows{{10, 1101.0}, {20, 1102.0}, {30, 1203.0}, {40, 2204.0}}));

  // 28 lands 12 behind `fast`'s newest sample and 38 lands 2 behind it: rows now wait 24 for `slow` and 4 for `other`.
  // The replay writes what both allow: `slow` covers up to 28, `other` up to 38.
  appendRows(engine, slow, {{28, 250.0}});
  appendRows(engine, other, {{38, 3000.0}});
  notify(derived, {slow, other});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectRows(engine, out), (Rows{{10, 1101.0}, {20, 1102.0}}));

  ASSERT_TRUE(derived.setDatasetLive(slow_ds, false));
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, out), (Rows{{10, 1101.0}, {20, 1102.0}, {30, 1253.0}}));

  ASSERT_TRUE(derived.setDatasetLive(other_ds, false));
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, out), (Rows{{10, 1101.0}, {20, 1102.0}, {30, 1253.0}, {40, 3254.0}}));
}

class ResetCountingHoldSumMimoTransform : public ResetCountingSumMimoTransform {
 public:
  using ResetCountingSumMimoTransform::ResetCountingSumMimoTransform;
  JoinPolicy joinPolicy() const override {
    return JoinPolicy::kHold;
  }
};

// The wait belongs to the input that arrived late: a latched input next to it lets rows through as far as the late
// input's newest sample.
TEST(MimoHoldJoinTest, ALatchedInputDoesNotWaitForTheWaitAnotherInputLearned) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  derived.setDatasetLive(ds, true);
  const PJ::TopicId fast = makeTopic(engine, ds, "fast", {{0, 0.0}, {10, 1.0}, {20, 2.0}, {30, 3.0}, {40, 4.0}});
  const PJ::TopicId latched = makeTopic(engine, ds, "latched", {{5, 1000.0}});
  const PJ::TopicId late = makeTopic(engine, ds, "late", {{5, 100.0}, {25, 200.0}});
  const PJ::NodeId node =
      *derived.addMimoTransform({fast, latched, late}, {"sum"}, ds, std::make_unique<HoldSumMimoTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];
  notify(derived, {fast, latched, late});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectRows(engine, out).size(), 4u);

  appendRows(engine, late, {{28, 300.0}});  // 12 behind `fast`'s newest sample: rows wait 24 for `late`
  notify(derived, {late});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, out), (Rows{{10, 1101.0}, {20, 1102.0}}));

  appendRows(engine, late, {{38, 400.0}});
  notify(derived, {late});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, out), (Rows{{10, 1101.0}, {20, 1102.0}, {30, 1303.0}}));
}

// Two inputs stamped alike (a topic computed from another, carrying its stamp), the second committed a tick later: its
// sample lands exactly at the newest row. The node replays once, then that row waits for it.
TEST(MimoHoldJoinTest, ASampleStampedLikeTheNewestRowReplaysOnceThenThatRowWaitsForIt) {
  HoldJoinFixture f;
  f.derived.setDatasetLive(f.ds, true);
  int resets = 0;
  f.node = *f.derived.addMimoTransform(
      {f.fast, f.slow}, {"sum"}, f.ds, std::make_unique<ResetCountingHoldSumMimoTransform>(resets));
  f.out = f.derived.outputTopics(f.node)[0];
  const int resets_before = resets;
  f.run({f.fast, f.slow});
  appendRows(f.engine, f.slow, {{40, 400.0}});
  f.run({f.slow});
  for (int k = 0; k < 5; ++k) {
    const PJ::Timestamp ts = 50 + 10 * k;
    appendRows(f.engine, f.fast, {{ts, 5.0 + k}});
    f.run({f.fast});
    appendRows(f.engine, f.slow, {{ts, 500.0 + 100 * k}});
    f.run({f.slow});
  }
  EXPECT_EQ(resets - resets_before, 1);
  const Rows live = f.rows();
  ASSERT_TRUE(f.derived.recomputeBatch(f.node).has_value());
  EXPECT_EQ(live, f.rows()) << "the rows of one run over the same data";
}

// A delay longer than the wait raises it, measured from the first input's newest sample, so the next sample as late
// does not replay the node again.
TEST(MimoHoldJoinTest, ADelayLongerThanTheWaitRaisesItOnce) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  derived.setDatasetLive(ds, true);
  const PJ::TopicId fast = makeTopic(engine, ds, "fast", {{0, 0.0}, {10, 1.0}, {20, 2.0}, {30, 3.0}, {40, 4.0}});
  const PJ::TopicId slow = makeTopic(engine, ds, "slow", {{0, 100.0}});
  int resets = 0;
  const PJ::NodeId node =
      *derived.addMimoTransform({fast, slow}, {"sum"}, ds, std::make_unique<ResetCountingHoldSumMimoTransform>(resets));
  const PJ::TopicId out = derived.outputTopics(node)[0];
  const int resets_before = resets;
  const auto run = [&](PJ::TopicId changed) {
    notify(derived, {changed});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  };
  run(fast);
  appendRows(engine, slow, {{30, 200.0}});  // 10 behind `fast`'s newest sample: the wait becomes 20
  run(slow);
  appendRows(engine, fast, {{50, 5.0}, {60, 6.0}, {70, 7.0}, {80, 8.0}});
  run(fast);
  appendRows(engine, slow, {{55, 300.0}});  // 25 behind: the wait becomes 50
  run(slow);
  appendRows(engine, fast, {{90, 9.0}, {100, 10.0}});
  run(fast);
  appendRows(engine, slow, {{75, 400.0}});  // 25 behind again: within the wait, no replay
  run(slow);
  EXPECT_EQ(resets - resets_before, 2);
  derived.setDatasetLive(ds, false);
  ASSERT_TRUE(derived.scheduleAll().has_value());
  const Rows live = collectRows(engine, out);
  ASSERT_TRUE(derived.recomputeBatch(node).has_value());
  EXPECT_EQ(live, collectRows(engine, out)) << "the rows of one run over the same data";
}

// A first sample that lands behind rows the node already passed replays it without a wait: the rows before it had no
// sample of that input to be late against.
TEST(MimoHoldJoinTest, AFirstSampleBehindPassedRowsReplaysWithoutAWait) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  derived.setDatasetLive(ds, true);
  const PJ::TopicId fast =
      makeTopic(engine, ds, "fast", {{0, 0.0}, {10, 1.0}, {20, 2.0}, {30, 3.0}, {40, 4.0}, {50, 5.0}});
  const PJ::TopicId slow = makeTopic(engine, ds, "slow", {{100, 1000.0}});
  const PJ::NodeId node =
      *derived.addMimoTransform({fast, slow}, {"sum"}, ds, std::make_unique<HoldSumMimoTransform>());
  const PJ::TopicId out = derived.outputTopics(node)[0];
  notify(derived, {fast, slow});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_TRUE(collectRows(engine, out).empty());

  appendRows(engine, slow, {{30, 300.0}});
  notify(derived, {slow});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectRows(engine, out), (Rows{{30, 303.0}, {40, 304.0}, {50, 305.0}}));

  appendRows(engine, fast, {{110, 11.0}});
  notify(derived, {fast});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, out).back(), (std::pair<PJ::Timestamp, double>{110, 1011.0}));
}

// A hold join with HoldJoin settings, counting resets when given a counter.
class SettingsHoldSumMimoTransform : public HoldSumMimoTransform {
 public:
  explicit SettingsHoldSumMimoTransform(HoldJoin hold, int* resets = nullptr) : hold_(hold), resets_(resets) {}
  HoldJoin holdJoin() const override {
    return hold_;
  }
  void reset() override {
    if (resets_ != nullptr) {
      ++*resets_;
    }
  }

 private:
  HoldJoin hold_;
  int* resets_;
};

TEST(MimoHoldJoinTest, AClockInputSetsTheTimestampsOfTheRows) {
  HoldJoinFixture f;
  f.node = *f.derived.addMimoTransform(
      {f.fast, f.slow}, {"sum"}, f.ds, std::make_unique<SettingsHoldSumMimoTransform>(HoldJoin{.clock_input = 1}));
  f.out = f.derived.outputTopics(f.node)[0];
  f.run({f.fast, f.slow});
  EXPECT_EQ(f.rows(), (Rows{{5, 100.0}, {25, 202.0}}));
}

TEST(MimoHoldJoinTest, AMaxAgeLeavesOutRowsWhoseHeldSampleIsOlder) {
  HoldJoinFixture f;
  f.node = *f.derived.addMimoTransform(
      {f.fast, f.slow}, {"sum"}, f.ds, std::make_unique<SettingsHoldSumMimoTransform>(HoldJoin{.max_age = 5}));
  f.out = f.derived.outputTopics(f.node)[0];
  f.run({f.fast, f.slow});
  // `slow` at 5 and 25 is 5 old at 10 and 30, 15 old at 20 and 40.
  EXPECT_EQ(f.rows(), (Rows{{10, 101.0}, {30, 203.0}}));
}

TEST(MimoHoldJoinTest, AClockInputOutOfRangeIsRefused) {
  HoldJoinFixture f;
  const auto refused = f.derived.addMimoTransform(
      {f.fast, f.slow}, {"sum"}, f.ds, std::make_unique<SettingsHoldSumMimoTransform>(HoldJoin{.clock_input = 2}));
  ASSERT_FALSE(refused.has_value());
  EXPECT_NE(refused.error().find("clock input 2"), std::string::npos) << refused.error();

  f.addNode();
  f.run({f.fast, f.slow});
  const Rows before = f.rows();
  EXPECT_FALSE(
      f.derived.replaceMimoTransform(f.node, std::make_unique<SettingsHoldSumMimoTransform>(HoldJoin{.clock_input = 2}))
          .has_value());
  EXPECT_EQ(f.rows(), before) << "the transform it replaced still runs";
}

// The clock input's newest sample is what a late sample of another input is measured against.
TEST(MimoHoldJoinTest, ALiveClockInputLearnsTheWaitOfTheInputItHolds) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  derived.setDatasetLive(ds, true);
  const PJ::TopicId slow = makeTopic(engine, ds, "slow", {{0, 100.0}});
  const PJ::TopicId fast = makeTopic(engine, ds, "fast", {{0, 0.0}, {10, 1.0}, {20, 2.0}, {30, 3.0}, {40, 4.0}});
  int resets = 0;
  const PJ::NodeId node = *derived.addMimoTransform(
      {slow, fast}, {"sum"}, ds, std::make_unique<SettingsHoldSumMimoTransform>(HoldJoin{.clock_input = 1}, &resets));
  const PJ::TopicId out = derived.outputTopics(node)[0];
  const int resets_before = resets;
  const auto run = [&](PJ::TopicId changed) {
    notify(derived, {changed});
    ASSERT_TRUE(derived.scheduleAll().has_value());
  };
  run(fast);
  ASSERT_EQ(collectRows(engine, out).size(), 5u);
  appendRows(engine, slow, {{35, 200.0}});  // 5 behind `fast`'s newest sample: rows wait 10 for `slow`
  run(slow);
  appendRows(engine, fast, {{45, 4.5}});
  run(fast);
  EXPECT_EQ(collectRows(engine, out).back().first, 30) << "45 - 10 = 35: the row at 40 waits for `slow`";
  for (int k = 1; k < 6; ++k) {
    appendRows(engine, slow, {{35 + 10 * k, 200.0 + 100 * k}});  // 5 behind `fast`'s newest sample
    run(slow);
    appendRows(engine, fast, {{50 + 10 * k, 5.0 + k}});
    run(fast);
  }
  EXPECT_EQ(resets - resets_before, 1);
  EXPECT_EQ(collectRows(engine, out).back().first, 90) << "rows follow `fast`, waiting 10 for `slow`";
  derived.setDatasetLive(ds, false);
  ASSERT_TRUE(derived.scheduleAll().has_value());
  const Rows live = collectRows(engine, out);
  ASSERT_TRUE(derived.recomputeBatch(node).has_value());
  EXPECT_EQ(live, collectRows(engine, out)) << "the rows of one run over the same data";
}

// A wait is measured against the clock input's newest sample, so one learned under another clock no longer applies.
TEST(MimoHoldJoinTest, AReplaceThatMovesTheClockForgetsTheLearnedWaits) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  derived.setDatasetLive(ds, true);
  const Rows in_step{{0, 0.0}, {10, 1.0}, {20, 2.0}, {30, 3.0}, {40, 4.0}};
  const PJ::TopicId a = makeTopic(engine, ds, "a", in_step);
  const PJ::TopicId b = makeTopic(engine, ds, "b", in_step);
  const PJ::TopicId c = makeTopic(engine, ds, "c", {{0, 100.0}});
  const PJ::NodeId node =
      *derived.addMimoTransform({a, b, c}, {"sum"}, ds, std::make_unique<SettingsHoldSumMimoTransform>(HoldJoin{}));
  const PJ::TopicId out = derived.outputTopics(node)[0];
  notify(derived, {a, b, c});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  appendRows(engine, c, {{30, 200.0}});  // 10 behind `a`'s newest sample: rows wait 20 for `c`
  notify(derived, {c});
  ASSERT_TRUE(derived.scheduleAll().has_value());
  ASSERT_EQ(collectRows(engine, out).back().first, 30);

  ASSERT_TRUE(
      derived.replaceMimoTransform(node, std::make_unique<SettingsHoldSumMimoTransform>(HoldJoin{.clock_input = 1}))
          .has_value());
  EXPECT_EQ(collectRows(engine, out).back().first, 40) << "`c` has no wait under the new clock";
}

class HoldLatchedFailureSumMimoTransform : public LatchedFailureSumMimoTransform {
 public:
  JoinPolicy joinPolicy() const override {
    return JoinPolicy::kHold;
  }
};

// A failed script writes nothing more and reports its error; the rows written before the failure stay.
TEST(MimoHoldJoinTest, AFailedScriptStopsTheJoinAndReportsItsError) {
  HoldJoinFixture f;
  auto op = std::make_unique<HoldLatchedFailureSumMimoTransform>();
  HoldLatchedFailureSumMimoTransform* failing = op.get();
  const PJ::NodeId node = *f.derived.addMimoTransform({f.fast, f.slow}, {"sum"}, f.ds, std::move(op));
  const PJ::TopicId out = f.derived.outputTopics(node)[0];
  f.run({f.fast, f.slow});
  const Rows before = collectRows(f.engine, out);
  ASSERT_EQ(before.size(), 4u);

  failing->fail();
  appendRows(f.engine, f.fast, {{50, 5.0}});
  notify(f.derived, {f.fast});
  EXPECT_FALSE(f.derived.scheduleAll().has_value());
  EXPECT_EQ(f.derived.nodeError(node), "LatchedFailureSumMimoTransform: broken");
  EXPECT_EQ(collectRows(f.engine, out), before);
}

// A null cell is no sample: in another input the row reads the sample held before it, in the first input there is no
// row.
TEST(MimoHoldJoinTest, ANullCellKeepsTheHeldSampleAndWritesNoRowOfItsOwn) {
  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  const PJ::TopicId xy = makeXyTopicWithNullX(engine, ds);  // x: 1, null, 3; y: 10, 20, 30

  const PJ::NodeId y_first =
      *derived.addMimoTransform({xy, xy}, {"y_first"}, ds, std::make_unique<HoldSumMimoTransform>(), {1, 0});
  const PJ::NodeId x_first =
      *derived.addMimoTransform({xy, xy}, {"x_first"}, ds, std::make_unique<HoldSumMimoTransform>(), {0, 1});
  ASSERT_TRUE(derived.scheduleAll().has_value());

  EXPECT_EQ(collectRows(engine, derived.outputTopics(y_first)[0]), (Rows{{1000, 11.0}, {1001, 21.0}, {1002, 33.0}}));
  EXPECT_EQ(collectRows(engine, derived.outputTopics(x_first)[0]), (Rows{{1000, 11.0}, {1002, 33.0}}));
}

// A live input that trails the first one by a second, each in time order: its first late sample replays the node
// once, then the node waits long enough to append only, and once the stream ends its rows are those of one run over
// the whole data.
TEST(MimoHoldJoinTest, ALiveInputThatLagsReplaysOnceThenAppendsAndMatchesOneRun) {
  Rows fast_rows;
  Rows slow_rows;
  for (int i = 0; i < 200; ++i) {
    fast_rows.emplace_back(i * kOneSecond / 10, i);
  }
  for (int i = 0; i < 27; ++i) {
    slow_rows.emplace_back(i * 3 * kOneSecond / 4 + kOneSecond / 20, 1000.0 * (i + 1));
  }

  Rows one_run;
  {
    DataEngine engine;
    IncrementalEngine derived(engine);
    const PJ::DatasetId ds = makeDataset(engine);
    const PJ::TopicId fast = makeTopic(engine, ds, "fast", fast_rows);
    const PJ::TopicId slow = makeTopic(engine, ds, "slow", slow_rows);
    const PJ::NodeId node =
        *derived.addMimoTransform({fast, slow}, {"sum"}, ds, std::make_unique<HoldSumMimoTransform>());
    notify(derived, {fast, slow});
    ASSERT_TRUE(derived.scheduleAll().has_value());
    one_run = collectRows(engine, derived.outputTopics(node)[0]);
  }
  ASSERT_EQ(one_run.size(), 199u);  // every `fast` sample but the one before `slow` begins

  DataEngine engine;
  IncrementalEngine derived(engine);
  const PJ::DatasetId ds = makeDataset(engine);
  derived.setDatasetLive(ds, true);
  const PJ::TopicId fast = makeTopic(engine, ds, "fast", {});
  const PJ::TopicId slow = makeTopic(engine, ds, "slow", {});
  int resets = 0;
  const PJ::NodeId node =
      *derived.addMimoTransform({fast, slow}, {"sum"}, ds, std::make_unique<ResetCountingHoldSumMimoTransform>(resets));
  const PJ::TopicId out = derived.outputTopics(node)[0];
  const int resets_before = resets;

  std::size_t next_fast = 0;
  std::size_t next_slow = 0;
  std::size_t written = 0;
  int taken_back = 0;
  for (PJ::Timestamp now = kOneSecond / 2; now <= 21 * kOneSecond; now += kOneSecond / 2) {
    Rows fast_batch;
    for (; next_fast < fast_rows.size() && fast_rows[next_fast].first < now; ++next_fast) {
      fast_batch.push_back(fast_rows[next_fast]);
    }
    Rows slow_batch;
    for (; next_slow < slow_rows.size() && slow_rows[next_slow].first < now - kOneSecond; ++next_slow) {
      slow_batch.push_back(slow_rows[next_slow]);
    }
    appendRows(engine, fast, fast_batch);
    appendRows(engine, slow, slow_batch);
    notify(derived, {fast, slow});
    ASSERT_TRUE(derived.scheduleAll().has_value());
    const std::size_t rows_now = collectRows(engine, out).size();
    taken_back += rows_now < written ? 1 : 0;
    written = rows_now;
  }
  ASSERT_EQ(next_slow, slow_rows.size());
  EXPECT_LT(written, one_run.size()) << "the newest rows wait for the stream's end";
  EXPECT_EQ(taken_back, 1) << "only the replay takes rows back";

  derived.setDatasetLive(ds, false);
  ASSERT_TRUE(derived.scheduleAll().has_value());
  EXPECT_EQ(collectRows(engine, out), one_run);
  EXPECT_EQ(resets, resets_before + 1);
}

}  // namespace
}  // namespace PJ
