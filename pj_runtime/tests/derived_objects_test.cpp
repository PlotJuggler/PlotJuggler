// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// Derived-recipe layout persistence without MainWindow: one restore orders the
// engines whatever the document order, save -> restore -> save keeps the
// <data_processors> block byte for byte, and a restore leaves a marker rule it
// does not change alone.

#include <gtest/gtest.h>

#include <QDomDocument>
#include <QTemporaryDir>
#include <QThread>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "event_pump_test_utils.h"
#include "marker_test_utils.h"
#include "pj_base/builtin/plot_markers.hpp"
#include "pj_datastore/query.hpp"
#include "pj_datastore/topic_storage.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DerivedObjects.h"
#include "pj_runtime/SessionManager.h"
#include "pj_scripting/filter_catalogue.h"
#include "pj_scripting/script_engine.h"

using namespace Qt::StringLiterals;

namespace PJ {
namespace {

constexpr Timestamp kSecond = 1'000'000'000LL;

constexpr const char* kAbsoluteSrc = R"LUAU(
return { { id="absolute", name="Absolute", output="same",
  create = function(p) return { calculate = function(t, v) return math.abs(v) end } end } }
)LUAU";

// A transform class whose id is `id`, multiplying its input by 10.
std::string times10(const std::string& id) {
  return "-- pj-script: luau\nreturn { id=\"" + id + "\", name=\"" + id +
         "\", output=\"same\",\n"
         "  create = function(p) return { calculate = function(t, v) return v * 10.0 end } end }\n";
}

// One marker per sample of `series_name`, valued like the sample.
std::string markerPerSample(const std::string& series_name) {
  return "local s = series(\"" + series_name +
         "\")\n"
         "for i = 0, s:size() - 1 do createMarker(s:at(i).t, s:at(i).v, {label=\"x\"}) end\n";
}

// An AppSession (it installs the catalog-backed series resolver marker rules read
// through) holding one file dataset with a five-sample /imu series.
class Session {
 public:
  Session() : app_(extensions_dir_.path()) {
    SessionManager& session = app_.sessionManager();
    auto catalogue = std::make_shared<scripting::FilterCatalogue>(scripting::makeLuauEngine());
    EXPECT_TRUE(catalogue->addBundledSource(kAbsoluteSrc, "bundled").has_value());
    session.dataProcessorService().setFilterCatalogue(catalogue);
    dataset_ = *session.dataEngine().createDataset(DatasetDescriptor{.source_name = "run.mcap"});
    DataWriter writer = session.dataEngine().createWriter();
    auto handle = writer.registerScalarSeries(dataset_, "/imu", NumericType::kFloat64);
    EXPECT_TRUE(handle.has_value());
    imu_ = handle->topic_id;
    for (int index = 0; index < 5; ++index) {
      writer.appendScalar(*handle, (index + 1) * kSecond, static_cast<double>(index - 2));
    }
    EXPECT_FALSE(session.commitChunks(writer.flushAll()).empty());
    session.setDatasetSourcePath(dataset_, u"/data/run.mcap"_s);
    app_.catalogModel().rebuildFromDatastore();
  }

  [[nodiscard]] DerivedObjects derived() {
    return DerivedObjects(app_.sessionManager(), app_.catalogModel());
  }
  [[nodiscard]] SessionManager& session() {
    return app_.sessionManager();
  }
  [[nodiscard]] AppSession& app() {
    return app_;
  }
  [[nodiscard]] DatasetId dataset() const {
    return dataset_;
  }
  [[nodiscard]] TopicId imu() const {
    return imu_;
  }

  // A second file dataset `source` (path "/data/<source>") holding one scalar `topic`; no rows registers the topic
  // only.
  std::pair<DatasetId, TopicId> addDataset(
      const std::string& source, std::string_view topic, const std::vector<std::pair<Timestamp, double>>& rows) {
    DataEngine& engine = session().dataEngine();
    const DatasetId dataset = *engine.createDataset(DatasetDescriptor{.source_name = source});
    DataWriter writer = engine.createWriter();
    auto handle = writer.registerScalarSeries(dataset, topic, NumericType::kFloat64);
    EXPECT_TRUE(handle.has_value());
    for (const auto& [timestamp, value] : rows) {
      writer.appendScalar(*handle, timestamp, value);
    }
    (void)session().commitChunks(writer.flushAll());
    session().setDatasetSourcePath(dataset, QString::fromStdString("/data/" + source));
    app_.catalogModel().rebuildFromDatastore();
    return {dataset, handle->topic_id};
  }

  // Lists the transform outputs created since the last rebuild (marker rules resolve
  // their inputs through the catalog).
  void rebuildCatalog() {
    app_.catalogModel().rebuildFromDatastore();
  }

  // Adds a one-sample `topic` to the dataset (a new topic, so /imu keeps its rows).
  void addTopic(std::string_view topic) {
    addTopic(topic, {{6 * kSecond, 1.0}});
  }

  void addTopic(std::string_view topic, const std::vector<std::pair<Timestamp, double>>& rows) {
    DataWriter writer = session().dataEngine().createWriter();
    auto handle = writer.registerScalarSeries(dataset_, topic, NumericType::kFloat64);
    ASSERT_TRUE(handle.has_value());
    for (const auto& [timestamp, value] : rows) {
      writer.appendScalar(*handle, timestamp, value);
    }
    ASSERT_FALSE(session().commitChunks(writer.flushAll()).empty());
    app_.catalogModel().rebuildFromDatastore();
  }

