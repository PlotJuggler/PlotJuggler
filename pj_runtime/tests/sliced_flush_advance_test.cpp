// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// A load's flush advances the eager filters and transforms in time slices: SessionManager::publishDatasetRows runs
// one slice inline and leaves the rest (the backlog) to later event-loop turns, until the derived outputs settle.
// The slices are bounded by DataProcessorService::setSliceRowBudgetForTest, never by the wall clock.

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QEventLoop>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <latch>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "event_pump_test_utils.h"
#include "pj_base/dataset.hpp"
#include "pj_base/types.hpp"
#include "pj_datastore/data_processor.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/incremental_engine.hpp"
#include "pj_datastore/query.hpp"
#include "pj_datastore/topic_storage.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/DataProcessorService.h"
#include "pj_runtime/SessionManager.h"

using namespace Qt::StringLiterals;

namespace {

using PJ::DataProcessorService;
using PJ::DatasetId;
using PJ::Timestamp;
using PJ::TopicId;

/// Doubles its input and counts its calls; `on_call` runs inside calculate(), under the engine lock.
class CountingDouble : public PJ::proc::DataProcessor {
 public:
  explicit CountingDouble(std::shared_ptr<uint64_t> calls, std::function<void()> on_call = {})
      : calls_(std::move(calls)), on_call_(std::move(on_call)) {}
  const char* id() const override {
    return "test-count-double";
  }
  const char* bracketLabel() const override {
    return "x2";
  }
  PJ::proc::TraitMask traits() const override {
    return PJ::proc::kStatelessOneToOne | PJ::proc::kPreservesOrder;
  }
  bool isStreamSafe() const override {
    return true;
  }
  void reset() override {}
  std::optional<PJ::proc::Sample> calculateNextPoint(const PJ::proc::Sample& in) override {
    ++*calls_;
    if (on_call_) {
      on_call_();
    }
    return PJ::proc::Sample::scalar(in.raw_ts_ns, std::get<double>(in.value()) * 2.0);
  }

 private:
  std::shared_ptr<uint64_t> calls_;
  std::function<void()> on_call_;
};

/// Restores the slice row budget on scope exit.
class SliceRowBudget {
 public:
  explicit SliceRowBudget(uint64_t rows) : previous_(DataProcessorService::setSliceRowBudgetForTest(rows)) {}
  ~SliceRowBudget() {
    (void)DataProcessorService::setSliceRowBudgetForTest(previous_);
  }
  SliceRowBudget(const SliceRowBudget&) = delete;
  SliceRowBudget& operator=(const SliceRowBudget&) = delete;

