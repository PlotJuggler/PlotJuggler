// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Producer conformance: rows reach the stores through many producers (a stream's tick, stop, error end and resume, a
// file load, a fan-out, a reload, a toolbox import or write, a headless import provider, a dataset merge, the test
// data). Each case enters one producer the way production does and checks one contract on what follows its rows:
//   A. after the producer's terminal and once the derived series settled (SessionManager::derivedSettled: a load's
//      flush advances the filters in time slices), an eager filter (abs, installed before rows that follow) equals
//      the filter applied afresh to the stored input;
//   B. after pumping, an every-sample marker rule's markers equal a fresh run over the stored input;
//   C. every stored row was announced (samplesIngested) after it became readable and before the producer's terminal;
//   D. no rule ran twice over the same rows;
//   E. nothing is published for a removed dataset, and no ingest token reports after its terminal;
//   F. after the producer's terminal, the dataset's TF buffer holds every transform stored in its FrameTransforms
//   object
//      topics (canonical entries, which no ingest tap sees: only the publication step drains them).
// The contract: pj_runtime/docs/ARCHITECTURE.md "SessionManager", "Producer contract".

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QApplication>
#include <QDialog>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "FileLoader.h"
#include "HeadlessDescriptorProviderSession.h"
#include "LayoutXml.h"
#include "MainWindow.h"
#include "StreamingSourceManager.h"
#include "marker_test_utils.h"
#include "pj_base/sdk/plugin_data_api.hpp"
#include "pj_base/sdk/service_registry.hpp"
#include "pj_base/sdk/service_traits.hpp"
#include "pj_base/sdk/toolbox_plugin_base.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/BatchEngine.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DataProcessorService.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/TransformService.h"
#include "pj_tf/tf_buffer.h"
#include "support/fake_import_provider.h"
#include "support/loader_probe_sources.h"
#include "support/loader_test_support.h"
#include "support/modal_answerer.h"
#include "support/preset_test_support.h"
#include "support/probe_transforms.h"
#include "support/remove_all.h"
#include "ui/CurveListPanel.h"

#ifndef PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH
#error "PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH must be defined"
#endif
#ifndef PJ_RUNTIME_HOST_OBJECT_PARSER_PATH
#error "PJ_RUNTIME_HOST_OBJECT_PARSER_PATH must be defined"
#endif

using namespace Qt::StringLiterals;

namespace {

using PJ::DatasetId;
using PJ::PresetTestPeer;
using PJ::TopicId;
using pj_app_test::pumpUntil;

constexpr const char* kRuleId = "conformance/every";
constexpr const char* kMarkerTopic = "marks";

void pumpFor(int ms) {
  QElapsedTimer clock;
  clock.start();
  while (clock.elapsed() < ms) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
  }
}

// The plugin side of a toolbox runs its calls on its own threads; each phase here runs on a fresh one, joined.
void onPluginThread(const std::function<void()>& work) {
  std::thread thread(work);
  thread.join();
}

struct Sample {
  PJ::Timestamp t = 0;
  double value = 0.0;
  bool operator==(const Sample&) const = default;
};

// Watches one dataset while a producer fills it, and checks the contract on it.
class Conformance {
 public:
  explicit Conformance(PJ::AppSession& app) : app_(app) {
    PJ::SessionManager& sm = app_.sessionManager();
    QObject::connect(&sm, &PJ::SessionManager::samplesIngested, &receiver_, [this](const QVector<TopicId>& ids) {
      ++announcements_;
      if (dataset_ != 0 && removed_) {
        ++published_after_removal_;
      }
      const PJ::DataReader reader = app_.sessionManager().createReader();
      for (const TopicId id : ids) {
        const auto meta = reader.getMetadata(id);
        announced_rows_[id] = meta.has_value() ? meta->total_row_count : 0;
      }
      observeRule();
    });
    QObject::connect(&sm, &PJ::SessionManager::dataPublished, &receiver_, [this] {
      if (dataset_ != 0 && removed_) {
        ++published_after_removal_;
      }
    });
    QObject::connect(&sm, &PJ::SessionManager::datasetRemoved, &receiver_, [this](DatasetId id) {
      if (id == dataset_) {
        removed_ = true;
      }
    });
    QObject::connect(&sm, &PJ::SessionManager::ingestProgressed, &receiver_, [this](PJ::IngestToken token) {
      if (ended_tokens_.contains(token.id)) {
        lifecycle_after_end_.push_back("progressed " + std::to_string(token.id));
      }
    });
    QObject::connect(&sm, &PJ::SessionManager::ingestEnded, &receiver_, [this](PJ::IngestToken token) {
      if (!ended_tokens_.insert(token.id).second) {
        lifecycle_after_end_.push_back("ended again " + std::to_string(token.id));
      }
    });
    QObject::connect(&sm.batchEngine(), &PJ::BatchEngine::markersPublished, &receiver_, [this] { observeRule(); });
  }

  Conformance(const Conformance&) = delete;
  Conformance& operator=(const Conformance&) = delete;

  void watch(DatasetId dataset, std::string topic, std::string field) {
    dataset_ = dataset;
    topic_ = std::move(topic);
    field_ = std::move(field);
  }

  [[nodiscard]] DatasetId dataset() const {
    return dataset_;
  }

  [[nodiscard]] TopicId topic() const {
    const PJ::DataReader reader = app_.sessionManager().createReader();
    for (const TopicId id : reader.listTopics(dataset_)) {
      const auto meta = reader.getMetadata(id);
      if (meta.has_value() && meta->name == topic_) {
        return id;
      }
    }
    return 0;
  }

  [[nodiscard]] uint64_t storedRows() const {
    const TopicId id = topic();
    const auto meta = app_.sessionManager().createReader().getMetadata(id);
    return id != 0 && meta.has_value() ? meta->total_row_count : 0;
  }

  [[nodiscard]] uint64_t announcedRows() const {
    const auto it = announced_rows_.find(topic());
    return it != announced_rows_.end() ? it->second : 0;
  }

  // The abs filter and the every-sample rule, on the topic as it stands.
  void install() {
    const TopicId input = topic();
    ASSERT_NE(input, 0U) << "topic " << topic_ << " is not stored yet";
    PJ::SessionManager& sm = app_.sessionManager();
    app_.catalogModel().rebuildFromDatastore();  // the rule resolves its input through the catalog
    auto filter = sm.dataProcessorService().applyFilter(input, dataset_, "absolute", topic_ + "[abs]");
    ASSERT_TRUE(filter.has_value()) << filter.error();
    filter_output_ = filter->output_topic_id;
    PJ::BatchEngine::GeneratorRecipe recipe;
    recipe.id = kRuleId;
    recipe.dataset_id = dataset_;
    recipe.inputs = {PJ::sdk::markerSeriesKey(topic_, field_)};
    recipe.outputs = {kMarkerTopic};
    recipe.script = "local s = series(\"" + topic_ + "/" + field_ +
                    "\")\nfor i = 0, s:size() - 1 do\n  createMarker(s:at(i).t)\nend\n";
    sm.batchEngine().setReloadHz(20.0);
    ASSERT_TRUE(sm.batchEngine().upsertGenerator(recipe).has_value());
    rule_installed_ = true;
    observeRule();
  }

  // The producer's terminal signal: what was stored and announced by then.
  void terminal() {
    observeRule();
    stored_at_terminal_.clear();
    const PJ::DataReader reader = app_.sessionManager().createReader();
    for (const TopicId id : reader.listTopics(dataset_)) {
      if (id == filter_output_) {
        continue;
      }
      const auto meta = reader.getMetadata(id);
      stored_at_terminal_[id] = {meta.has_value() ? meta->total_row_count : 0, announced_rows_[id]};
    }
    terminal_seen_ = true;
  }

  [[nodiscard]] bool terminalSeen() const {
    return terminal_seen_;
  }