  // The values of the session's one transform output, in time order.
  [[nodiscard]] std::vector<double> transformValues() {
    const std::vector<DataProcessorService::TransformRecipe> recipes =
        session().dataProcessorService().transformRecipes();
    if (recipes.size() != 1 || recipes.front().output_topic_ids.size() != 1) {
      ADD_FAILURE() << "expected the one transform with one output";
      return {};
    }
    return topicValues(recipes.front().output_topic_ids.front());
  }

  // The values of a scalar topic, in time order.
  [[nodiscard]] std::vector<double> topicValues(TopicId topic) {
    std::vector<double> out;
    DataEngine& engine = session().dataEngine();
    const auto lock = engine.lockEngine();
    const TopicStorage* storage = engine.getTopicStorage(topic);
    if (storage == nullptr) {
      ADD_FAILURE() << "topic " << topic << " has no storage";
      return out;
    }
    auto cursor = rangeQuery(storage->sealedChunks(), 0, std::numeric_limits<Timestamp>::max());
    cursor.forEach([&](const SampleRow& row) { out.push_back(row.chunk->readNumericAsDouble(0, row.row_index)); });
    return out;
  }

  // The values of the markers published under `output` on this dataset.
  [[nodiscard]] std::vector<double> markerValues(const std::string& output) {
    std::vector<double> values;
    for (const sdk::PlotMarker& marker : test::readMarkerUnion(session().objectStore(), dataset_, output).markers) {
      values.push_back(marker.value_low);
    }
    return values;
  }

