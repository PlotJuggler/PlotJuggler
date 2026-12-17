// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// One streaming poll tick (StreamingSourceManager::onIngestTick), driven through ingestTickForTests over a bare
// DataSourceRuntimeHost: no plugin, no worker thread. Eager processors advance over every topic of the dataset,
// including one committed straight into the engine as a toolbox does, and the ingest announcement names every topic.
// The host has no session, as a stream that ended does: a resume catches its paused rows up the same way, and replays
// the stream's last live tick and its end, which StreamingResumeSeriesTest checks on an on-demand series.

#include <gtest/gtest.h>

#include <QApplication>
#include <QString>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "StreamingSourceManager.h"
#include "event_pump_test_utils.h"
#include "on_demand_session_test_utils.h"
#include "pj_base/sdk/data_source_host_views.hpp"
#include "pj_base/sdk/service_registry.hpp"
#include "pj_base/sdk/service_traits.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_plugins/host/service_registry_builder.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DataProcessorService.h"
#include "pj_runtime/DataSourceRuntimeHost.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/OnDemandService.h"
#include "pj_runtime/SeriesRunner.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/TfRunner.h"
#include "pj_runtime/TopicDemandTracker.h"
#include "support/gui_test_env.h"
using namespace Qt::StringLiterals;

namespace PJ {
namespace {

// Org/app names sandbox QSettings (the manager reads its retention window) away from the user's real preferences.
struct QtEnvironment : ::testing::Environment {
  void SetUp() override {
    if (!pj_app_test::isTestSuiteSelected("StreamingIngestTickTest") &&
        !pj_app_test::isTestSuiteSelected("StreamingResumeSeriesTest")) {
      return;
    }
    QCoreApplication::setOrganizationName(u"PJ4StreamingIngestTickTest"_s);
    QCoreApplication::setApplicationName(u"PJ4StreamingIngestTickTest"_s);
  }
};
static auto* const kEnv = ::testing::AddGlobalTestEnvironment(new QtEnvironment);

constexpr const char* kNegateSource = R"LUAU(-- pj-script: luau
return { id="negate", name="Negate", output="same",
  create = function(p) return { calculate = function(t, v) return -v end } end }
)LUAU";

[[nodiscard]] uint64_t rowCount(DataEngine& engine, TopicId topic_id) {
  DataReader reader(engine);
  const auto meta = reader.getMetadata(topic_id);
  return meta.has_value() ? meta->total_row_count : 0;
}

// Topic "a" is written through the runtime host; topic "b" is committed straight
// into the engine, which no write host sees. Each has an eager negate transform.
class StreamingIngestTickTest : public ::testing::Test {
 protected:
  void SetUp() override {
    DataEngine& primary = session_.sessionManager().dataEngine();
    DataEngine& secondary = manager_.secondaryEngineForTests();

    // Lockstep dataset on both engines with the SAME id, as startSession sets up.
    const auto time_domain = primary.createTimeDomain("[stream] tick");
    ASSERT_TRUE(time_domain.has_value()) << time_domain.error();
    ASSERT_TRUE(secondary.createTimeDomain("[stream] tick", *time_domain).has_value());
    const auto dataset =
        primary.createDataset(DatasetDescriptor{.source_name = "[stream] tick", .time_domain_id = *time_domain});
    ASSERT_TRUE(dataset.has_value()) << dataset.error();
    dataset_id_ = static_cast<DatasetId>(*dataset);
    ASSERT_TRUE(secondary
                    .createDataset(
                        DatasetDescriptor{.source_name = "[stream] tick", .time_domain_id = *time_domain}, dataset_id_)
                    .has_value());

    host_ = std::make_unique<DataSourceRuntimeHost>(
        primary, extensions_, dataset_id_, PJ_data_source_handle_t{static_cast<uint32_t>(dataset_id_)},
        session_.sessionManager().objectStore(), "ingest_tick_source", /*parser_registrar=*/nullptr,
        &manager_.secondaryStoreForTests(), &secondary, /*library_keepalive=*/nullptr);
    ASSERT_TRUE(host_->registerServices(registry_).has_value());
    sdk::ServiceRegistry services(registry_.view());
    auto writer_or = services.require<sdk::SourceWriteHostService>();
    ASSERT_TRUE(writer_or.has_value()) << writer_or.error();
    writer_ = *writer_or;

    topic_a_ = *writer_.ensureTopic("a");
    field_a_ = *writer_.ensureField(topic_a_, "v", PrimitiveType::kFloat64);
    engine_writer_ = std::make_unique<DataWriter>(primary.createWriter());
    series_b_ = *engine_writer_->registerScalarSeries(dataset_id_, "b", NumericType::kFloat64);

    writeA(1, 1.0);
    commitB(1, 1.0);
    DataProcessorService& processors = session_.sessionManager().dataProcessorService();
    const auto negate_a = processors.upsertTransform("pluginA", "negate", {"a"}, {"a_neg"}, kNegateSource, "{}");
    ASSERT_TRUE(negate_a.has_value()) << negate_a.error();
    const auto negate_b = processors.upsertTransform("pluginB", "negate", {"b"}, {"b_neg"}, kNegateSource, "{}");
    ASSERT_TRUE(negate_b.has_value()) << negate_b.error();
    a_neg_ = negate_a->output_topic_ids.at(0);
    b_neg_ = negate_b->output_topic_ids.at(0);
    ASSERT_EQ(rowCount(primary, a_neg_), 1U);
    ASSERT_EQ(rowCount(primary, b_neg_), 1U);
  }