  [[nodiscard]] std::vector<Sample> samples(TopicId id) const {
    std::vector<Sample> out;
    const auto series = app_.sessionManager().createReader().series(id, 0);
    if (!series.has_value()) {
      return out;
    }
    for (std::size_t index = 0; index < series->size(); ++index) {
      if (const auto sample = series->sampleAt(index); sample.has_value()) {
        out.push_back({sample->timestamp, sample->value});
      }
    }
    return out;
  }

  // A: the filter's output is abs() of the stored input, row for row.
  void expectFilterMatchesInput() const {
    ASSERT_NE(filter_output_, 0U) << "no filter installed";
    ASSERT_TRUE(pj_app_test::pumpUntil([this] { return app_.sessionManager().derivedSettled(); }))
        << "A: the derived series never settled";
    std::vector<Sample> expected = samples(topic());
    for (Sample& sample : expected) {
      sample.value = std::abs(sample.value);
    }
    ASSERT_FALSE(expected.empty());
    EXPECT_EQ(samples(filter_output_), expected)
        << "A: the eager filter's output is not abs() of the stored input (" << samples(filter_output_).size()
        << " rows for " << expected.size() << " stored)";
  }

  [[nodiscard]] std::vector<PJ::Timestamp> markerTimes() const {
    std::vector<PJ::Timestamp> times;
    for (const auto& marker :
         PJ::test::readMarkerUnion(app_.sessionManager().objectStore(), dataset_, kMarkerTopic).markers) {
      times.push_back(marker.t_start);
    }
    std::ranges::sort(times);
    return times;
  }

  [[nodiscard]] std::vector<PJ::Timestamp> inputTimes() const {
    std::vector<PJ::Timestamp> times;
    for (const Sample& sample : samples(topic())) {
      times.push_back(sample.t);
    }
    std::ranges::sort(times);
    return times;
  }

  // B: the rule's markers are those a fresh run over the stored input makes, one per sample.
  void expectMarkersMatchInput() {
    ASSERT_TRUE(rule_installed_) << "no rule installed";
    (void)pumpUntil([&] { return markerTimes() == inputTimes(); }, 3000);
    EXPECT_EQ(markerTimes(), inputTimes())
        << "B: the rule's markers (" << markerTimes().size() << ") are not a fresh run over the stored input ("
        << inputTimes().size() << " samples)";
    observeRule();
  }

  // C: by the terminal, every topic's stored rows were announced.
  void expectEveryRowAnnouncedByTheTerminal() const {
    ASSERT_TRUE(terminal_seen_) << "the producer's terminal never arrived";
    ASSERT_FALSE(stored_at_terminal_.empty()) << "nothing stored by the terminal";
    for (const auto& [id, rows] : stored_at_terminal_) {
      EXPECT_EQ(rows.second, rows.first) << "C: topic " << id << " stores " << rows.first << " rows but " << rows.second
                                         << " were announced by the producer's terminal";
    }
  }

  // D: no two consecutive publications of the rule cover the same input.
  void expectNoRuleRanTwiceOverTheSameRows() {
    expectRuleReruns(0);
  }
  void expectRuleReruns(std::size_t expected) {
    observeRule();
    EXPECT_EQ(rule_reruns_.size(), expected)
        << "D: the rule ran again over the same rows " << rule_reruns_.size() << " time(s)";
  }
  void expectRuleRerunsAtMost(std::size_t allowed) {
    observeRule();
    EXPECT_LE(rule_reruns_.size(), allowed)
        << "D: the rule ran again over the same rows " << rule_reruns_.size() << " time(s)";
  }

  // Counts publications from the moment the watched dataset is removed.
  [[nodiscard]] bool removed() const {
    return removed_;
  }
  void expectNothingPublishedAfterRemoval() const {
    EXPECT_TRUE(removed_) << "the dataset was never removed";
    EXPECT_EQ(published_after_removal_, 0) << "E: published after its dataset was removed";
    EXPECT_FALSE(app_.sessionManager().isLive(dataset_)) << "E: a removed dataset is live again";
  }

  // F: every edge of every entry in the dataset's FrameTransforms topics resolves in its TF buffer at its own stamp.
  void expectTransformsPublished() const {
    PJ::TransformService* const transforms = app_.transformService();
    ASSERT_NE(transforms, nullptr) << "transforms are not enabled";
    const PJ::ObjectStore& store = app_.sessionManager().objectStore();
    const auto buffer = transforms->transformBuffer(dataset_);
    std::size_t edges = 0;
    std::vector<std::string> missing;
    std::set<std::string> stored_frames;
    for (const PJ::ObjectTopicId topic : store.listTopics(dataset_)) {
      if (store.descriptor(topic).metadata_json != pj_app_test::kProbeTransformsMetadata) {
        continue;
      }
      for (std::size_t index = 0; index < store.entryCount(topic); ++index) {
        const auto entry = store.at(topic, index);
        ASSERT_TRUE(entry.has_value() && !entry->fetch_failed);
        const auto decoded = PJ::deserializeFrameTransforms(entry->payload.bytes.data(), entry->payload.bytes.size());
        ASSERT_TRUE(decoded.has_value()) << decoded.error();
        for (const PJ::sdk::FrameTransform& edge : decoded->transforms) {
          ++edges;
          stored_frames.insert(edge.parent_frame_id);
          stored_frames.insert(edge.child_frame_id);
          const pj::tf::TimePoint stamp{std::chrono::nanoseconds(edge.timestamp_ns + entry->payload_stamp_shift)};
          if (!buffer->tryLookupTransform(edge.parent_frame_id, edge.child_frame_id, stamp, pj::tf::Clock::kHeader)
                   .has_value()) {
            missing.push_back(edge.parent_frame_id + "->" + edge.child_frame_id);
          }
        }
      }
    }
    EXPECT_GT(edges, 0U) << "F: the producer stored no transform";
    EXPECT_TRUE(missing.empty()) << "F: " << missing.size() << " of " << edges
                                 << " stored transforms are not in the dataset's TF buffer, first " << missing.front();
    // Nothing beyond the store either: a frame no stored transform names is left over from data that is gone (an
    // aborted reload's attempt).
    for (const std::string& frame : buffer->getAllFrames()) {
      EXPECT_TRUE(stored_frames.contains(frame))
          << "F: frame " << frame << " is in the TF buffer, in no stored transform";
    }
  }

  void expectNoLifecycleAfterTheEnd() const {
    EXPECT_TRUE(lifecycle_after_end_.empty()) << "E: a token reported after its terminal: "
                                              << (lifecycle_after_end_.empty() ? "" : lifecycle_after_end_.front());
  }

 private:
  // A new publication of the rule's set, with the input it covered; a second one over the same input is a re-run.
  void observeRule() {
    if (!rule_installed_) {
      return;
    }
    const auto uid = PJ::test::ownerPublishUid(app_.sessionManager().objectStore(), dataset_, kMarkerTopic, kRuleId);
    if (!uid.has_value() || uid == last_uid_) {
      return;
    }
    last_uid_ = uid;
    const std::vector<Sample> input = samples(topic());
    const std::size_t markers = markerTimes().size();
    if (last_cover_.has_value() && last_cover_->first == markers && last_cover_->second == input) {
      rule_reruns_.push_back(*uid);
    }
    last_cover_ = std::make_pair(markers, input);
  }

  PJ::AppSession& app_;
  DatasetId dataset_ = 0;
  std::string topic_;
  std::string field_;
  TopicId filter_output_ = 0;
  bool rule_installed_ = false;
  int announcements_ = 0;
  std::map<TopicId, uint64_t> announced_rows_;
  std::map<TopicId, std::pair<uint64_t, uint64_t>> stored_at_terminal_;  // {stored, announced}
  bool terminal_seen_ = false;
  bool removed_ = false;
  int published_after_removal_ = 0;
  std::set<uint64_t> ended_tokens_;
  std::vector<std::string> lifecycle_after_end_;
  std::optional<uint64_t> last_uid_;
  std::optional<std::pair<std::size_t, std::vector<Sample>>> last_cover_;
  std::vector<uint64_t> rule_reruns_;
  QObject receiver_;  // last: destroyed first, so no emission reaches a dead member
};

class ProducerConformanceTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(extensions_dir_.isValid());
    ASSERT_TRUE(data_dir_.isValid());
    ASSERT_TRUE(settings_dir_.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir_.path());
    for (const char* plugin : {PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH, PJ_RUNTIME_HOST_OBJECT_PARSER_PATH}) {
      const QString path = QString::fromUtf8(plugin);
      ASSERT_TRUE(QFile::copy(path, extensions_dir_.filePath(QFileInfo(path).fileName())));
    }
    window_ = std::make_unique<PJ::MainWindow>(extensions_dir_.path());
    app().enableTransforms();  // F reads the TF buffers; a no-op where the window enabled them
    auto& catalog = app().extensionCatalog().pluginCatalog();
    pj_app_test::resetFanoutProbe();
    pj_app_test::resetReloadProbe();
    ASSERT_TRUE(catalog.registerStaticDataSource(pj_app_test::fanoutProbeVtable()));
    ASSERT_TRUE(catalog.registerStaticDataSource(pj_app_test::reloadProbeVtable()));
    ASSERT_TRUE(catalog.registerStaticToolbox(&pj_fake_import::kFakeVtable));
    probe_.emplace(app());
    // A failed load or stream reports in a message box.
    dismiss_.every(pj_app_test::messageBoxWithButton({u"OK"_s}), [](QWidget* box) {
      (void)pj_app_test::clickMessageBoxButton(box, {u"OK"_s});
    });
  }

  void TearDown() override {
    probe_.reset();
    window_.reset();
  }

  [[nodiscard]] PJ::AppSession& app() const {
    return PresetTestPeer::session(*window_);
  }
  [[nodiscard]] PJ::SessionManager& sessionManager() const {
    return app().sessionManager();
  }
  [[nodiscard]] PJ::StreamingSourceManager& streams() const {
    return PresetTestPeer::streams(*window_);
  }
  [[nodiscard]] PJ::FileLoader& loader() const {
    return PresetTestPeer::fileLoader(*window_);
  }
  [[nodiscard]] Conformance& probe() {
    return *probe_;
  }

  [[nodiscard]] QString file(const QString& name) const {
    return pj_app_test::makeMockFile(data_dir_, name);
  }
  [[nodiscard]] QString gateFile() const {
    return data_dir_.filePath(u"gate"_s);
  }
  void touch(const QString& path) const {
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  }

  [[nodiscard]] DatasetId datasetNamed(const std::string& name) const {
    for (const DatasetId id : sessionManager().createReader().listDatasets()) {
      const PJ::DatasetInfo* info = sessionManager().dataEngine().getDataset(id);
      if (info != nullptr && info->source_name == name) {
        return id;
      }
    }
    return 0;
  }

  // Starts the test stream "robot" (topic robot/data, value -2.5) from a layout record, as a layout does.
  [[nodiscard]] DatasetId startStream(const QString& extra) const {
    PJ::layout_xml::StreamingSourceRef source;
    source.id = u"robot"_s;
    source.plugin_id = u"Mock Layout Stream"_s;
    source.plugin_config_json = uR"({"topic":"robot/data","value":-2.5%1})"_s.arg(extra);
    QString error;
    const DatasetId dataset = streams().startFromLayout(source, source.plugin_config_json, error);
    EXPECT_NE(dataset, 0U) << error.toStdString();
    return dataset;
  }

  // Watches the stream's topic, waits for `before` rows, installs, then waits for `after` more.
  void watchStream(DatasetId dataset, uint64_t before = 2, uint64_t after = 3) {
    probe().watch(dataset, "robot/data", "value");
    ASSERT_TRUE(pumpUntil([&] { return probe().storedRows() >= before; }));
    ASSERT_NO_FATAL_FAILURE(probe().install());
    const uint64_t at_install = probe().storedRows();
    ASSERT_TRUE(pumpUntil([&] { return probe().storedRows() >= at_install + after; }));
  }

  // Watches the gated stream's topic and installs the rule once the stream is quiet (gate removed, every row
  // announced): installed while rows flow, the rule may run once more over rows it already read (pj_runtime
  // ARCHITECTURE "Known gaps"), which D reports.
  void watchQuietStream(DatasetId dataset) {
    probe().watch(dataset, "robot/data", "value");
    ASSERT_TRUE(pumpUntil([&] { return probe().storedRows() >= 3; }));
    ASSERT_TRUE(QFile::remove(gateFile()));
    ASSERT_TRUE(pumpUntil([&] { return probe().announcedRows() == probe().storedRows(); }));
    pumpFor(300);  // ticks with nothing new
    ASSERT_NO_FATAL_FAILURE(probe().install());
  }

  [[nodiscard]] static PJ::LoadHints probeHints(const QString& plugin, const QString& config) {
    PJ::LoadHints hints;
    hints.expected_plugin_id = plugin;
    hints.preset_config_json = config;
    hints.dialog_policy = PJ::DialogPolicy::kPreferPreset;
    hints.require_expected_plugin = true;
    return hints;
  }
  [[nodiscard]] static PJ::LoadHints fanoutHints(const QString& config) {
    return probeHints(u"Fanout Probe Source"_s, config);
  }
  [[nodiscard]] static PJ::LoadHints reloadHints(const QString& config) {
    return probeHints(u"Reload Probe Source"_s, config);
  }

  // Loads through the window's FileLoader and waits for its loadFinished, which marks the probe's terminal.
  bool loadToTerminal(const QString& path, const PJ::LoadHints& hints) {
    QObject context;
    bool finished = false;
    QObject::connect(&loader(), &PJ::FileLoader::loadFinished, &context, [&] {
      probe().terminal();
      finished = true;
    });
    const bool ok = pj_app_test::loadAndWait(loader(), path, hints);
    EXPECT_TRUE(pumpUntil([&] { return finished; }));
    return ok;
  }

  // A progressive fan-out probe load: steps released one at a time, the probe installed once its dataset's first
  // row is published.
  void loadProgressive(const QString& path, const PJ::LoadHints& hints, const std::string& dataset_name) {
    // The timers run against `context`: one still pending when the load ends must not release the next test's probe.
    QObject context;
    QObject::connect(&sessionManager(), &PJ::SessionManager::ingestBegan, &context, [&context] {
      QTimer::singleShot(
          pj_app_test::kPastFlushInterval, &context, [] { pj_app_test::releaseFanoutProbeProgressStep(1); });
    });
    QObject::connect(
        &sessionManager(), &PJ::SessionManager::ingestProgressed, &context,
        [this, &context, dataset_name](PJ::IngestToken, quint64 current) {
          QTimer::singleShot(0, &context, [this, &context, dataset_name, current] {
            if (current == 1 && probe().dataset() == 0) {
              probe().watch(datasetNamed(dataset_name), "fanout_probe/value", "value");
              probe().install();
            }
            QTimer::singleShot(pj_app_test::kPastFlushInterval, &context, [current] {
              pj_app_test::releaseFanoutProbeProgressStep(static_cast<int>(current) + 1);
            });
          });
        });
    EXPECT_TRUE(loadToTerminal(path, hints));
    ASSERT_NE(probe().dataset(), 0U) << "the load never published a first row";
  }

  // The Datasets menu's "Remove all Datasets", confirmed.
  void removeAll() const {
    auto* panel = window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s);
    ASSERT_NE(panel, nullptr);
    pj_app_test::removeAllFromTheMenu(*panel);
  }

  // `allowed_reruns` is 0 except where the rule is installed while rows flow: a run may then repeat its last run's
  // input once (pj_runtime ARCHITECTURE "Known gaps").
  void expectABCD(std::size_t allowed_reruns = 0) {
    probe().expectEveryRowAnnouncedByTheTerminal();
    probe().expectFilterMatchesInput();
    probe().expectMarkersMatchInput();
    probe().expectRuleRerunsAtMost(allowed_reruns);
    probe().expectNoLifecycleAfterTheEnd();
  }

  QTemporaryDir extensions_dir_;
  QTemporaryDir data_dir_;
  QTemporaryDir settings_dir_;
  std::unique_ptr<PJ::MainWindow> window_;
  std::optional<Conformance> probe_;
  pj_app_test::ModalAnswerer dismiss_;
};