 private:
  QTemporaryDir extensions_dir_;
  AppSession app_;
  DatasetId dataset_ = 0;
  TopicId imu_ = 0;
};

QDomDocument parseXml(const QString& xml) {
  QDomDocument doc;
  EXPECT_TRUE(static_cast<bool>(doc.setContent(xml)));
  return doc;
}

QByteArray savedBlock(DerivedObjects derived) {
  QDomDocument doc;
  QDomElement root = doc.createElement(u"root"_s);
  doc.appendChild(root);
  root.appendChild(derived.save(doc, SnapshotScope::kFull));
  return doc.toByteArray(2);
}

// The live recipes saved as a snapshot document, in the scope `intent` restores.
QDomDocument snapshotOf(DerivedObjects derived, RestoreIntent intent) {
  QDomDocument doc;
  QDomElement root = doc.createElement(u"root"_s);
  doc.appendChild(root);
  root.appendChild(
      derived.save(doc, intent == RestoreIntent::kHistory ? SnapshotScope::kHistory : SnapshotScope::kFull));
  return doc;
}

// Parses and restores `doc`, failing the test on any diagnostic.
void restoreCleanly(DerivedObjects derived, const QDomDocument& doc, RestoreIntent intent) {
  const DerivedRestoreReport report = derived.restore(derived.parse(doc.documentElement(), intent));
  EXPECT_TRUE(report.restored_all);
  for (const DerivedDiagnostic& diagnostic : report.diagnostics) {
    ADD_FAILURE() << diagnostic.id << ": " << diagnostic.message.toStdString();
  }
}

// A rule on "scaled/value", the output of the transform "tool/scale".
BatchEngine::GeneratorRecipe scaledRule(DatasetId dataset) {
  BatchEngine::GeneratorRecipe rule;
  rule.id = "tool/rule";
  rule.dataset_id = dataset;
  rule.inputs = {"scaled/value"};
  rule.outputs = {"scaled_markers"};
  rule.script = markerPerSample("scaled/value");
  return rule;
}

// A transform class whose id is `id`, multiplying its input by 100.
std::string times100(const std::string& id) {
  std::string script = times10(id);
  script.replace(script.find("v * 10.0"), 8, "v * 100.0");
  return script;
}

// The generator comes first in the document, before the filter on the transform
// output it reads and before that transform; one restore still brings back all
// three, the rule reading the transform's output.
TEST(DerivedObjectsTest, DerivedRestoreOrdersAcrossEngines) {
  Session fixture;
  const QDomDocument doc = parseXml(
      uR"(<root><data_processors>
  <generator id="tool/rule" language="luau" all_datasets="0" dataset_source="run.mcap">
    <input name="scaled/value"/>
    <output name="scaled_markers"/>
    <script><![CDATA[)"_s +
      QString::fromStdString(markerPerSample("scaled/value")) +
      uR"(]]></script>
  </generator>
  <processor input_topic="scaled" input_field="value" input_dataset_source="run.mcap" processor_id="absolute" output_name="scaled_abs"><![CDATA[{}]]></processor>
  <transform owner_plugin="tool" id="scale" backend="luau" api_version="1">
    <input name="/imu"/>
    <output name="scaled"/>
    <script><![CDATA[)"_s +
      QString::fromStdString(times10("scale")) +
      uR"(]]></script>
  </transform>
</data_processors></root>)"_s);

  DerivedObjects derived = fixture.derived();
  DerivedSnapshot snapshot = derived.parse(doc.documentElement(), RestoreIntent::kReplace);
  EXPECT_TRUE(snapshot.diagnostics.empty());
  ASSERT_FALSE(derived.refusal(snapshot).has_value());
  const DerivedRestoreReport report = derived.restore(std::move(snapshot));
  // A layout load waits a bounded time for a rule; let a slow first run publish.
  test::pumpUntil([&] { return !fixture.session().batchEngine().isRunning("tool/rule"); }, 10'000);

  EXPECT_TRUE(report.restored_all);
  for (const DerivedDiagnostic& diagnostic : report.diagnostics) {
    ADD_FAILURE() << diagnostic.id << ": " << diagnostic.message.toStdString();
  }
  EXPECT_TRUE(fixture.session().dataProcessorService().isTransformLive("tool/scale"));
  EXPECT_TRUE(fixture.session().dataProcessorService().isFilterLive(fixture.dataset(), "scaled_abs"));
  const std::vector<BatchEngine::GeneratorRecipe> generators = fixture.session().batchEngine().recipes();
  ASSERT_EQ(generators.size(), 1U);
  EXPECT_EQ(generators.front().dataset_id, fixture.dataset());
  EXPECT_EQ(fixture.markerValues("scaled_markers"), (std::vector<double>{-20.0, -10.0, 0.0, 10.0, 20.0}))
      << "the rule ran over the transform's output, not before it existed";
}

// Every attribute the format carries (filter params and embedded source, transform
// bindings and params, a history-exempt transform, generator window, declared input,
// params and exemption) survives save -> restore into a fresh session -> save.
TEST(DerivedObjectsTest, RoundTripKeepsTheLayoutFormat) {
  QByteArray first_save;
  {
    Session source;
    SessionManager& session = source.session();
    DataProcessorService& processors = session.dataProcessorService();
    ASSERT_TRUE(processors.applyFilter(source.imu(), source.dataset(), "absolute", "imu_abs").has_value());
    ASSERT_TRUE(
        processors.upsertTransform("tool", "scale", {"/imu"}, {"scaled"}, times10("scale"), R"({"k":1})").has_value());
    ASSERT_TRUE(processors
                    .upsertTransform(
                        "assistant", "again", {"scaled"}, {"scaled_twice"}, times10("again"), "{}",
                        /*ephemeral=*/false, /*input_column_index=*/0, /*history_exempt=*/true)
                    .has_value());
    BatchEngine::GeneratorRecipe rule;
    rule.id = "tool/rule";
    rule.dataset_id = source.dataset();
    rule.inputs = {"/imu/value"};
    rule.declared_inputs = {"run.mcap:/imu/value"};
    rule.outputs = {"imu_markers"};
    rule.script = markerPerSample("run.mcap:/imu/value");
    rule.params_json = R"({"threshold":1.5})";
    rule.window = std::pair<Timestamp, Timestamp>{2 * kSecond, 4 * kSecond};
    rule.history_exempt = true;
    ASSERT_TRUE(session.batchEngine().upsertGenerator(rule).has_value());
    first_save = savedBlock(source.derived());
  }
  ASSERT_TRUE(first_save.contains("window_start_ns"));
  ASSERT_TRUE(first_save.contains("source_fallback"));

  Session target;
  DerivedObjects derived = target.derived();
  QDomDocument doc;
  ASSERT_TRUE(static_cast<bool>(doc.setContent(first_save)));
  const DerivedRestoreReport report = derived.restore(derived.parse(doc.documentElement(), RestoreIntent::kReplace));
  EXPECT_TRUE(report.restored_all);
  EXPECT_TRUE(report.diagnostics.empty());

  EXPECT_EQ(savedBlock(target.derived()), first_save);
}

// The same filters and transforms save the same bytes whatever order they were created in, so save, load and save is a
// fixpoint: a load creates them in the saved order.
TEST(DerivedObjectsTest, SaveOrderDoesNotDependOnCreationOrder) {
  const auto saved = [](bool reversed) {
    Session fixture;
    DataProcessorService& processors = fixture.session().dataProcessorService();
    std::vector<std::string> names = {"first", "second", "third"};
    if (reversed) {
      std::ranges::reverse(names);
    }
    for (const std::string& name : names) {
      EXPECT_TRUE(processors.applyFilter(fixture.imu(), fixture.dataset(), "absolute", name + "_abs").has_value());
      EXPECT_TRUE(
          processors.upsertTransform("tool", name, {"/imu"}, {name + "_scaled"}, times10(name), "{}").has_value());
    }
    // A second file with the same series: the same filter on both shares its output name.
    DataEngine& engine = fixture.session().dataEngine();
    const DatasetId other = *engine.createDataset(DatasetDescriptor{.source_name = "other.mcap"});
    DataWriter writer = engine.createWriter();
    auto other_imu = writer.registerScalarSeries(other, "/imu", NumericType::kFloat64);
    EXPECT_TRUE(other_imu.has_value());
    writer.appendScalar(*other_imu, kSecond, 1.0);
    EXPECT_FALSE(fixture.session().commitChunks(writer.flushAll()).empty());
    fixture.session().setDatasetSourcePath(other, u"/data/other.mcap"_s);
    fixture.rebuildCatalog();

    std::vector<std::pair<TopicId, DatasetId>> inputs = {
        {fixture.imu(), fixture.dataset()}, {other_imu->topic_id, other}};
    if (reversed) {
      std::ranges::reverse(inputs);
    }
    for (const auto& [topic, dataset] : inputs) {
      EXPECT_TRUE(processors.applyFilter(topic, dataset, "absolute", "imu_abs").has_value());
    }
    return savedBlock(fixture.derived());
  };
  EXPECT_EQ(saved(false), saved(true));
}

// The join policy travels in the class source: a transform that declares join = "hold" joins that way again after a
// layout, and one without the field (every layout written before the field existed) still joins on equal timestamps.
TEST(DerivedObjectsTest, JoinPolicySurvivesTheLayout) {
  const auto sum = [](const std::string& join_field) {
    return "-- pj-script: luau\nreturn { id=\"sum\", name=\"sum\", " + join_field +
           "\n  create = function(p) return { calculate = function(t, a, b) return a + b end } end }\n";
  };
  // /imu holds -2..2 at 1..5 s; /slow has no timestamp in common with it.
  const std::vector<std::pair<Timestamp, double>> slow{{3 * kSecond / 2, 10.0}, {7 * kSecond / 2, 20.0}};
  const auto round_trip = [&](const std::string& join_field, const std::vector<double>& expected) {
    QByteArray saved;
    {
      Session source;
      source.addTopic("/slow", slow);
      ASSERT_TRUE(source.session()
                      .dataProcessorService()
                      .upsertTransform("tool", "sum", {"/imu", "/slow"}, {"sum"}, sum(join_field), "{}")
                      .has_value());
      EXPECT_EQ(source.transformValues(), expected) << join_field;
      saved = savedBlock(source.derived());
    }
    Session target;
    target.addTopic("/slow", slow);
    restoreCleanly(target.derived(), parseXml(QString::fromUtf8(saved)), RestoreIntent::kReplace);
    EXPECT_EQ(target.transformValues(), expected) << join_field;
  };
  round_trip("join = \"hold\",", {9.0, 10.0, 21.0, 22.0});  // nothing at 1 s: /slow has no sample yet
  round_trip("", {});
}

// One marker per /imu sample, from the rule `tool/rule` on the fixture's dataset.
BatchEngine::GeneratorRecipe imuRule(DatasetId dataset) {
  BatchEngine::GeneratorRecipe rule;
  rule.id = "tool/rule";
  rule.dataset_id = dataset;
  rule.inputs = {"/imu/value"};
  rule.outputs = {"imu_markers"};
  rule.script = markerPerSample("/imu/value");
  return rule;
}

// `imuRule` that also reads /flag and fails once it exists, brought to its failed state:
// the first run's markers stay drawn.
BatchEngine::GeneratorRecipe ruleInError(Session& fixture) {
  BatchEngine& engine = fixture.session().batchEngine();
  BatchEngine::GeneratorRecipe rule = imuRule(fixture.dataset());
  rule.inputs.push_back("/flag/value");
  rule.script = "local flag = series(\"/flag/value\")\nif flag ~= nil then error(\"flagged\") end\n" + rule.script;
  EXPECT_TRUE(engine.upsertGenerator(rule).has_value());
  fixture.addTopic("/flag");
  engine.refresh(rule.id);
  test::pumpUntil([&] { return !engine.isRunning(rule.id); });
  EXPECT_FALSE(engine.errorOf(rule.id).empty()) << "the last run failed";
  return rule;
}

// A restore whose snapshot describes a live marker rule unchanged leaves it alone,
// under either intent: the same object topic and published entry (no tombstone, no
// republish), no run, and its coverage kept.
TEST(DerivedObjectsTest, UnchangedGeneratorKeepsItsTopicAndEntryAcrossRestore) {
  for (const RestoreIntent intent : {RestoreIntent::kReplace, RestoreIntent::kHistory}) {
    SCOPED_TRACE(intent == RestoreIntent::kReplace ? "kReplace" : "kHistory");
    Session fixture;
    BatchEngine& engine = fixture.session().batchEngine();
    const BatchEngine::GeneratorRecipe rule = imuRule(fixture.dataset());
    ASSERT_TRUE(engine.upsertGenerator(rule).has_value());
    const auto coverage = engine.coverageOf(rule.id);
    ASSERT_TRUE(coverage.has_value());
    const ObjectStore& store = fixture.session().objectStore();
    const std::optional<ObjectTopicId> topic =
        store.findTopic(fixture.dataset(), markerOwnerTopicName("imu_markers", rule.id));
    ASSERT_TRUE(topic.has_value());
    const std::optional<std::uint64_t> entry = test::ownerPublishUid(store, fixture.dataset(), "imu_markers", rule.id);
    ASSERT_TRUE(entry.has_value());

    std::atomic<int> computes{0};
    BatchEngine::setComputeThreadProbeForTest([&computes](QThread*) { ++computes; });
    restoreCleanly(fixture.derived(), snapshotOf(fixture.derived(), intent), intent);
    test::pumpFor(50);  // a run the restore started would publish here
    BatchEngine::setComputeThreadProbeForTest({});

    EXPECT_EQ(computes.load(), 0) << "an unchanged rule does not run";
    EXPECT_EQ(store.findTopic(fixture.dataset(), markerOwnerTopicName("imu_markers", rule.id)), topic);
    EXPECT_EQ(test::ownerPublishUid(store, fixture.dataset(), "imu_markers", rule.id), entry)
        << "neither tombstoned nor republished";
    EXPECT_EQ(fixture.markerValues("imu_markers"), (std::vector<double>{-2.0, -1.0, 0.0, 1.0, 2.0}));
    EXPECT_EQ(engine.coverageOf(rule.id), coverage);
  }
}

// A restore whose snapshot describes a rule unchanged keeps it as it was even when its
// last run failed: its error, its drawn markers and its coverage stay, and it does not
// run.
void expectRestoreKeepsARuleInError(RestoreIntent intent) {
  Session fixture;
  BatchEngine& engine = fixture.session().batchEngine();
  const BatchEngine::GeneratorRecipe rule = ruleInError(fixture);
  const std::string error = engine.errorOf(rule.id);
  const auto coverage = engine.coverageOf(rule.id);
  ASSERT_TRUE(coverage.has_value());
  const std::optional<std::uint64_t> entry =
      test::ownerPublishUid(fixture.session().objectStore(), fixture.dataset(), "imu_markers", rule.id);
  ASSERT_TRUE(entry.has_value());

  std::atomic<int> computes{0};
  BatchEngine::setComputeThreadProbeForTest([&computes](QThread*) { ++computes; });
  restoreCleanly(fixture.derived(), snapshotOf(fixture.derived(), intent), intent);
  test::pumpFor(50);
  BatchEngine::setComputeThreadProbeForTest({});

  EXPECT_EQ(computes.load(), 0);
  EXPECT_EQ(test::ownerPublishUid(fixture.session().objectStore(), fixture.dataset(), "imu_markers", rule.id), entry);
  EXPECT_EQ(fixture.markerValues("imu_markers"), (std::vector<double>{-2.0, -1.0, 0.0, 1.0, 2.0}));
  EXPECT_EQ(engine.errorOf(rule.id), error);
  EXPECT_EQ(engine.coverageOf(rule.id), coverage);
}

// An undo restores what the user saw, the error included.
TEST(DerivedObjectsTest, HistoryRestoreKeepsARuleInErrorAsItWas) {
  expectRestoreKeepsARuleInError(RestoreIntent::kHistory);
}

// A layout load (any kReplace restore, a workspace rollback included) describes the rule
// just as unchanged, so it neither deletes nor re-runs a rule in error.
TEST(DerivedObjectsTest, LayoutLoadKeepsARuleInErrorAsItWas) {
  expectRestoreKeepsARuleInError(RestoreIntent::kReplace);
}

// A rule the snapshot describes unchanged still runs again when the transform it
// reads changes: the old output is retired, so the kept markers would describe data
// that no longer exists.
TEST(DerivedObjectsTest, KeptGeneratorReadingAChangedTransformReruns) {
  Session fixture;
  DataProcessorService& processors = fixture.session().dataProcessorService();
  BatchEngine& engine = fixture.session().batchEngine();
  engine.setMode(BatchEngine::Mode::kManual);  // only the restore and refresh() run the rule
  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/imu"}, {"scaled"}, times100("scale"), "{}").has_value());
  fixture.rebuildCatalog();
  ASSERT_TRUE(engine.upsertGenerator(scaledRule(fixture.dataset())).has_value());
  const QDomDocument snapshot = snapshotOf(fixture.derived(), RestoreIntent::kReplace);

  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/imu"}, {"scaled"}, times10("scale"), "{}").has_value());
  engine.refresh("tool/rule");
  test::pumpUntil([&] { return !engine.isRunning("tool/rule"); });
  ASSERT_EQ(fixture.markerValues("scaled_markers"), (std::vector<double>{-20.0, -10.0, 0.0, 10.0, 20.0}));

  restoreCleanly(fixture.derived(), snapshot, RestoreIntent::kReplace);
  test::pumpUntil([&] { return !engine.isRunning("tool/rule"); });
  EXPECT_EQ(fixture.markerValues("scaled_markers"), (std::vector<double>{-200.0, -100.0, 0.0, 100.0, 200.0}));
}

// The same when the restore creates the transform the rule reads (it was removed
// after the rule last ran): the rule's markers came from an output that is gone.
TEST(DerivedObjectsTest, KeptGeneratorReadingARecreatedTransformReruns) {
  Session fixture;
  DataProcessorService& processors = fixture.session().dataProcessorService();
  BatchEngine& engine = fixture.session().batchEngine();
  engine.setMode(BatchEngine::Mode::kManual);
  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/imu"}, {"scaled"}, times10("scale"), "{}").has_value());
  fixture.rebuildCatalog();
  ASSERT_TRUE(engine.upsertGenerator(scaledRule(fixture.dataset())).has_value());
  ASSERT_EQ(fixture.markerValues("scaled_markers"), (std::vector<double>{-20.0, -10.0, 0.0, 10.0, 20.0}));
  ASSERT_TRUE(processors.removeTransform("tool/scale").has_value());
  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/imu"}, {"scaled"}, times100("scale"), "{}").has_value());
  const QDomDocument snapshot = snapshotOf(fixture.derived(), RestoreIntent::kReplace);
  ASSERT_TRUE(processors.removeTransform("tool/scale").has_value());
  fixture.rebuildCatalog();

  restoreCleanly(fixture.derived(), snapshot, RestoreIntent::kReplace);
  test::pumpUntil([&] { return !engine.isRunning("tool/rule"); });
  EXPECT_EQ(fixture.markerValues("scaled_markers"), (std::vector<double>{-200.0, -100.0, 0.0, 100.0, 200.0}));
}

// The same when the restore reinstalls a live key whose outputs were renamed: the
// rule reads a name the restore creates, while its markers came from an earlier
// output of that name.
TEST(DerivedObjectsTest, KeptGeneratorReadingAReinstalledTransformsNewOutputReruns) {
  Session fixture;
  DataProcessorService& processors = fixture.session().dataProcessorService();
  BatchEngine& engine = fixture.session().batchEngine();
  engine.setMode(BatchEngine::Mode::kManual);
  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/imu"}, {"scaled"}, times10("scale"), "{}").has_value());
  fixture.rebuildCatalog();
  ASSERT_TRUE(engine.upsertGenerator(scaledRule(fixture.dataset())).has_value());
  const QDomDocument snapshot = snapshotOf(fixture.derived(), RestoreIntent::kReplace);
  ASSERT_TRUE(processors.removeTransform("tool/scale").has_value());
  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/imu"}, {"scaled"}, times100("scale"), "{}").has_value());
  fixture.rebuildCatalog();
  engine.refresh("tool/rule");
  test::pumpUntil([&] { return !engine.isRunning("tool/rule"); });
  ASSERT_EQ(fixture.markerValues("scaled_markers"), (std::vector<double>{-200.0, -100.0, 0.0, 100.0, 200.0}));
  ASSERT_TRUE(processors.removeTransform("tool/scale").has_value());
  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/imu"}, {"renamed"}, times10("scale"), "{}").has_value());
  fixture.rebuildCatalog();

  restoreCleanly(fixture.derived(), snapshot, RestoreIntent::kReplace);
  test::pumpUntil([&] { return !engine.isRunning("tool/rule"); });
  EXPECT_EQ(fixture.markerValues("scaled_markers"), (std::vector<double>{-20.0, -10.0, 0.0, 10.0, 20.0}));
}

// A snapshot binding the restore cannot resolve is reported, also when the id's
// other binding is unchanged and stays live.
TEST(DerivedObjectsTest, UnresolvedBindingOfAKeptGeneratorIsReported) {
  Session fixture;
  BatchEngine& engine = fixture.session().batchEngine();
  BatchEngine::GeneratorRecipe rule;
  rule.id = "tool/rule";
  rule.dataset_id = fixture.dataset();
  rule.inputs = {"/imu/value"};
  rule.outputs = {"imu_markers"};
  rule.script = markerPerSample("/imu/value");
  ASSERT_TRUE(engine.upsertGenerator(rule).has_value());
  QDomDocument doc = snapshotOf(fixture.derived(), RestoreIntent::kReplace);
  // The same rule bound to a dataset this session has not loaded.
  QDomElement block = doc.documentElement().firstChildElement(u"data_processors"_s);
  QDomElement unloaded = block.firstChildElement(u"generator"_s).cloneNode().toElement();
  unloaded.setAttribute(u"dataset_id"_s, u"999"_s);
  unloaded.setAttribute(u"dataset_source"_s, u"other.mcap"_s);
  unloaded.setAttribute(u"dataset_path"_s, u"/data/other.mcap"_s);
  block.appendChild(unloaded);

  DerivedObjects derived = fixture.derived();
  const DerivedRestoreReport report = derived.restore(derived.parse(doc.documentElement(), RestoreIntent::kReplace));

  ASSERT_EQ(report.diagnostics.size(), 1U);
  EXPECT_STREQ(report.diagnostics.front().id, "generator-restore-failed");
  EXPECT_TRUE(report.diagnostics.front().message.contains(u"tool/rule"_s))
      << report.diagnostics.front().message.toStdString();
  EXPECT_NE(engine.firstBinding(rule.id), nullptr) << "the binding that resolves stays live";
}

// Each warning of a skipped entry names the element it skipped, so a caller can treat the skipped entries apart.
TEST(DerivedObjectsTest, ASkippedEntrysWarningNamesItsElement) {
  Session fixture;
  const QDomDocument doc = parseXml(
      uR"(<root><data_processors>
  <processor input_topic="/nope" input_field="value" processor_id="absolute" output_name="nope_abs"><![CDATA[{}]]></processor>
  <transform owner_plugin="tool" id="lost" backend="luau" api_version="1">
    <input name="/nope"/>
    <output name="lost"/>
    <script><![CDATA[)"_s +
      QString::fromStdString(times10("lost")) +
      uR"(]]></script>
  </transform>
</data_processors></root>)"_s);

  DerivedObjects derived = fixture.derived();
  const DerivedRestoreReport report = derived.restore(derived.parse(doc.documentElement(), RestoreIntent::kReplace));

  EXPECT_FALSE(report.restored_all);
  ASSERT_EQ(report.diagnostics.size(), 2U);
  ASSERT_EQ(report.skipped.size(), 2U);
  EXPECT_EQ(report.diagnostics[0].entry.tagName(), u"processor"_s);
  EXPECT_EQ(report.diagnostics[1].entry.tagName(), u"transform"_s);
  EXPECT_EQ(report.diagnostics[0].entry, report.skipped[0]);
  EXPECT_EQ(report.diagnostics[1].entry, report.skipped[1]);
}

// A generic layout (the generator names no dataset) with a rule that reads no series
// binds to the one loaded dataset: every dataset carries an empty input set.
TEST(DerivedObjectsTest, GenericRuleWithoutInputsBindsToTheOnlyLoadedDataset) {
  Session fixture;
  BatchEngine& engine = fixture.session().batchEngine();
  BatchEngine::GeneratorRecipe rule;
  rule.id = "tool/rule";
  rule.dataset_id = fixture.dataset();
  rule.outputs = {"constant_markers"};
  rule.script = "createMarker(1.0, 2.0, {label=\"x\"})\n";
  ASSERT_TRUE(engine.upsertGenerator(rule).has_value());
  QDomDocument doc = snapshotOf(fixture.derived(), RestoreIntent::kReplace);
  QDomElement generator =
      doc.documentElement().firstChildElement(u"data_processors"_s).firstChildElement(u"generator"_s);
  for (const QString& name : {u"dataset_id"_s, u"dataset_source"_s, u"dataset_path"_s}) {
    generator.removeAttribute(name);
  }

  restoreCleanly(fixture.derived(), doc, RestoreIntent::kReplace);

  const BatchEngine::GeneratorRecipe* bound = engine.firstBinding(rule.id);
  ASSERT_NE(bound, nullptr);
  EXPECT_EQ(bound->dataset_id, fixture.dataset());
}

// A merge folds a second file into the first. A transform, a filter and a marker rule reading the consumed file's
// series are saved bound to the merged dataset, so a layout load, which replaces the live recipes with the saved ones,
// restores each of them there.
TEST(DerivedObjectsTest, DerivedRecipesOnAMergedDatasetSurviveTheLayout) {
  Session fixture;
  SessionManager& session = fixture.session();
  DataEngine& engine = session.dataEngine();
  const DatasetId other = *engine.createDataset(DatasetDescriptor{.source_name = "other.mcap"});
  DataWriter writer = engine.createWriter();
  auto other_series = writer.registerScalarSeries(other, "/other", NumericType::kFloat64);
  ASSERT_TRUE(other_series.has_value());
  for (int index = 0; index < 3; ++index) {
    writer.appendScalar(*other_series, (10 + index) * kSecond, index + 1.0);
  }
  ASSERT_FALSE(session.commitChunks(writer.flushAll()).empty());
  session.setDatasetSourcePath(other, u"/data/other.mcap"_s);
  fixture.rebuildCatalog();
  DataProcessorService& processors = session.dataProcessorService();
  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/other"}, {"scaled"}, times10("scale"), "{}").has_value());
  ASSERT_TRUE(processors.applyFilter(other_series->topic_id, other, "absolute", "other_abs").has_value());
  BatchEngine::GeneratorRecipe rule;
  rule.id = "tool/rule";
  rule.dataset_id = other;
  rule.inputs = {"/other/value"};
  rule.outputs = {"other_markers"};
  rule.script = markerPerSample("/other/value");
  ASSERT_TRUE(session.batchEngine().upsertGenerator(rule).has_value());
  fixture.rebuildCatalog();

  ASSERT_EQ(fixture.app().mergeDatasets({fixture.dataset(), other}), fixture.dataset());
  test::pumpFor(50);  // the merge re-binds the on-demand recipes from the event loop
  ASSERT_EQ(processors.transformRecipes().size(), 1U);
  EXPECT_EQ(processors.transformRecipes().front().dataset_id, fixture.dataset()) << "the transform runs on the merge";
  EXPECT_TRUE(processors.isFilterLive(fixture.dataset(), "other_abs")) << "the filter runs on the merge";
  const QDomDocument saved = snapshotOf(fixture.derived(), RestoreIntent::kReplace);
  EXPECT_TRUE(saved.toByteArray().contains(R"(output_name="other_abs")")) << saved.toByteArray().toStdString();

  restoreCleanly(fixture.derived(), parseXml(u"<root/>"_s), RestoreIntent::kReplace);
  ASSERT_TRUE(processors.transformRecipes().empty());
  restoreCleanly(fixture.derived(), saved, RestoreIntent::kReplace);
  EXPECT_TRUE(processors.isTransformLive("tool/scale"));
  EXPECT_EQ(fixture.transformValues(), (std::vector<double>{10.0, 20.0, 30.0}));
  EXPECT_TRUE(processors.isFilterLive(fixture.dataset(), "other_abs"));
  const std::vector<BatchEngine::GeneratorRecipe> generators = session.batchEngine().recipes();
  ASSERT_EQ(generators.size(), 1U);
  EXPECT_EQ(generators.front().dataset_id, fixture.dataset());
}

// A merge interleaves the consumed rows with the anchor's: a filter and a transform the anchor already had replay over
// the merged rows, as a fresh install over them would.
TEST(DerivedObjectsTest, AnchorProcessorsReplayOverTheMergedRows) {
  Session fixture;
  SessionManager& session = fixture.session();
  DataProcessorService& processors = session.dataProcessorService();
  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/imu"}, {"scaled"}, times10("scale"), "{}").has_value());
  ASSERT_TRUE(processors.applyFilter(fixture.imu(), fixture.dataset(), "absolute", "imu_abs").has_value());
  DataEngine& engine = session.dataEngine();
  const DatasetId other = *engine.createDataset(DatasetDescriptor{.source_name = "other.mcap"});
  DataWriter writer = engine.createWriter();
  auto other_imu = writer.registerScalarSeries(other, "/imu", NumericType::kFloat64);
  ASSERT_TRUE(other_imu.has_value());
  for (const auto& [seconds, value] : {std::pair{10, -5.0}, std::pair{11, 6.0}, std::pair{12, -7.0}}) {
    writer.appendScalar(*other_imu, seconds * kSecond, value);
  }
  ASSERT_FALSE(session.commitChunks(writer.flushAll()).empty());
  session.setDatasetSourcePath(other, u"/data/other.mcap"_s);
  fixture.rebuildCatalog();

  ASSERT_EQ(fixture.app().mergeDatasets({fixture.dataset(), other}), fixture.dataset());
  test::pumpFor(50);
  EXPECT_EQ(fixture.transformValues(), (std::vector<double>{-20, -10, 0, 10, 20, -50, 60, -70}));
  const std::vector<DataProcessorService::FilterRecipe> filters = processors.recipes();
  ASSERT_EQ(filters.size(), 1U);
  EXPECT_EQ(fixture.topicValues(filters.front().output_topic_id), (std::vector<double>{2, 1, 0, 1, 2, 5, 6, 7}));
}

// The engine refuses a merge that lists a source twice: the session is left as it was, the source's filter included.
TEST(DerivedObjectsTest, ARefusedMergeLeavesTheSourcesFiltersInPlace) {
  Session fixture;
  const auto [other, topic] = fixture.addDataset("other.mcap", "/other", {{10 * kSecond, -1.0}});
  DataProcessorService& processors = fixture.session().dataProcessorService();
  ASSERT_TRUE(processors.applyFilter(topic, other, "absolute", "other_abs").has_value());
  const TopicId output = processors.recipes().front().output_topic_id;

  const DatasetMergeSource source{.dataset_id = other, .raw_shift_ns = 0};
  EXPECT_FALSE(fixture.session().mergeDatasets(fixture.dataset(), {source, source}).has_value());
  ASSERT_EQ(processors.recipes().size(), 1U);
  EXPECT_EQ(processors.recipes().front().output_topic_id, output);
}

// A recipe a merge cannot move to the anchor is reported, not only logged: here a filter over a source topic without
// rows, which the merge does not carry over.
TEST(DerivedObjectsTest, AMergeReportsARecipeItCouldNotMove) {
  Session fixture;
  const auto [other, empty] = fixture.addDataset("other.mcap", "/empty", {});
  DataProcessorService& processors = fixture.session().dataProcessorService();
  ASSERT_TRUE(processors.applyFilter(empty, other, "absolute", "empty_abs").has_value());
  std::vector<Diagnostic> diagnostics;
  processors.setDiagnosticSink([&diagnostics](const Diagnostic& diagnostic) { diagnostics.push_back(diagnostic); });

  ASSERT_EQ(fixture.app().mergeDatasets({fixture.dataset(), other}), fixture.dataset());
  EXPECT_TRUE(processors.recipes().empty());
  ASSERT_EQ(diagnostics.size(), 1U);
  EXPECT_NE(diagnostics.front().message.find("empty_abs"), std::string::npos) << diagnostics.front().message;
}

// A source's filter moves to the anchor over the merged rows; the anchor's own filter of the same name stays (same
// output topic, replayed in place) and the source's is reported instead.
TEST(DerivedObjectsTest, AMovedFilterRunsOverTheMergedRowsAndTheAnchorsOwnWins) {
  Session fixture;
  DataProcessorService& processors = fixture.session().dataProcessorService();
  ASSERT_TRUE(processors.applyFilter(fixture.imu(), fixture.dataset(), "absolute", "imu_abs").has_value());
  const TopicId anchor_output = processors.recipes().front().output_topic_id;
  const auto [other, other_imu] =
      fixture.addDataset("other.mcap", "/imu", {{10 * kSecond, -5.0}, {11 * kSecond, 6.0}, {12 * kSecond, -7.0}});
  ASSERT_TRUE(processors.applyFilter(other_imu, other, "absolute", "imu_abs").has_value());
  ASSERT_TRUE(processors.applyFilter(other_imu, other, "absolute", "other_abs").has_value());
  std::vector<Diagnostic> diagnostics;
  processors.setDiagnosticSink([&diagnostics](const Diagnostic& diagnostic) { diagnostics.push_back(diagnostic); });

  ASSERT_EQ(fixture.app().mergeDatasets({fixture.dataset(), other}), fixture.dataset());
  const std::vector<DataProcessorService::FilterRecipe> filters = processors.recipes();
  ASSERT_EQ(filters.size(), 2U);
  EXPECT_EQ(filters[0].output_name, "imu_abs");
  EXPECT_EQ(filters[0].output_topic_id, anchor_output);
  EXPECT_EQ(filters[1].output_name, "other_abs");
  EXPECT_EQ(filters[1].dataset_id, fixture.dataset());
  const std::vector<double> merged_abs{2, 1, 0, 1, 2, 5, 6, 7};
  EXPECT_EQ(fixture.topicValues(filters[0].output_topic_id), merged_abs);
  EXPECT_EQ(fixture.topicValues(filters[1].output_topic_id), merged_abs);
  ASSERT_EQ(diagnostics.size(), 1U);
  EXPECT_NE(diagnostics.front().message.find("imu_abs"), std::string::npos) << diagnostics.front().message;
}

// A filter reading a source transform's output follows the transform to the anchor and holds what a fresh run over
// the merged rows gives, before any layout round trip.
TEST(DerivedObjectsTest, AFilterChainedOnASourceTransformFollowsTheMerge) {
  Session fixture;
  const auto [other, other_topic] =
      fixture.addDataset("other.mcap", "/other", {{10 * kSecond, -1.0}, {11 * kSecond, 2.0}, {12 * kSecond, -3.0}});
  DataProcessorService& processors = fixture.session().dataProcessorService();
  ASSERT_TRUE(processors.upsertTransform("tool", "scale", {"/other"}, {"scaled"}, times10("scale"), "{}").has_value());
  ASSERT_TRUE(
      processors
          .applyFilter(processors.transformRecipes().front().output_topic_ids.front(), other, "absolute", "scaled_abs")
          .has_value());

  ASSERT_EQ(fixture.app().mergeDatasets({fixture.dataset(), other}), fixture.dataset());
  ASSERT_TRUE(processors.isTransformLive("tool/scale"));
  EXPECT_EQ(processors.transformRecipes().front().dataset_id, fixture.dataset());
  EXPECT_EQ(fixture.transformValues(), (std::vector<double>{-10, 20, -30}));
  ASSERT_EQ(processors.recipes().size(), 1U);
  EXPECT_EQ(processors.recipes().front().dataset_id, fixture.dataset());
  EXPECT_EQ(fixture.topicValues(processors.recipes().front().output_topic_id), (std::vector<double>{10, 20, 30}));
}

}  // namespace
}  // namespace PJ