 private:
  uint64_t previous_;
};

std::vector<std::pair<Timestamp, double>> readRows(PJ::DataEngine& engine, TopicId topic) {
  std::vector<std::pair<Timestamp, double>> out;
  const auto lock = engine.lockEngine();
  const PJ::TopicStorage* storage = engine.getTopicStorage(topic);
  if (storage == nullptr) {
    return out;
  }
  PJ::rangeQuery(storage->sealedChunks(), std::numeric_limits<Timestamp>::min(), std::numeric_limits<Timestamp>::max())
      .forEach([&](const PJ::SampleRow& row) {
        out.emplace_back(row.timestamp, row.chunk->readNumericAsDouble(0, row.row_index));
      });
  return out;
}

/// A session loading one dataset whose topics a producer fills in flushes, each published as a load's progress.
class SlicedFlushTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.isValid());
    session_ = std::make_unique<PJ::AppSession>(dir_.path());
  }

  [[nodiscard]] PJ::SessionManager& manager() const {
    return session_->sessionManager();
  }
  [[nodiscard]] DataProcessorService& service() const {
    return manager().dataProcessorService();
  }
  [[nodiscard]] PJ::DataEngine& engine() const {
    return manager().dataEngine();
  }

  struct Source {
    DatasetId dataset = 0;
    std::unique_ptr<PJ::DataWriter> writer;
    std::vector<PJ::ScalarSeriesHandle> topics;
    PJ::IngestToken token{};
  };

  Source makeSource(const std::string& name, int topic_count) {
    Source source;
    source.dataset = *engine().createDataset(PJ::DatasetDescriptor{.source_name = name, .time_domain_id = 0});
    source.writer = std::make_unique<PJ::DataWriter>(engine());
    for (int t = 0; t < topic_count; ++t) {
      auto handle =
          source.writer->registerScalarSeries(source.dataset, "/s" + std::to_string(t), PJ::NumericType::kFloat64);
      EXPECT_TRUE(handle.has_value());
      source.topics.push_back(*handle);
    }
    source.token = manager().beginIngest(source.dataset, QString::fromStdString(name), 0, false, {});
    return source;
  }

  /// Rows [first, last) of every topic land as a write host's flush lands them; `publish` reports the load's
  /// progress, which publishes them.
  void writeRows(Source& source, int first, int last, bool publish = true) {
    for (int row = first; row < last; ++row) {
      for (std::size_t t = 0; t < source.topics.size(); ++t) {
        source.writer->appendScalar(source.topics[t], row, value(t, row));
      }
    }
    (void)engine().commitChunks(source.writer->flushAll());
    if (publish) {
      manager().updateIngest(source.token, static_cast<quint64>(last), 0);
    }
  }

  static double value(std::size_t topic, int row) {
    return static_cast<double>(topic) * 1'000'000.0 + row;
  }

  DataProcessorService::FilterHandle applyCounting(
      const Source& source, std::size_t topic, std::function<void()> on_call = {}) {
    auto filter = service().applyFilter(
        source.topics[topic].topic_id, source.dataset, std::make_unique<CountingDouble>(calls_, std::move(on_call)),
        "/s" + std::to_string(topic) + "[x2]");
    EXPECT_TRUE(filter.has_value()) << filter.error();
    return filter.has_value() ? *filter : DataProcessorService::FilterHandle{};
  }

  /// Pumps the event loop until the derived outputs settle. While a load runs the ticks are kMaterializationWriterGap
  /// apart, so this waits on the clock; the slices themselves are bounded by rows.
  [[nodiscard]] bool pumpUntilSettled() {
    PJ::test::pumpUntil([this] { return manager().derivedSettled(); }, 60'000);
    return manager().derivedSettled();
  }

  void expectDoubled(const Source& source, std::size_t topic, TopicId output, int rows) {
    const auto out = readRows(engine(), output);
    ASSERT_EQ(out.size(), static_cast<std::size_t>(rows));
    for (int row = 0; row < rows; ++row) {
      EXPECT_EQ(out[row].first, row);
      EXPECT_DOUBLE_EQ(out[row].second, 2.0 * value(topic, row)) << "row " << row;
    }
  }

  QTemporaryDir dir_;
  std::unique_ptr<PJ::AppSession> session_;
  std::shared_ptr<uint64_t> calls_ = std::make_shared<uint64_t>(0);
};

constexpr uint64_t kSliceRows = 64;
constexpr int kSeedRows = 10;
constexpr int kRows = 2000;

// A flush that leaves the filters far behind runs one bounded slice inline; the rest follows on later turns of the
// event loop, and the result equals the unsliced run.
TEST_F(SlicedFlushTest, AFlushRunsOneBoundedSliceAndTheRestOnLaterTurns) {
  const SliceRowBudget budget(kSliceRows);
  constexpr int kTopics = 10;
  Source source = makeSource("big.mcap", kTopics);
  writeRows(source, 0, kSeedRows);
  std::vector<TopicId> outputs;
  for (std::size_t t = 0; t < kTopics; ++t) {
    outputs.push_back(applyCounting(source, t).output_topic_id);
  }
  ASSERT_TRUE(manager().derivedSettled());

  *calls_ = 0;
  writeRows(source, kSeedRows, kRows);
  EXPECT_LE(*calls_, kSliceRows + 16 * kTopics) << "the flush ran the filters past one slice on the GUI thread";
  EXPECT_TRUE(service().materializationPending());
  EXPECT_FALSE(manager().derivedSettled());

  ASSERT_TRUE(pumpUntilSettled());
  EXPECT_EQ(*calls_, static_cast<uint64_t>(kTopics * (kRows - kSeedRows))) << "a row was fed twice or never";
  for (std::size_t t = 0; t < kTopics; ++t) {
    expectDoubled(source, t, outputs[t], kRows);
  }
}