// ---- Streams ----

// A running stream's ticks: once the stream stops producing, the last tick has published every row.
TEST_F(ProducerConformanceTest, AStreamTickPublishesEveryRow) {
  touch(gateFile());
  const DatasetId dataset = startStream(uR"(,"gate_file":"%1")"_s.arg(gateFile()));
  ASSERT_NO_FATAL_FAILURE(watchStream(dataset));
  ASSERT_TRUE(QFile::remove(gateFile()));
  ASSERT_TRUE(pumpUntil([&] { return probe().announcedRows() == probe().storedRows(); }));
  pumpFor(300);  // a few more ticks with nothing new
  probe().terminal();
  expectABCD(/*allowed_reruns=*/1);
}

TEST_F(ProducerConformanceTest, AStreamStoppedByTheUserPublishesItsFinalFlush) {
  touch(gateFile());
  const DatasetId dataset = startStream(uR"(,"gate_file":"%1","sample_on_stop":true)"_s.arg(gateFile()));
  ASSERT_NO_FATAL_FAILURE(watchQuietStream(dataset));
  QObject context;
  QObject::connect(&streams(), &PJ::StreamingSourceManager::streamStopped, &context, [this] { probe().terminal(); });
  ASSERT_TRUE(streams().stopDatasetAndWait(dataset, u"stopped by the test"_s));
  expectABCD();
}

TEST_F(ProducerConformanceTest, AStreamThatEndsOnAPollErrorPublishesItsFinalFlush) {
  const QString error_file = data_dir_.filePath(u"error"_s);
  const DatasetId dataset = startStream(uR"(,"error_file":"%1")"_s.arg(error_file));
  ASSERT_NO_FATAL_FAILURE(watchStream(dataset));
  QObject context;
  QObject::connect(&streams(), &PJ::StreamingSourceManager::streamStopped, &context, [this] { probe().terminal(); });
  touch(error_file);
  ASSERT_TRUE(pumpUntil([&] { return probe().terminalSeen(); }));
  expectABCD(/*allowed_reruns=*/1);
}

// A rule installed on a stream that brings nothing new runs once, at its install: the ticks and the stop that follow
// carry no row it has not seen.
TEST_F(ProducerConformanceTest, ARuleInstalledOnAQuietStreamRunsOnce) {
  touch(gateFile());
  const DatasetId dataset = startStream(uR"(,"gate_file":"%1")"_s.arg(gateFile()));
  ASSERT_NO_FATAL_FAILURE(watchQuietStream(dataset));
  ASSERT_NO_FATAL_FAILURE(probe().expectMarkersMatchInput());
  pumpFor(300);
  probe().expectNoRuleRanTwiceOverTheSameRows();  // the ticks after the install
  QObject context;
  QObject::connect(&streams(), &PJ::StreamingSourceManager::streamStopped, &context, [this] { probe().terminal(); });
  ASSERT_TRUE(streams().stopDatasetAndWait(dataset, u"stopped by the test"_s));
  pumpFor(300);
  expectABCD();
}

// Rows that arrive while paused are published at the resume.
TEST_F(ProducerConformanceTest, AResumePublishesThePausedRows) {
  touch(gateFile());
  const DatasetId dataset = startStream(uR"(,"gate_file":"%1")"_s.arg(gateFile()));
  ASSERT_NO_FATAL_FAILURE(watchQuietStream(dataset));
  auto* pause = window_->findChild<QPushButton*>(u"buttonStreamingPause"_s);
  ASSERT_NE(pause, nullptr);
  pause->click();
  ASSERT_TRUE(pause->isChecked());
  touch(gateFile());  // the stream produces again, into the pause buffer
  PJ::DataEngine& paused = streams().secondaryEngineForTests();
  const auto paused_rows = [&] {
    const PJ::DataReader reader(paused);
    uint64_t rows = 0;
    for (const TopicId id : paused.listTopics(dataset)) {
      const auto meta = reader.getMetadata(id);
      rows += meta.has_value() ? meta->total_row_count : 0;
    }
    return rows;
  };
  ASSERT_TRUE(pumpUntil([&] { return paused_rows() >= 3; }));
  ASSERT_TRUE(QFile::remove(gateFile()));
  pumpFor(200);  // ticks while paused, with nothing new
  pause->click();
  probe().terminal();
  expectABCD();
}

// A tick the worker queued before the dataset's removal runs after it: it publishes nothing.
TEST_F(ProducerConformanceTest, AStreamTickQueuedBeforeItsDatasetsRemovalPublishesNothing) {
  const DatasetId dataset = startStream({});
  probe().watch(dataset, "robot/data", "value");
  ASSERT_TRUE(pumpUntil([&] { return probe().storedRows() >= 2; }));
  QThread::msleep(200);  // the worker queues ticks the event loop has not run
  window_->removeDatasets({dataset});
  ASSERT_TRUE(probe().removed());
  pumpFor(300);
  probe().expectNothingPublishedAfterRemoval();
  probe().expectNoLifecycleAfterTheEnd();
}

// ---- File loads ----

TEST_F(ProducerConformanceTest, AFileLoadPublishesEveryRowBeforeItFinishes) {
  ASSERT_NO_FATAL_FAILURE(loadProgressive(
      file(u"single.fanoutprobe"_s), fanoutHints(uR"({"display_suffix":"progressive","transforms":true})"_s),
      "single.fanoutprobe"));
  expectABCD();
  probe().expectTransformsPublished();
}

TEST_F(ProducerConformanceTest, AFanoutLoadPublishesEveryEntrysRowsBeforeItFinishes) {
  // Outside the assertion macro: MSVC 14.4x misreads a raw string holding \" in a macro argument (C2017).
  const auto hints = fanoutHints(
      uR"({"__pj_fanout":["{\"display_suffix\":\"progressive\",\"transforms\":true}",)"
      uR"("{\"display_suffix\":\"plain\",\"transforms\":true}"]})"_s);
  ASSERT_NO_FATAL_FAILURE(loadProgressive(file(u"fan.fanoutprobe"_s), hints, "fan/progressive"));
  expectABCD();
  probe().expectTransformsPublished();
  probe().watch(datasetNamed("fan/plain"), "fanout_probe/value", "value");
  probe().expectTransformsPublished();
}

// A first load that fails after its progress began: its dataset is removed, and its end publishes nothing for it.
TEST_F(ProducerConformanceTest, AFailedFirstLoadPublishesNothingForItsRemovedDataset) {
  QObject context;
  QObject::connect(&sessionManager(), &PJ::SessionManager::ingestBegan, &context, [this](PJ::IngestToken token) {
    probe().watch(token.dataset_id, "fanout_probe/value", "value");
  });
  EXPECT_FALSE(loadToTerminal(file(u"failed.fanoutprobe"_s), fanoutHints(uR"({"display_suffix":"fail"})"_s)));
  pumpFor(200);
  probe().expectNothingPublishedAfterRemoval();
  probe().expectNoLifecycleAfterTheEnd();
}