  void writeA(int64_t timestamp_ns, double value) {
    ASSERT_TRUE(writer_.appendBoundRecord(topic_a_, timestamp_ns, {{.field = field_a_, .value = value}}).has_value());
    host_->flushPending();
  }

  void commitB(int64_t timestamp_ns, double value) {
    engine_writer_->appendScalar(series_b_, timestamp_ns, value);
    session_.sessionManager().dataEngine().commitChunks(engine_writer_->flushAll());
  }

  [[nodiscard]] uint64_t primaryRows(TopicId topic_id) {
    return rowCount(session_.sessionManager().dataEngine(), topic_id);
  }

  AppSession session_;
  ExtensionCatalogService extensions_{QString{}};
  StreamingSourceManager manager_{
      session_.sessionManager(), extensions_, session_.catalogModel(), session_.topicDemandTracker(),
      /*dialog_parent=*/nullptr};
  DatasetId dataset_id_{0};
  std::unique_ptr<DataSourceRuntimeHost> host_;
  ServiceRegistryBuilder registry_;
  sdk::SourceWriteHostView writer_;
  sdk::TopicHandle topic_a_;
  sdk::FieldHandle field_a_;
  std::unique_ptr<DataWriter> engine_writer_;
  ScalarSeriesHandle series_b_{};
  TopicId a_neg_{0};
  TopicId b_neg_{0};
};

TEST_F(StreamingIngestTickTest, ATickAdvancesProcessorsOverEveryTopicOfTheDataset) {
  writeA(2, 2.0);
  commitB(2, 2.0);

  manager_.ingestTickForTests(dataset_id_);

  EXPECT_EQ(primaryRows(a_neg_), 2U);
  EXPECT_EQ(primaryRows(b_neg_), 2U) << "a row committed outside the write hosts must still reach its processor";
}

TEST_F(StreamingIngestTickTest, ATickWithNothingNewLeavesTheOutputsAlone) {
  writeA(2, 2.0);
  manager_.ingestTickForTests(dataset_id_);
  ASSERT_EQ(primaryRows(a_neg_), 2U);

  manager_.ingestTickForTests(dataset_id_);
  manager_.ingestTickForTests(dataset_id_);

  EXPECT_EQ(primaryRows(a_neg_), 2U);
  EXPECT_EQ(primaryRows(b_neg_), 1U);
}

// The announcement names every topic of the dataset, quiet ones and the
// processors' own outputs included: nothing else tells a plot of a filtered
// curve, or a topic a retention trim moved, to refresh.
TEST_F(StreamingIngestTickTest, TheIngestAnnouncementNamesEveryTopicOfTheDataset) {
  std::optional<QVector<TopicId>> announced;
  std::optional<bool> announced_live;
  QObject::connect(
      &session_.sessionManager(), &SessionManager::samplesIngested, &manager_,
      [&](const QVector<TopicId>& ids, bool live) {
        announced = ids;
        announced_live = live;
      });
  writeA(2, 2.0);

  manager_.ingestTickForTests(dataset_id_);

  ASSERT_TRUE(announced.has_value());
  for (const TopicId topic_id : {topic_a_.id, series_b_.topic_id, a_neg_, b_neg_}) {
    EXPECT_TRUE(announced->contains(topic_id)) << "topic " << topic_id << " missing from the announcement";
  }
  EXPECT_EQ(announced_live, std::optional<bool>{true});
}

// One budget for all object topics: a topic may use what the others leave, live and while paused, and the resume trims
// the merged history.
TEST_F(StreamingIngestTickTest, ObjectTopicsShareOneMemoryBudget) {
  ObjectStore& primary = session_.sessionManager().objectStore();
  ObjectStore& paused = manager_.secondaryStoreForTests();
  const auto add = [this](ObjectStore& store, const char* name, ObjectTopicId id = {}) {
    return *store.registerTopic({.dataset_id = dataset_id_, .topic_name = name, .metadata_json = "{}"}, id);
  };
  const ObjectTopicId cloud = add(primary, "cloud");
  const ObjectTopicId image = add(primary, "image");
  add(paused, "cloud", cloud);
  add(paused, "image", image);
  const auto push = [&](ObjectStore& store, int64_t first, int64_t last) {
    for (int64_t t = first; t <= last; ++t) {
      ASSERT_TRUE(store.pushOwned(cloud, t, std::vector<uint8_t>(90)).has_value());
      ASSERT_TRUE(store.pushOwned(image, t, std::vector<uint8_t>(10)).has_value());
    }
  };
  manager_.setObjectMemoryBudget(500);

  push(primary, 1, 10);
  manager_.ingestTickForTests(dataset_id_);
  EXPECT_EQ(primary.memoryUsage(cloud), 450U);
  EXPECT_EQ(primary.memoryUsage(image), 50U);

  manager_.onPauseToggled(true);
  push(paused, 11, 20);
  manager_.ingestTickForTests(dataset_id_);
  EXPECT_EQ(primary.timeRange(cloud), (std::pair<Timestamp, Timestamp>{6, 10})) << "the frozen view stays";
  EXPECT_EQ(paused.timeRange(cloud), (std::pair<Timestamp, Timestamp>{16, 20}));

  manager_.onPauseToggled(false);
  EXPECT_EQ(primary.timeRange(cloud), (std::pair<Timestamp, Timestamp>{16, 20}));
  EXPECT_EQ(primary.timeRange(image), (std::pair<Timestamp, Timestamp>{16, 20}));
}

// While paused the writes land in the secondary engine: the tick advances no
// processor and announces the ingest as not live.
TEST_F(StreamingIngestTickTest, APausedTickAdvancesNoProcessor) {
  manager_.onPauseToggled(true);
  manager_.applyWriteTargetsForCurrentPauseState(*host_);
  std::optional<bool> announced_live;
  QObject::connect(
      &session_.sessionManager(), &SessionManager::samplesIngested, &manager_,
      [&](const QVector<TopicId>&, bool live) { announced_live = live; });
  writeA(2, 2.0);
  commitB(2, 2.0);

  manager_.ingestTickForTests(dataset_id_);

  EXPECT_EQ(primaryRows(a_neg_), 1U);
  EXPECT_EQ(primaryRows(b_neg_), 1U);
  EXPECT_EQ(announced_live, std::optional<bool>{false});
}

// A stream that ended during the pause has no session at the resume. Its paused rows merge with the same catch-up:
// its processors see them, and the announcement names its topics as the stream's last live tick would have.
TEST_F(StreamingIngestTickTest, AResumeCatchesUpADatasetWhoseStreamHasNoSession) {
  manager_.onPauseToggled(true);
  manager_.applyWriteTargetsForCurrentPauseState(*host_);
  writeA(2, 2.0);
  manager_.ingestTickForTests(dataset_id_);
  ASSERT_EQ(primaryRows(a_neg_), 1U);
  std::optional<QVector<TopicId>> announced;
  std::optional<bool> announced_live;
  QObject::connect(
      &session_.sessionManager(), &SessionManager::samplesIngested, &manager_,
      [&](const QVector<TopicId>& ids, bool live) {
        announced = ids;
        announced_live = live;
      });

  manager_.onPauseToggled(false);

  EXPECT_EQ(primaryRows(topic_a_.id), 2U) << "the paused row did not merge";
  EXPECT_EQ(primaryRows(a_neg_), 2U) << "the paused row never reached its processor";
  ASSERT_TRUE(announced.has_value()) << "the merged rows were not announced";
  for (const TopicId topic_id : {topic_a_.id, a_neg_}) {
    EXPECT_TRUE(announced->contains(topic_id)) << "topic " << topic_id << " missing from the announcement";
  }
  EXPECT_EQ(announced_live, std::optional<bool>{true}) << "follow-live consumers, the TF drain among them, skip it";
}

// Paused rows of a dataset the main store no longer lists (an ended stream's id that a merge consumed) have nowhere to
// merge: the resume announces nothing for it, and the dataset does not turn live.
TEST_F(StreamingIngestTickTest, AResumeSkipsPausedRowsOfADatasetTheMainStoreNoLongerLists) {
  manager_.onPauseToggled(true);
  manager_.applyWriteTargetsForCurrentPauseState(*host_);
  writeA(2, 2.0);
  ASSERT_TRUE(session_.sessionManager().removeDataset(dataset_id_));
  int announcements = 0;
  QObject::connect(
      &session_.sessionManager(), &SessionManager::samplesIngested, &manager_,
      [&announcements](const QVector<TopicId>&, bool) { ++announcements; });

  manager_.onPauseToggled(false);

  EXPECT_EQ(announcements, 0) << "the resume announced a dataset that is gone";
  EXPECT_FALSE(session_.sessionManager().isLive(dataset_id_)) << "a dataset that is gone turned live";
}

// Trashing a stream's object topic while paused evicts it from the main store (MainWindow::onCatalogTrashRequested
// calls SessionManager::evictObjectTopics). The pause buffer drops the paused twin at once, and the resume still merges
// the other topics' entries: ObjectStore::flushTo refuses as a whole when one topic has no destination, so a twin left
// behind made every later resume merge no object entry of any stream.
TEST_F(StreamingIngestTickTest, AResumeAfterAPausedObjectTopicWasTrashedMergesTheOtherTopics) {
  ObjectStore& primary = session_.sessionManager().objectStore();
  ObjectStore& paused = manager_.secondaryStoreForTests();
  for (ObjectStore* store : {&primary, &paused}) {
    for (const char* name : {"cloud", "image"}) {
      ASSERT_TRUE(
          store->findOrRegisterTopic({.dataset_id = dataset_id_, .topic_name = name, .metadata_json = {}}).has_value());
    }
  }
  manager_.onPauseToggled(true);
  manager_.applyWriteTargetsForCurrentPauseState(*host_);
  for (const char* name : {"cloud", "image"}) {
    ASSERT_TRUE(paused.pushOwned(*paused.findTopic(dataset_id_, name), 10, {1, 2, 3}).has_value());
  }
  session_.sessionManager().evictObjectTopics({*primary.findTopic(dataset_id_, "cloud")});
  // At once, not at the resume: the runtime audit runs at an MCP reply or a stream's end while still paused.
  EXPECT_TRUE(manager_.pauseBufferViolations().isEmpty()) << manager_.pauseBufferViolations().join(u'\n').toStdString();
  EXPECT_FALSE(paused.findTopic(dataset_id_, "cloud").has_value()) << "the evicted topic's paused twin stayed";

  manager_.onPauseToggled(false);

  const auto image = primary.findTopic(dataset_id_, "image");
  ASSERT_TRUE(image.has_value());
  EXPECT_EQ(primary.entryCount(*image), 1U) << "the paused entry of a topic still in the main store did not merge";
  EXPECT_TRUE(manager_.pauseBufferViolations().isEmpty()) << manager_.pauseBufferViolations().join(u'\n').toStdString();
}

// The merged rows are trimmed to the retention window too, as the stream's ticks would have trimmed them had it never
// paused. The fixture's first row is at 1 ns, so a paused row 2 s later leaves it outside a 1 s window.
TEST_F(StreamingIngestTickTest, AResumeTrimsTheMergedRowsOfADatasetWhoseStreamHasNoSession) {
  manager_.onBufferChanged(1);
  manager_.onPauseToggled(true);
  manager_.applyWriteTargetsForCurrentPauseState(*host_);
  constexpr int64_t kTwoSecondsNs = 2'000'000'000;
  writeA(kTwoSecondsNs, 2.0);
  manager_.ingestTickForTests(dataset_id_);
  ASSERT_EQ(primaryRows(topic_a_.id), 1U);

  manager_.onPauseToggled(false);

  const auto merged = DataReader(session_.sessionManager().dataEngine()).getMetadata(topic_a_.id);
  ASSERT_TRUE(merged.has_value());
  EXPECT_EQ(merged->time_range_max, kTwoSecondsNs) << "the paused row did not merge";
  EXPECT_EQ(merged->total_row_count, 1U) << "the row older than the window outlived the resume";
}

// A scripted TF over a streamed input keeps only the stream's retention window, as the input does: its object topic
// holds the whole timeline it materializes, so without the window it grows for as long as the stream runs.
TEST_F(StreamingIngestTickTest, AScriptedTfOutputKeepsOnlyTheStreamWindow) {
  manager_.onBufferChanged(1);
  RecipeGraph::Recipe recipe;
  recipe.owner_plugin = "test";
  recipe.user_id = "mount";
  recipe.language = "luau";
  recipe.inputs = {"b"};
  recipe.outputs = {{"tf", scripting::OutputType::kObject, sdk::BuiltinObjectType::kFrameTransforms}};
  recipe.script =
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'drone', translation = {inputs.b, 0, 0}}:finish() }";
  const std::string key = recipe.key();
  OnDemandService& on_demand = session_.sessionManager().onDemandService();
  ASSERT_TRUE(on_demand.install(std::move(recipe)).has_value());

  constexpr int64_t kStepNs = 100'000'000;  // 10 Hz over 6 s against a 1 s window
  for (int step = 1; step <= 60; ++step) {
    commitB(step * kStepNs, static_cast<double>(step));
    manager_.ingestTickForTests(dataset_id_);
    test::pumpUntil([&] { return on_demand.transforms().state(key).value_or(TfRunner::State{}).complete; }, 5000);
  }

  const std::vector<ObjectTopicId> topics = on_demand.topicsOf(key);
  ASSERT_EQ(topics.size(), 1U);
  ObjectStore& store = session_.sessionManager().objectStore();
  ASSERT_GT(store.entryCount(topics.front()), 0U) << "the scripted TF materialized nothing";
  EXPECT_LE(store.entryCount(topics.front()), 12U) << "entries older than the 1 s stream window outlived it";
}