// The settled state is observable: false at a flush that leaves a backlog, true once the backlog drained.
TEST_F(SlicedFlushTest, TheSettledStateGoesFalseAtAFlushWithBacklogAndTrueWhenDrained) {
  const SliceRowBudget budget(kSliceRows);
  Source source = makeSource("big.mcap", 2);
  writeRows(source, 0, kSeedRows);
  (void)applyCounting(source, 0);
  (void)applyCounting(source, 1);
  QSignalSpy settled(&manager(), &PJ::SessionManager::derivedSettledChanged);

  writeRows(source, kSeedRows, kRows);
  ASSERT_EQ(settled.count(), 1);
  EXPECT_FALSE(settled.at(0).at(0).toBool());

  ASSERT_TRUE(pumpUntilSettled());
  ASSERT_EQ(settled.count(), 2);
  EXPECT_TRUE(settled.at(1).at(0).toBool());
}

// The advance takes the engine lock per node step: a loader committing while a flush's backlog drains gets through
// before the backlog is done, instead of waiting for the whole advance.
TEST_F(SlicedFlushTest, ALoaderCommitGetsThroughWhileTheBacklogDrains) {
  const SliceRowBudget budget(kSliceRows);
  Source source = makeSource("big.mcap", 4);
  writeRows(source, 0, kSeedRows);
  std::latch in_advance{1};
  std::latch worker_waiting{1};
  bool armed = false;
  for (std::size_t t = 0; t < source.topics.size(); ++t) {
    (void)applyCounting(source, t, [&] {
      if (std::exchange(armed, false)) {  // first call of the flush, under the engine lock
        in_advance.count_down();
        worker_waiting.wait();
      }
    });
  }
  PJ::DataWriter worker_writer(engine());
  const auto other = *worker_writer.registerScalarSeries(source.dataset, "/other", PJ::NumericType::kFloat64);

  armed = true;
  worker_writer.appendScalar(other, 1, 1.0);
  std::thread worker([&] {
    in_advance.wait();
    worker_waiting.count_down();
    (void)engine().commitChunks(worker_writer.flushAll());  // blocks while the GUI thread holds the lock
  });
  writeRows(source, kSeedRows, kRows);
  worker.join();  // the GUI thread holds no lock here, so the commit runs if it has not yet
  EXPECT_TRUE(service().materializationPending()) << "the loader's commit waited until the whole advance was done";
  ASSERT_TRUE(pumpUntilSettled());
}

constexpr const char* kHoldSum = R"LUAU(-- pj-script: luau
return { id="sum", name="Sum", join="hold",
  create = function(p) return { calculate = function(t, a, b) return a + b end } end }
)LUAU";

/// Watches a hold join's output (s0 + 2 * s1) while the backlog drains: no row ever holds a stale value of its
/// lagging input, and the output is replayed (rewritten from its first chunk) at most once.
class HoldJoinWatch {
 public:
  HoldJoinWatch(PJ::DataEngine& engine, TopicId output) : engine_(engine), output_(output), seen_(firstChunk()) {}

  void check(int step) {
    for (const auto& [t, v] : readRows(engine_, output_)) {
      const int row = static_cast<int>(t);
      ASSERT_DOUBLE_EQ(v, expectedValue(0, row) + 2.0 * expectedValue(1, row))
          << "a stale held value at row " << row << ", step " << step;
    }
    const std::optional<PJ::ChunkId> now = firstChunk();
    if (seen_.has_value() && now != seen_) {
      ++replays_;
    }
    seen_ = now;
  }
  [[nodiscard]] int replays() const {
    return replays_;
  }

  static double expectedValue(std::size_t topic, int row) {
    return static_cast<double>(topic) * 1'000'000.0 + row;
  }

 private:
  [[nodiscard]] std::optional<PJ::ChunkId> firstChunk() const {
    const auto lock = engine_.lockEngine();
    const PJ::TopicStorage* storage = engine_.getTopicStorage(output_);
    if (storage == nullptr || storage->sealedChunks().empty()) {
      return std::nullopt;
    }
    return storage->sealedChunks().front().id;
  }

  PJ::DataEngine& engine_;
  TopicId output_;
  std::optional<PJ::ChunkId> seen_;
  int replays_ = 0;
};