// A fan-out entry that fails is removed before its queued end runs: the end publishes nothing for it.
TEST_F(ProducerConformanceTest, AFanoutEntryRemovedBeforeItsQueuedEndPublishesNothing) {
  QObject context;
  QObject::connect(
      &sessionManager(), &PJ::SessionManager::ingestBegan, &context,
      [this](PJ::IngestToken token, const QString& label) {
        if (label == u"fanout-probe:fail"_s) {
          probe().watch(token.dataset_id, "fanout_probe/value", "value");
        }
      });
  // Outside the assertion macro: MSVC 14.4x misreads a raw string holding \" in a macro argument (C2017).
  const auto hints =
      fanoutHints(uR"({"__pj_fanout":["{\"display_suffix\":\"before\"}","{\"display_suffix\":\"fail\"}"]})"_s);
  EXPECT_TRUE(loadToTerminal(file(u"fanfail.fanoutprobe"_s), hints)) << "the entry that succeeded keeps the load";
  pumpFor(200);
  probe().expectNothingPublishedAfterRemoval();
  probe().expectNoLifecycleAfterTheEnd();
}

TEST_F(ProducerConformanceTest, AReloadPublishesItsNewRowsBeforeItFinishes) {
  const QString path = file(u"reload.reloadprobe"_s);
  ASSERT_TRUE(
      pj_app_test::loadAndWait(loader(), path, reloadHints(uR"({"first_value":-10,"rows":3,"transforms":true})"_s)));
  probe().watch(datasetNamed("reload.reloadprobe"), "reload_probe/value", "value");
  ASSERT_NO_FATAL_FAILURE(probe().install());
  pumpFor(200);
  EXPECT_TRUE(loadToTerminal(path, reloadHints(uR"({"first_value":-50,"rows":5,"transforms":true})"_s)));
  expectABCD();
  probe().expectTransformsPublished();
}

TEST_F(ProducerConformanceTest, ARolledBackReloadRestoresWhatItPublished) {
  const QString path = file(u"rollback.reloadprobe"_s);
  ASSERT_TRUE(
      pj_app_test::loadAndWait(loader(), path, reloadHints(uR"({"first_value":-10,"rows":3,"transforms":true})"_s)));
  probe().watch(datasetNamed("rollback.reloadprobe"), "reload_probe/value", "value");
  ASSERT_NO_FATAL_FAILURE(probe().install());
  pumpFor(200);
  EXPECT_FALSE(loadToTerminal(path, reloadHints(uR"({"stop_failure":"the source went away"})"_s)));
  probe().expectEveryRowAnnouncedByTheTerminal();
  probe().expectFilterMatchesInput();
  probe().expectMarkersMatchInput();
  // One re-run, RefillGuard::rollback's: the rows were detached and put back, and a rule over every dataset may have
  // published from the attempted data meanwhile. A second would be the failed load's end running the rules again.
  probe().expectRuleReruns(1);
  probe().expectNoLifecycleAfterTheEnd();
  probe().expectTransformsPublished();
}

// A reload that published a tick, then was shut down: the rollback restores the prior rows, and the TF buffer holds
// only the prior transforms. The attempt writes more child frames than the first load, so its leftovers show.
TEST_F(ProducerConformanceTest, AReloadShutDownAfterATickLeavesOnlyThePriorTransforms) {
  const QString path = file(u"shutdown.reloadprobe"_s);
  ASSERT_TRUE(
      pj_app_test::loadAndWait(loader(), path, reloadHints(uR"({"first_value":-10,"rows":3,"transforms":true})"_s)));
  probe().watch(datasetNamed("shutdown.reloadprobe"), "reload_probe/value", "value");
  ASSERT_TRUE(
      loader().loadFile(
          path, nullptr, reloadHints(uR"({"first_value":-50,"rows":5,"park":true,"transforms":true})"_s)));
  ASSERT_TRUE(pumpUntil([] { return pj_app_test::reloadProbeParked(); }));
  pj_app_test::flushQueuedEvents(2);  // the tick the worker queued before it parked
  loader().joinForShutdown();
  probe().expectTransformsPublished();
}

// ---- "Remove all Datasets" with loads in flight ----

// A restart: the load running and the one queued behind it end cancelled, and neither leaves a dataset.
TEST_F(ProducerConformanceTest, RemoveAllCancelsTheRunningLoadAndTheQueuedOne) {
  std::map<quint64, PJ::LoadOutcome> outcomes;
  QObject context;
  QObject::connect(
      &loader(), &PJ::FileLoader::loadFinished, &context,
      [&outcomes](quint64 ticket, PJ::LoadOutcome outcome) { outcomes[ticket] = outcome; });
  const quint64 running = loader().loadFileTicketed(
      PJ::LoadInput::fromNativePath(file(u"running.reloadprobe"_s)), nullptr, reloadHints(uR"({"park":true})"_s));
  const quint64 queued = loader().loadFileTicketed(
      PJ::LoadInput::fromNativePath(file(u"queued.reloadprobe"_s)), nullptr, reloadHints(u"{}"_s));
  ASSERT_NE(running, 0U);
  ASSERT_NE(queued, 0U);
  ASSERT_TRUE(pumpUntil([] { return pj_app_test::reloadProbeParked(); }));
  removeAll();
  ASSERT_TRUE(pumpUntil([&] { return outcomes.size() == 2 && !loader().isBusy(); }));
  pumpFor(200);
  EXPECT_EQ(outcomes[running], PJ::LoadOutcome::kCancelled);
  EXPECT_EQ(outcomes[queued], PJ::LoadOutcome::kCancelled) << "a load queued before Remove all ran after it";
  EXPECT_EQ(sessionManager().dataEngine().listDatasets().size(), 0U) << "a dataset survived Remove all";
}

// A reload in flight rolls back to its prior data, which the restart then removes too.
TEST_F(ProducerConformanceTest, RemoveAllDuringAReloadLeavesNoDataset) {
  const QString path = file(u"reloaded.reloadprobe"_s);
  ASSERT_TRUE(pj_app_test::loadAndWait(loader(), path, reloadHints(uR"({"first_value":-10,"rows":3})"_s)));
  ASSERT_TRUE(loader().loadFile(path, nullptr, reloadHints(uR"({"first_value":-50,"rows":5,"park":true})"_s)));
  ASSERT_TRUE(pumpUntil([] { return pj_app_test::reloadProbeParked(); }));
  pj_app_test::flushQueuedEvents(2);  // the tick the worker queued before it parked
  removeAll();
  ASSERT_TRUE(pumpUntil([&] { return !loader().isBusy(); }));
  pumpFor(200);
  EXPECT_EQ(sessionManager().dataEngine().listDatasets().size(), 0U) << "a dataset survived Remove all";
}

// ---- Toolboxes ----

// The services a toolbox panel's plugin binds, built as launchToolbox builds them; the test acts as the plugin.
class ToolboxProducer {
 public:
  explicit ToolboxProducer(PJ::MainWindow& window)
      : session_(window.buildAgentSession(u"conformance-toolbox"_s, u"Conformance Toolbox"_s)) {
    EXPECT_NE(session_, nullptr);
    const PJ::sdk::ServiceRegistry services(PJ::MainWindow::toolboxSessionServices(*session_));
    toolbox_ = services.get<PJ::sdk::ToolboxHostService>().value_or(PJ::sdk::ToolboxHostView{});
    runtime_ = services.get<PJ::sdk::ToolboxRuntimeHostService>().value_or(PJ::ToolboxRuntimeHostView{});
    EXPECT_TRUE(toolbox_.valid());
    EXPECT_TRUE(runtime_.valid());
  }

  [[nodiscard]] DatasetId createDataset(const std::string& name) {
    const auto source = toolbox_.createDataSource(name);
    EXPECT_TRUE(source.has_value());
    source_ = *source;
    return static_cast<DatasetId>(source_.id);
  }

  // A delegated import of `/scalar` (field byte_count) through the mock parser.
  void beginImport() {
    auto ingest = runtime_.createDatasetIngest(source_.id);
    ASSERT_TRUE(ingest.has_value()) << ingest.error();
    ingest_ = *ingest;
    auto binding = ingest_.ensureParserBinding(
        PJ::ParserBindingRequest{
            .topic_name = "/scalar",
            .parser_encoding = "runtime_host_object",
            .type_name = "mock/scalar",
            .schema = PJ::Span<const uint8_t>{},
            .parser_config_json = "{}",
        });
    ASSERT_TRUE(binding.has_value()) << binding.error();
    binding_ = *binding;
  }