// A real AppSession whose on-demand runs are `test::FakeRun`'s, with the dataset `log` (object topics `cloud` and
// `lidar`, entries at 5, 10 and 20 s) mirrored into the pause store the way a stream's dataset is. No session: the
// stream it stands for ended.
struct ResumeSeriesFixture : test::OnDemandSessionFixture {
  ResumeSeriesFixture() {
    lidar = addCloudTopic(ds, "lidar", {5 * test::kSec, 10 * test::kSec, 20 * test::kSec});
    ObjectStore& paused = streams.secondaryStoreForTests();
    EXPECT_TRUE(paused.registerTopic({ds, "cloud", test::kCloudMetadata}, cloud).has_value());
    EXPECT_TRUE(paused.registerTopic({ds, "lidar", test::kCloudMetadata}, lidar).has_value());
    streams.onBufferChanged(3600);  // no retention trim: it would move the series topic and replay the series
  }
  ~ResumeSeriesFixture() {
    fake.allow(1 << 20);  // a gated run left waiting must not hold the pool's join
  }

  void pushPaused(ObjectTopicId topic, Timestamp t) {
    EXPECT_TRUE(streams.secondaryStoreForTests().pushOwned(topic, t, test::canonicalCloud(4)).has_value());
  }
  // A live tick of `ds`, announced as the poll announces it.
  void tick() {
    const std::vector<TopicId> topics = manager.createReader().listTopics(ds);
    manager.notifyIngest(QVector<TopicId>(topics.begin(), topics.end()), /*live=*/true, ds);
    settle();
  }
  bool waitComplete(const std::string& key) {
    const auto done = [&] {
      const auto state = manager.onDemandService().series().state(key);
      return state && state->complete && !state->replaying;
    };
    test::pumpUntil(done, 5000);
    return done();
  }
  // Query times the fake ran at, in order of completion.
  [[nodiscard]] std::vector<Timestamp> runs() const {
    std::vector<Timestamp> times;
    for (const test::FakeRun::Record& record : fake.records()) {
      times.push_back(record.query_time);
    }
    return times;
  }