// A hold join over a filter's output, both current before the flush: the slicer steps the filter before the join.
TEST_F(SlicedFlushTest, AHoldJoinFollowsItsLaggingProducerWithoutStaleRows) {
  const SliceRowBudget budget(16);
  Source source = makeSource("big.mcap", 2);
  writeRows(source, 0, kSeedRows);
  (void)applyCounting(source, 1);  // "/s1[x2]"
  const auto join = service().upsertTransform("p", "sum", {"/s0", "/s1[x2]"}, {"held"}, kHoldSum, "{}");
  ASSERT_TRUE(join.has_value()) << join.error();
  ASSERT_TRUE(pumpUntilSettled());

  writeRows(source, kSeedRows, kRows);
  ASSERT_TRUE(service().materializationPending());
  HoldJoinWatch watch(engine(), join->output_topic_ids.front());
  for (int step = 0; step < 1'000'000 && !manager().derivedSettled(); ++step) {
    (void)service().stepMaterialization();
    watch.check(step);
  }
  ASSERT_TRUE(manager().derivedSettled());
  EXPECT_LE(watch.replays(), 1) << "the hold join replayed its output at the producer's slices";
  EXPECT_EQ(readRows(engine(), join->output_topic_ids.front()).size(), static_cast<std::size_t>(kRows));
}

// A hold join created while its producer still has a load's backlog reads that input whole first: run over the
// partial output it would write stale held values, then replay at each of the producer's later slices.
TEST_F(SlicedFlushTest, AHoldJoinCreatedOverALaggingProducerWaitsForIt) {
  const SliceRowBudget budget(16);
  Source source = makeSource("big.mcap", 2);
  writeRows(source, 0, kSeedRows);
  (void)applyCounting(source, 1);  // "/s1[x2]"
  writeRows(source, kSeedRows, kRows);
  ASSERT_TRUE(service().materializationPending());

  const auto join = service().upsertTransform("p", "sum", {"/s0", "/s1[x2]"}, {"held"}, kHoldSum, "{}");
  ASSERT_TRUE(join.has_value()) << join.error();
  HoldJoinWatch watch(engine(), join->output_topic_ids.front());
  watch.check(-1);
  for (int step = 0; step < 1'000'000 && !manager().derivedSettled(); ++step) {
    (void)service().stepMaterialization();
    watch.check(step);
  }
  ASSERT_TRUE(manager().derivedSettled());
  EXPECT_LE(watch.replays(), 1) << "the hold join replayed its output at the producer's slices";
  EXPECT_EQ(readRows(engine(), join->output_topic_ids.front()).size(), static_cast<std::size_t>(kRows));
}

// A reload drops the dataset's backlog (its end replays everything), and a stream's tick meanwhile does not step it.
TEST_F(SlicedFlushTest, AReloadDropsTheBacklogAndAStreamTickDoesNotStepIt) {
  const SliceRowBudget budget(kSliceRows);
  Source file = makeSource("big.mcap", 1);
  writeRows(file, 0, kSeedRows);
  const auto file_filter = applyCounting(file, 0);
  writeRows(file, kSeedRows, kRows);
  ASSERT_TRUE(service().materializationPending());

  std::optional<PJ::RefillGuard> refill(manager().beginRefill(file.dataset));
  EXPECT_FALSE(service().materializationPending()) << "the reload kept the backlog of its half-reloaded dataset";
  const uint64_t calls_at_refill = *calls_;

  Source stream = makeSource("stream", 1);
  auto other_calls = std::make_shared<uint64_t>(0);
  auto filter = service().applyFilter(
      stream.topics[0].topic_id, stream.dataset, std::make_unique<CountingDouble>(other_calls), "/stream[x2]");
  ASSERT_TRUE(filter.has_value()) << filter.error();
  writeRows(stream, 0, 100, /*publish=*/false);
  (void)service().setDatasetLive(stream.dataset, true);
  (void)service().advanceOnCommit(engine().listTopics(stream.dataset));  // a stream tick
  for (int pass = 0; pass < 100; ++pass) {
    QCoreApplication::processEvents(QEventLoop::AllEvents);
  }
  EXPECT_EQ(*calls_, calls_at_refill) << "a node of the reloading dataset ran over its half-reloaded rows";
  EXPECT_EQ(*other_calls, 100U);
  refill.reset();  // rolls back and replays
  ASSERT_TRUE(pumpUntilSettled());
  expectDoubled(file, 0, file_filter.output_topic_id, kRows);
}

// A backlog node a stream feeds is drained by the stream's tick, before the tick's retention evicts its input.
TEST_F(SlicedFlushTest, AStreamTickDrainsABacklogNodeBeforeRetentionEvictsItsInput) {
  const SliceRowBudget budget(kSliceRows);
  Source source = makeSource("toolbox", 1);
  writeRows(source, 0, kSeedRows);
  const auto filter = applyCounting(source, 0);
  writeRows(source, kSeedRows, kRows);  // a toolbox's publication into the dataset a stream also writes
  ASSERT_TRUE(service().materializationPending());

  writeRows(source, kRows, kRows + 100, /*publish=*/false);
  (void)service().setDatasetLive(source.dataset, true);
  (void)service().advanceOnCommit(engine().listTopics(source.dataset));  // the tick, then its trim
  engine().enforceRetention(50, source.dataset);

  EXPECT_TRUE(service().incrementalEngine().gaps(filter.node_id).empty())
      << "retention evicted rows the backlog node never consumed";
  EXPECT_EQ(*calls_, static_cast<uint64_t>(kRows + 100));
  EXPECT_FALSE(service().materializationPending());
}