  // Messages of 1..n bytes (the parser's value is the byte count) at increasing stamps.
  void push(int count) {
    for (int index = 0; index < count; ++index) {
      ++pushed_;
      const auto size = static_cast<std::size_t>(pushed_);
      ASSERT_TRUE(ingest_
                      .pushMessage(
                          binding_, PJ::Timestamp{pushed_ * 1000},
                          [size]() -> std::vector<uint8_t> { return std::vector<uint8_t>(size, 7); })
                      .has_value());
    }
  }

  // Rows of `/written` (field value) through the toolbox's own write surface.
  void write(int count) {
    if (!written_topic_.has_value()) {
      const auto topic = toolbox_.ensureTopic(source_, "/written");
      ASSERT_TRUE(topic.has_value());
      written_topic_ = *topic;
    }
    for (int index = 0; index < count; ++index) {
      ++pushed_;
      ASSERT_TRUE(toolbox_
                      .appendRecord(
                          *written_topic_, PJ::Timestamp{pushed_ * 1000},
                          {{.name = "value", .value = -static_cast<double>(pushed_)}})
                      .has_value());
    }
  }

  // FrameTransforms entries on `/tf` through the toolbox's write surface, one child frame each.
  void writeTransforms(int count) {
    if (!tf_topic_.has_value()) {
      const auto topic = toolbox_.registerObjectTopic(source_, "/tf", pj_app_test::kProbeTransformsMetadata);
      ASSERT_TRUE(topic.has_value()) << topic.error();
      tf_topic_ = *topic;
    }
    for (int index = 0; index < count; ++index) {
      ++transforms_written_;
      const PJ::Timestamp stamp{transforms_written_ * 1000};
      const std::vector<uint8_t> bytes =
          pj_app_test::probeTransformPayload(static_cast<uint64_t>(transforms_written_), stamp);
      ASSERT_TRUE(toolbox_.pushOwnedObject(*tf_topic_, stamp, {bytes.data(), bytes.size()}).has_value());
    }
  }

  [[nodiscard]] PJ::DatasetIngestHostView& ingest() {
    return ingest_;
  }
  [[nodiscard]] PJ::ToolboxRuntimeHostView& runtime() {
    return runtime_;
  }
  [[nodiscard]] uint32_t source() const {
    return source_.id;
  }
  void teardown() {
    session_.reset();
  }

 private:
  std::shared_ptr<PJ::ToolboxPanelSession> session_;
  PJ::sdk::ToolboxHostView toolbox_;
  PJ::ToolboxRuntimeHostView runtime_;
  PJ::sdk::DataSourceHandle source_{};
  PJ::DatasetIngestHostView ingest_;
  PJ::ParserBindingHandle binding_{};
  std::optional<PJ::sdk::TopicHandle> written_topic_;
  std::optional<PJ::sdk::ObjectTopicHandle> tf_topic_;
  int64_t pushed_ = 0;
  int64_t transforms_written_ = 0;
};

class ToolboxConformanceTest : public ProducerConformanceTest {
 protected:
  void SetUp() override {
    ProducerConformanceTest::SetUp();
    toolbox_.emplace(*window_);
    QObject::connect(&sessionManager(), &PJ::SessionManager::ingestEnded, &context_, [this] { probe().terminal(); });
  }
  void TearDown() override {
    QObject::disconnect(&sessionManager(), nullptr, &context_, nullptr);
    toolbox_.reset();
    ProducerConformanceTest::TearDown();
  }

  // A progress-reporting import's first row, published by its first tick; then the probe installs.
  void importFirstRow(bool with_progress) {
    const DatasetId dataset = toolbox_->createDataset("toolbox_import");
    onPluginThread([&] {
      toolbox_->beginImport();
      if (with_progress) {
        ASSERT_TRUE(toolbox_->ingest().progressStart("toolbox import", 10, true).has_value());
      }
      toolbox_->push(1);
      if (with_progress) {
        (void)toolbox_->ingest().progressUpdate(1);
      } else {
        // A release seals the context's rows; the import goes on with a new context on the same dataset.
        ASSERT_TRUE(toolbox_->runtime().releaseDatasetIngest(toolbox_->source()).has_value());
        toolbox_->runtime().notifyDataChanged();
        toolbox_->beginImport();
      }
    });
    probe().watch(dataset, "/scalar", "byte_count");
    ASSERT_TRUE(pumpUntil([&] { return probe().storedRows() == 1; }));
    pumpFor(100);
    ASSERT_NO_FATAL_FAILURE(probe().install());
  }

  std::optional<ToolboxProducer> toolbox_;
  QObject context_;
};

TEST_F(ToolboxConformanceTest, AnImportThatReportsProgressPublishesEveryRowWhenReleased) {
  ASSERT_NO_FATAL_FAILURE(importFirstRow(/*with_progress=*/true));
  onPluginThread([&] {
    toolbox_->push(3);
    toolbox_->writeTransforms(2);
    (void)toolbox_->ingest().progressUpdate(4);
    toolbox_->push(2);  // the final flush, after the last tick
    toolbox_->ingest().progressFinish();
    ASSERT_TRUE(toolbox_->runtime().releaseDatasetIngest(toolbox_->source()).has_value());
    toolbox_->runtime().notifyDataChanged();
  });
  ASSERT_TRUE(pumpUntil([&] { return probe().terminalSeen(); }));
  expectABCD();
  probe().expectTransformsPublished();
}

TEST_F(ToolboxConformanceTest, AnImportThatReportsProgressPublishesEveryRowWhenItsPanelCloses) {
  ASSERT_NO_FATAL_FAILURE(importFirstRow(/*with_progress=*/true));
  onPluginThread([&] {
    toolbox_->push(3);
    toolbox_->writeTransforms(2);
    (void)toolbox_->ingest().progressUpdate(4);
    toolbox_->push(2);
  });
  toolbox_->teardown();
  ASSERT_TRUE(pumpUntil([&] { return probe().terminalSeen(); }));
  expectABCD();
  probe().expectTransformsPublished();
}

// No progress, so no ingest lifecycle: its terminal is the release and the notify that follows it.
TEST_F(ToolboxConformanceTest, AnImportWithoutProgressPublishesEveryRowWhenReleased) {
  ASSERT_NO_FATAL_FAILURE(importFirstRow(/*with_progress=*/false));
  onPluginThread([&] {
    toolbox_->push(4);
    toolbox_->writeTransforms(2);
    ASSERT_TRUE(toolbox_->runtime().releaseDatasetIngest(toolbox_->source()).has_value());
    toolbox_->runtime().notifyDataChanged();
  });
  pumpFor(300);
  probe().terminal();
  expectABCD();
  probe().expectTransformsPublished();
}

TEST_F(ToolboxConformanceTest, AnImportWithoutProgressPublishesEveryRowWhenItsPanelCloses) {
  ASSERT_NO_FATAL_FAILURE(importFirstRow(/*with_progress=*/false));
  onPluginThread([&] {
    toolbox_->push(4);
    toolbox_->writeTransforms(2);
  });
  toolbox_->teardown();
  pumpFor(300);
  probe().terminal();
  expectABCD();
  probe().expectTransformsPublished();
}

// The write API: rows through the toolbox's write surface, then notify_data_changed.
TEST_F(ToolboxConformanceTest, WritesThroughTheToolboxWriteSurfacePublishEveryRowAtTheNotify) {
  const DatasetId dataset = toolbox_->createDataset("toolbox_writes");
  onPluginThread([&] {
    toolbox_->write(1);
    toolbox_->runtime().notifyDataChanged();
  });
  probe().watch(dataset, "/written", "value");
  ASSERT_TRUE(pumpUntil([&] { return probe().storedRows() == 1; }));
  pumpFor(100);
  ASSERT_NO_FATAL_FAILURE(probe().install());
  onPluginThread([&] {
    toolbox_->write(4);
    toolbox_->writeTransforms(2);
    toolbox_->runtime().notifyDataChanged();
  });
  pumpFor(300);
  probe().terminal();
  expectABCD();
  probe().expectTransformsPublished();
}