  ExtensionCatalogService extensions{QString{}};
  StreamingSourceManager streams{
      manager, extensions, session.catalogModel(), session.topicDemandTracker(), /*dialog_parent=*/nullptr};
  ObjectTopicId lidar{};
};

// A series over a stream that ends while paused computed up to the pause, and the end, while paused, finished it
// there. The resume merges the paused entries and replays the stream's last live tick, then its end: the series runs
// at the merged instant both inputs reached (28 s) and at the tail only an end computes (30 s).
TEST(StreamingResumeSeriesTest, AResumeExtendsTheSeriesOfAStreamThatEndedWhilePaused) {
  ResumeSeriesFixture fx;
  constexpr Timestamp kSec = test::kSec;
  fx.tick();
  fx.install(
      test::onDemandRecipe(
          "ser", {"cloud", "lidar"}, {{"n", scripting::OutputType::kNumber, sdk::BuiltinObjectType::kNone}}));
  fx.display("owner/ser");
  ASSERT_TRUE(fx.waitComplete("owner/ser"));
  ASSERT_EQ(fx.runs(), (std::vector<Timestamp>{5 * kSec, 10 * kSec, 20 * kSec}));

  fx.streams.onPauseToggled(true);
  fx.pushPaused(fx.cloud, 30 * kSec);
  fx.pushPaused(fx.lidar, 28 * kSec);
  fx.manager.notifyStreamEnded(fx.ds);  // as MainWindow does on streamStopped
  fx.settle();
  ASSERT_EQ(fx.runs().size(), 3U) << "the paused entries are not in the store the series reads";

  fx.streams.onPauseToggled(false);

  ASSERT_TRUE(fx.waitComplete("owner/ser"));
  EXPECT_EQ(fx.runs(), (std::vector<Timestamp>{5 * kSec, 10 * kSec, 20 * kSec, 28 * kSec, 30 * kSec}));
}

}  // namespace
}  // namespace PJ