// A filter reading another filter's output follows it across the slices, and the chain ends equal to the unsliced
// run.
TEST_F(SlicedFlushTest, AChainedFilterFollowsItsProducerAcrossSlices) {
  const SliceRowBudget budget(kSliceRows);
  Source source = makeSource("big.mcap", 1);
  writeRows(source, 0, kSeedRows);
  const auto first = applyCounting(source, 0);
  auto second = service().applyFilter(
      first.output_topic_id, source.dataset, std::make_unique<CountingDouble>(calls_), "/s0[x2][x2]");
  ASSERT_TRUE(second.has_value()) << second.error();
  writeRows(source, kSeedRows, kRows);
  ASSERT_FALSE(manager().derivedSettled());

  ASSERT_TRUE(pumpUntilSettled());
  const auto out = readRows(engine(), second->output_topic_id);
  ASSERT_EQ(out.size(), static_cast<std::size_t>(kRows));
  for (int row = 0; row < kRows; ++row) {
    EXPECT_DOUBLE_EQ(out[row].second, 4.0 * value(0, row)) << "row " << row;
  }
}

// A backlog node removed before it drained takes nothing with it: the rest settle, and the settled state is told.
TEST_F(SlicedFlushTest, ANodeRemovedWhileInTheBacklogLeavesTheRestToSettle) {
  const SliceRowBudget budget(kSliceRows);
  Source source = makeSource("big.mcap", 2);
  writeRows(source, 0, kSeedRows);
  const auto removed = applyCounting(source, 0);
  const auto kept = applyCounting(source, 1);
  writeRows(source, kSeedRows, kRows);
  ASSERT_FALSE(manager().derivedSettled());
  QSignalSpy settled(&manager(), &PJ::SessionManager::derivedSettledChanged);

  ASSERT_TRUE(service().removeFilter(removed.node_id).has_value());
  ASSERT_TRUE(pumpUntilSettled());
  ASSERT_FALSE(settled.isEmpty());
  EXPECT_TRUE(settled.last().at(0).toBool());
  expectDoubled(source, 1, kept.output_topic_id, kRows);
}

// A flush lists every topic of its dataset: a reader whose input got no new rows changed nothing, and is not
// announced (an announced output marks the marker rules reading it stale).
TEST_F(SlicedFlushTest, AFlushAnnouncesOnlyTheOutputsItAdvanced) {
  Source source = makeSource("big.mcap", 2);
  writeRows(source, 0, kSeedRows);
  const auto moved = applyCounting(source, 0);
  const auto still = applyCounting(source, 1);

  for (int row = kSeedRows; row < kRows; ++row) {
    source.writer->appendScalar(source.topics[0], row, value(0, row));
  }
  (void)engine().commitChunks(source.writer->flushAll());
  const std::vector<TopicId> announced = service().advanceSliced(engine().listTopics(source.dataset));
  EXPECT_NE(std::find(announced.begin(), announced.end(), moved.output_topic_id), announced.end());
  EXPECT_EQ(std::find(announced.begin(), announced.end(), still.output_topic_id), announced.end())
      << "the flush announced a filter whose input got no new rows";
}

// A stream's tick runs the nodes touching the stream; a reader of theirs in another dataset joins the backlog, so
// the state is not settled before it read the new rows.
TEST_F(SlicedFlushTest, AStreamTickLeavesNoReaderInAnotherDatasetBehind) {
  Source stream = makeSource("stream", 1);
  Source derived = makeSource("derived", 0);
  auto first = service().applyFilter(
      stream.topics[0].topic_id, derived.dataset, std::make_unique<CountingDouble>(calls_), "/stream[x2]");
  ASSERT_TRUE(first.has_value()) << first.error();
  auto second = service().applyFilter(
      first->output_topic_id, derived.dataset, std::make_unique<CountingDouble>(calls_), "/stream[x2][x2]");
  ASSERT_TRUE(second.has_value()) << second.error();

  writeRows(stream, 0, 100, /*publish=*/false);
  (void)service().setDatasetLive(stream.dataset, true);
  (void)service().advanceOnCommit(engine().listTopics(stream.dataset));  // a stream tick
  ASSERT_TRUE(pumpUntilSettled());
  EXPECT_EQ(readRows(engine(), second->output_topic_id).size(), 100U)
      << "the state read settled over a reader the tick left behind";
}