// Only transforms through the write surface, no rows and no notify: the panel's close is the only publication left.
TEST_F(ToolboxConformanceTest, TransformsWrittenWithoutRowsArePublishedWhenThePanelClosesWithoutANotify) {
  const DatasetId dataset = toolbox_->createDataset("toolbox_transforms");
  onPluginThread([&] { toolbox_->writeTransforms(2); });
  probe().watch(dataset, "/tf", "");
  toolbox_->teardown();
  pumpFor(300);
  probe().expectTransformsPublished();
}

// "Remove all Datasets" is a restart: an import in flight is told to stop.
TEST_F(ToolboxConformanceTest, RemoveAllStopsAnImportInFlight) {
  ASSERT_NO_FATAL_FAILURE(importFirstRow(/*with_progress=*/true));
  removeAll();
  bool stop_requested = false;
  onPluginThread([&] { stop_requested = toolbox_->ingest().isStopRequested(); });
  EXPECT_TRUE(stop_requested) << "the import goes on after Remove all";
}

// ---- The headless import provider (a layout's cloud import) ----

class HeadlessConformanceTest : public ProducerConformanceTest {
 protected:
  void SetUp() override {
    ProducerConformanceTest::SetUp();
    auto session = PJ::HeadlessDescriptorProviderSession::create(
        sessionManager(), app().extensionCatalog(), loader(), app().catalogModel(),
        QString::fromLatin1(pj_fake_import::kProviderId));
    ASSERT_TRUE(session.has_value()) << session.error();
    session_ = std::move(*session);
  }
  void TearDown() override {
    session_.reset();
    ProducerConformanceTest::TearDown();
  }

  void start(const QString& mode, const QString& name, std::string field, bool transforms = false) {
    PJ::DescriptorImportStartRequest request;
    QJsonObject descriptor =
        QJsonDocument::fromJson(
            pj_fake_import::makeDescriptor(name, u"trusted"_s, data_dir_.filePath(name), 0, mode).toUtf8())
            .object();
    descriptor.insert(u"parser_type"_s, u"mock/scalar"_s);  // capture: rows, not an image object
    descriptor.insert(u"transforms"_s, transforms);
    // The script rides inside "request": a source record keeps the host's attach envelope (kind/request/v only).
    const QJsonObject envelope{{u"kind"_s, u"conformance"_s}, {u"request"_s, descriptor}, {u"v"_s, 1}};
    request.descriptor_json = QJsonDocument(envelope).toJson(QJsonDocument::Compact).toStdString();
    const auto job = session_->startImport(
        request,
        [this, name, field](DatasetId dataset) {
          announced_ = dataset;
          probe().watch(dataset, "/" + name.toStdString(), field);
        },
        [this](PJ::DescriptorImportOutcome outcome, const std::string& message) {
          probe().terminal();
          outcome_ = outcome;
          message_ = message;
          ended_ = true;
        });
    ASSERT_TRUE(job.has_value()) << job.error();
  }

  PJ::HeadlessDescriptorProviderSession::Ptr session_;
  DatasetId announced_ = 0;
  bool ended_ = false;
  PJ::DescriptorImportOutcome outcome_{};
  std::string message_;
};

TEST_F(HeadlessConformanceTest, AProgressiveImportPublishesEveryRowBeforeItEnds) {
  ASSERT_NO_FATAL_FAILURE(start(u"progressive"_s, u"progressive_import"_s, "value", /*transforms=*/true));
  ASSERT_TRUE(pumpUntil([&] { return announced_ != 0; }));
  ASSERT_TRUE(pumpUntil([&] { return probe().announcedRows() == 1; }));
  ASSERT_NO_FATAL_FAILURE(probe().install());
  ASSERT_NE(pj_fake_import::g_instance, nullptr);
  pj_fake_import::g_instance->releaseResume();
  ASSERT_TRUE(pumpUntil([&] { return ended_; }));
  expectABCD();
  probe().expectTransformsPublished();
}

// A capture-shaped import never reports progress: its rows land at the release, before its terminal. Its dataset
// appears with its rows, so there is no filter or rule to install ahead of them: C only.
TEST_F(HeadlessConformanceTest, ACaptureImportPublishesEveryRowBeforeItEnds) {
  ASSERT_NO_FATAL_FAILURE(start(u"capture"_s, u"capture_import"_s, "byte_count"));
  ASSERT_TRUE(pumpUntil([&] { return ended_; }));
  ASSERT_NE(announced_, 0U);
  ASSERT_EQ(message_, "done");
  probe().expectEveryRowAnnouncedByTheTerminal();
  probe().expectNoLifecycleAfterTheEnd();
}

// ---- Merge and test data ----

// A merge folds the consumed dataset's rows into the anchor's topic; the anchor's eager filter follows. Marker sets are
// concatenated, not re-run (pj_runtime ARCHITECTURE "Marker rules"), so B does not apply.
TEST_F(ProducerConformanceTest, AMergePublishesTheMergedRowsToTheAnchorsFilters) {
  const QString early = file(u"early.reloadprobe"_s);
  const QString late = file(u"late.reloadprobe"_s);
  ASSERT_TRUE(
      pj_app_test::loadAndWait(loader(), early, reloadHints(uR"({"first_value":-10,"rows":3,"transforms":true})"_s)));
  ASSERT_TRUE(
      pj_app_test::loadAndWait(loader(), late, reloadHints(uR"({"first_value":-20,"rows":3,"transforms":true})"_s)));
  const DatasetId anchor = datasetNamed("early.reloadprobe");
  const DatasetId consumed = datasetNamed("late.reloadprobe");
  probe().watch(anchor, "reload_probe/value", "value");
  ASSERT_NO_FATAL_FAILURE(probe().install());
  pumpFor(200);
  ASSERT_EQ(app().mergeDatasets({anchor, consumed}), anchor);
  probe().terminal();
  ASSERT_EQ(probe().storedRows(), 6U);
  probe().expectEveryRowAnnouncedByTheTerminal();
  probe().expectFilterMatchesInput();
  probe().expectNoLifecycleAfterTheEnd();
  probe().expectTransformsPublished();
}

// --test-data commits through SessionManager::commitChunks.
TEST_F(ProducerConformanceTest, TheTestDataIsPublished) {
  QObject context;
  ASSERT_TRUE(window_->populateTestData());
  const std::vector<DatasetId> datasets = sessionManager().createReader().listDatasets();
  ASSERT_FALSE(datasets.empty());
  for (const DatasetId dataset : datasets) {
    probe().watch(dataset, {}, {});
    probe().terminal();
    probe().expectEveryRowAnnouncedByTheTerminal();
  }
}

// ---- Removal ----

// Each path that removes one dataset (the user's "Remove", a load the user discards, a stream start abandoned at its
// dialog) leaves nothing of it: no rows, object topics, TF, catalog items, paused rows, registry entries or derived
// recipes. The dataset holds every kind of state before it goes, whatever its producer did not bring added by
// addTheRest.
class RemovalConformanceTest : public ProducerConformanceTest {
 protected:
  // A canonical FrameTransforms topic published into the TF buffer, a source path, loader metadata, and the probe's
  // filter and marker rule over `topic`.
  void addTheRest(DatasetId dataset, const std::string& topic, const std::string& field) {
    PJ::SessionManager& sm = sessionManager();
    const auto tf = sm.objectStore().registerTopic(
        {.dataset_id = dataset, .topic_name = "removal/tf", .metadata_json = pj_app_test::kProbeTransformsMetadata});
    ASSERT_TRUE(tf.has_value()) << tf.error();
    ASSERT_TRUE(sm.objectStore()
                    .pushOwned(*tf, PJ::Timestamp{100}, pj_app_test::probeTransformPayload(99, PJ::Timestamp{100}))
                    .has_value());
    app().transformService()->publishTransforms(dataset);
    sm.setDatasetSourcePath(dataset, data_dir_.filePath(u"removal.source"_s));
    ASSERT_TRUE(sm.setDatasetMetadata(dataset, uR"({"removal":1})"_s, u"removal-test"_s).has_value());
    probe().watch(dataset, topic, field);
    ASSERT_NO_FATAL_FAILURE(probe().install());
  }

  // Rows of `topic` (field value), written as a producer's commit.
  void writeRows(DatasetId dataset, const std::string& topic, int count) {
    PJ::DataWriter writer = sessionManager().dataEngine().createWriter();
    const auto id = writer.registerTopic(dataset, PJ::TopicDescriptor{.name = topic});
    ASSERT_TRUE(id.has_value());
    ASSERT_TRUE(writer.ensureColumn(*id, "value", PJ::PrimitiveType::kFloat64).has_value());
    for (int row = 1; row <= count; ++row) {
      ASSERT_TRUE(writer.beginRow(*id, PJ::Timestamp{row * 100}).has_value());
      writer.set(*id, 0, -static_cast<double>(row));
      ASSERT_TRUE(writer.finishRow(*id).has_value());
    }
    (void)sessionManager().commitChunks(writer.flushAll());
  }

  void expectHoldsEverything(DatasetId dataset) {
    PJ::SessionManager& sm = sessionManager();
    ASSERT_GT(probe().storedRows(), 0U) << "no rows";
    ASSERT_FALSE(sm.objectStore().listTopics(dataset).empty()) << "no object topic";
    ASSERT_FALSE(app().transformService()->transformBuffer(dataset)->getAllFrames().empty()) << "no TF";
    ASSERT_TRUE(std::ranges::any_of(app().catalogModel().datasets(), [dataset](const auto& d) {
      return d.first == dataset;
    })) << "not in the catalog";
    ASSERT_FALSE(sm.datasetSourcePath(dataset).isEmpty()) << "no source path";
    ASSERT_NE(sm.datasetMetadata(dataset), nullptr) << "no loader metadata";
    ASSERT_FALSE(sm.dataProcessorService().recipes().empty()) << "no filter";
    ASSERT_FALSE(sm.batchEngine().generatorIds().empty()) << "no marker rule";
  }

  void expectNothingOf(DatasetId dataset) {
    PJ::SessionManager& sm = sessionManager();
    const auto holds = [dataset](const std::vector<DatasetId>& ids) {
      return std::ranges::find(ids, dataset) != ids.end();
    };
    EXPECT_FALSE(holds(sm.dataEngine().listDatasets())) << "the engine holds the dataset";
    EXPECT_TRUE(sm.objectStore().listTopics(dataset).empty()) << "the object store holds its topics";
    EXPECT_TRUE(app().transformService()->transformBuffer(dataset)->getAllFrames().empty())
        << "its TF buffer holds frames";
    EXPECT_FALSE(std::ranges::any_of(app().catalogModel().datasets(), [dataset](const auto& d) {
      return d.first == dataset;
    })) << "the catalog lists it";
    EXPECT_FALSE(holds(streams().secondaryEngineForTests().listDatasets())) << "the pause buffer holds the dataset";
    EXPECT_TRUE(streams().secondaryStoreForTests().listTopics(dataset).empty())
        << "the pause buffer holds its object topics";
    EXPECT_TRUE(sm.datasetSourcePath(dataset).isEmpty()) << "its source path is registered";
    EXPECT_EQ(sm.datasetMetadata(dataset), nullptr) << "its loader metadata is registered";
    EXPECT_EQ(sm.sourceRecord(dataset), nullptr) << "its source record is registered";
    EXPECT_TRUE(sm.dataProcessorService().recipes().empty()) << "a filter over it survives";
    EXPECT_TRUE(sm.dataProcessorService().processorOutputTopics().empty()) << "a filter output survives";
    EXPECT_TRUE(sm.batchEngine().generatorIds().empty()) << "a marker rule over it survives";
    EXPECT_FALSE(sm.isLive(dataset)) << "it is live";
  }
};

// "Remove" on a paused stream's row (MainWindow::removeDatasets).
TEST_F(RemovalConformanceTest, RemovingAPausedStreamLeavesNothingOfIt) {
  const DatasetId dataset = startStream({});
  probe().watch(dataset, "robot/data", "value");
  ASSERT_TRUE(pumpUntil([&] { return probe().storedRows() >= 2; }));
  ASSERT_NO_FATAL_FAILURE(addTheRest(dataset, "robot/data", "value"));
  auto* pause = window_->findChild<QPushButton*>(u"buttonStreamingPause"_s);
  ASSERT_NE(pause, nullptr);
  pause->click();
  ASSERT_TRUE(pumpUntil([&] { return !streams().secondaryEngineForTests().listTopics(dataset).empty(); }))
      << "no paused rows";
  ASSERT_NO_FATAL_FAILURE(expectHoldsEverything(dataset));
  window_->removeDatasets({dataset});
  expectNothingOf(dataset);
}

// A first load the user discards from its row (FileLoader).
TEST_F(RemovalConformanceTest, DiscardingAFirstLoadLeavesNothingOfIt) {
  QObject context;
  PJ::IngestToken token{};
  bool discarded = false;
  QObject::connect(&sessionManager(), &PJ::SessionManager::ingestBegan, &context, [&](PJ::IngestToken began) {
    token = began;
    QTimer::singleShot(
        pj_app_test::kPastFlushInterval, &context, [] { pj_app_test::releaseFanoutProbeProgressStep(1); });
  });
  QObject::connect(
      &sessionManager(), &PJ::SessionManager::ingestProgressed, &context, [&](PJ::IngestToken, quint64 current) {
        if (current != 1) {
          return;
        }
        QTimer::singleShot(0, &context, [&] {
          ASSERT_NO_FATAL_FAILURE(addTheRest(token.dataset_id, "fanout_probe/value", "value"));
          ASSERT_NO_FATAL_FAILURE(expectHoldsEverything(token.dataset_id));
          discarded = sessionManager().requestCancel(token, /*keep_partial=*/false);
          pj_app_test::releaseFanoutProbeProgressStep(2);
        });
      });
  (void)pj_app_test::loadAndWait(
      loader(), file(u"discard.fanoutprobe"_s),
      fanoutHints(uR"({"display_suffix":"progressive","transforms":true})"_s));
  ASSERT_TRUE(discarded) << "the load was never discarded";
  expectNothingOf(token.dataset_id);
}

// A stream start the user cancels at its dialog (StreamingSourceManager). The plugin writes nothing
// before it starts; the test fills the dataset the start created, as a plugin's start() that writes and then fails
// would.
TEST_F(RemovalConformanceTest, CancellingAStreamStartAtItsDialogLeavesNothingOfItsDataset) {
  streams().onStartRequested(u"Mock Layout Stream"_s);
  ASSERT_TRUE(streams().hasPendingStart());
  const std::vector<DatasetId> datasets = sessionManager().dataEngine().listDatasets();
  ASSERT_EQ(datasets.size(), 1U);
  const DatasetId dataset = datasets.front();
  ASSERT_NO_FATAL_FAILURE(writeRows(dataset, "removal/value", 3));
  ASSERT_NO_FATAL_FAILURE(addTheRest(dataset, "removal/value", "value"));
  ASSERT_NO_FATAL_FAILURE(expectHoldsEverything(dataset));
  QDialog* dialog = nullptr;
  ASSERT_TRUE(pumpUntil([&] {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
      if (auto* candidate = qobject_cast<QDialog*>(widget); candidate != nullptr && candidate->isVisible()) {
        dialog = candidate;
      }
    }
    return dialog != nullptr;
  })) << "the plugin's dialog never opened";
  dialog->reject();
  ASSERT_TRUE(pumpUntil([&] { return !streams().hasPendingStart(); }));
  expectNothingOf(dataset);
}

}  // namespace