// A stream's tick leaves a new transform's sliced first replay to the slicer: finished in the tick, the whole replay
// would run on the GUI thread under the engine lock.
TEST_F(SlicedFlushTest, AStreamTickLeavesANewTransformsSlicedReplayToTheSlicer) {
  constexpr int kHistory = 200'000;
  constexpr const char* kAccumulate = R"LUAU(-- pj-script: luau
return { id="acc", name="Acc", output="same",
  create = function(p) local s = 0 return { calculate = function(t, v) s = s + v return s end } end }
)LUAU";
  Source stream = makeSource("stream", 1);
  writeRows(stream, 0, kHistory, /*publish=*/false);
  const auto acc = service().upsertTransform("p", "acc", {"/s0"}, {"acc"}, kAccumulate, "{}");
  ASSERT_TRUE(acc.has_value()) << acc.error();
  const auto deferred = [this, &acc] {
    const auto nodes = service().incrementalEngine().deferredNodes();
    return std::find(nodes.begin(), nodes.end(), acc->node_id) != nodes.end();
  };
  ASSERT_TRUE(deferred()) << "the create was not sliced; the test needs a longer history";

  (void)service().setDatasetLive(stream.dataset, true);
  for (int tick = 0; tick < 2; ++tick) {
    writeRows(stream, kHistory + tick, kHistory + tick + 1, /*publish=*/false);
    (void)service().advanceOnCommit(engine().listTopics(stream.dataset));
  }
  EXPECT_TRUE(deferred()) << "a stream tick finished the sliced first replay in one unbounded step";
}

// A whole-series read of a filter whose input got no new rows finishes nothing, so it announces nothing.
TEST_F(SlicedFlushTest, AWholeSeriesReadOfAnUnchangedFilterAnnouncesNothing) {
  const SliceRowBudget budget(kSliceRows);
  Source source = makeSource("big.mcap", 2);
  writeRows(source, 0, kSeedRows);
  (void)applyCounting(source, 0);
  const auto still = applyCounting(source, 1);
  for (int row = kSeedRows; row < kRows; ++row) {
    source.writer->appendScalar(source.topics[0], row, value(0, row));
  }
  (void)engine().commitChunks(source.writer->flushAll());
  (void)service().advanceSliced(engine().listTopics(source.dataset));
  ASSERT_TRUE(service().materializationPending());

  QSignalSpy ingested(&manager(), &PJ::SessionManager::samplesIngested);
  engine().awaitCompleteSeries(still.output_topic_id);
  for (const QList<QVariant>& emission : ingested) {
    EXPECT_FALSE(emission.at(0).value<QVector<TopicId>>().contains(still.output_topic_id))
        << "the read announced a filter whose input got no new rows";
  }
}

// A reload of dataset A keeps the backlog of a node its end does not replay: a filter reading dataset B and writing
// into A. The stepper skips it while A reloads; the reload's end steps it again.
TEST_F(SlicedFlushTest, AReloadKeepsTheBacklogOfANodeItDoesNotReplay) {
  const SliceRowBudget budget(kSliceRows);
  Source a = makeSource("a.mcap", 1);
  writeRows(a, 0, kSeedRows);
  Source b = makeSource("b.mcap", 1);
  writeRows(b, 0, kSeedRows);
  auto into_a =
      service().applyFilter(b.topics[0].topic_id, a.dataset, std::make_unique<CountingDouble>(calls_), "/b[x2]");
  ASSERT_TRUE(into_a.has_value()) << into_a.error();
  writeRows(b, kSeedRows, kRows);
  ASSERT_TRUE(service().materializationPending());

  {
    const PJ::RefillGuard refill(manager().beginRefill(a.dataset));
    PJ::test::pumpUntil([] { return false; }, 100);  // the timer finds nothing steppable and stops
  }  // rolls back and replays
  ASSERT_TRUE(pumpUntilSettled());
  expectDoubled(b, 0, into_a->output_topic_id, kRows);
}

}  // namespace
