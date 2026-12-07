// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The seeded operation driver: random sequences of what an agent and a user do, run against an offscreen window, with
// checks that need no expected value. An agent's operations go through the MCP tools over loopback, with the token the
// discovery file advertises, as a real agent's bridge sends them; the user's are the window's own entry points (Undo,
// Redo, the Pause button, "Remove all Datasets", File > Save and Load Layout, a dataset merge). Data enters through the
// production write path: the mock file source and the mock stream are plugins, and two in-process sources
// (loader_probe_sources.h) give a reload new content or a failure, and a load rows over several progress flushes.
//
// After every operation: the runtime audits (RuntimeAudit.h, on in every test run), the catalog equals what a full
// rebuild of it gives, and every derived value equals its recipe run afresh over its stored input (the value oracle).
// A stream publishes only the rows the driver releases (the mock's row budget), so a seed fixes what it publishes, and
// its stored rows must be exactly the released ones whatever pauses, resumes and stops came between (the pause
// equivalence): a pause holds the rows released since it began out of the primary until the resume, and a stop while
// paused drops them.
// Some operations carry their own check: undo then redo restores the workspace, an edit of the user's dock is one undo
// step, a layout saved, loaded and saved again is the same bytes, and "Remove all Datasets" leaves what a restart
// leaves.
//
// Each seed ends with what it ran: per operation, how often it ran and how often the app refused it or it changed
// nothing. A seed whose steps mostly changed nothing tested little, and fails.
//
// A failure prints the seed and the operations run. PJ_DRIVER_SEED=<n> runs one seed, PJ_DRIVER_STEPS=<n> sets the
// sequence length.

#include <gtest/gtest.h>

#include <QByteArray>
#include <QCoreApplication>
#include <QDialog>
#include <QDir>
#include <QDomDocument>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QPushButton>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QSignalBlocker>
#include <QSignalSpy>
#include <QStatusBar>
#include <QString>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "FileLoader.h"
#include "MainWindow.h"
#include "RuntimeAudit.h"
#include "StreamingSourceManager.h"
#include "marker_test_utils.h"
#include "mcp/McpProtocol.h"
#include "pj_datastore/data_processor.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/TabbedPlotWidget.h"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/BatchEngine.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DataProcessorService.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/SessionManager.h"
#include "pj_scripting/filter_catalogue.h"
#include "pj_widgets/Timeline.h"
#include "pj_widgets/VisualizationPlaceholderWidget.h"
#include "support/loader_probe_sources.h"
#include "support/loader_test_support.h"
#include "support/modal_answerer.h"
#include "support/preset_test_support.h"
#include "support/remove_all.h"
#include "support/restart_check.h"
#include "ui/CurveListPanel.h"

#ifndef PJ_MOCK_FILE_SOURCE_PLUGIN_PATH
#error "PJ_MOCK_FILE_SOURCE_PLUGIN_PATH must be defined"
#endif
#ifndef PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH
#error "PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH must be defined"
#endif

using json = nlohmann::json;  // NOLINT(readability-identifier-naming)
using namespace Qt::StringLiterals;

namespace {

using PJ::PresetTestPeer;
using pj_app_test::flushQueuedEvents;
using pj_app_test::pumpUntil;

constexpr int kDefaultSteps = 40;
// The share of a seed's steps that may be refused or change nothing (an undo the app refuses by design, a curve the
// plot already shows, no operation applying in the state reached). The fixed seeds stay at or under 15% over 40 steps
// and 8% over 120: twice the worst leaves room for refusals by design, while a seed past it spends its run on
// operations its generator should not have drawn.
constexpr double kMaxUnchangedShare = 0.3;
constexpr std::array<uint32_t, 12> kSeeds = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

std::optional<uint32_t> seedFromEnvironment() {
  bool ok = false;
  const uint32_t seed = qEnvironmentVariable("PJ_DRIVER_SEED").toUInt(&ok);
  return ok ? std::optional{seed} : std::nullopt;
}

int stepsFromEnvironment() {
  bool ok = false;
  const int steps = qEnvironmentVariable("PJ_DRIVER_STEPS").toInt(&ok);
  return ok && steps > 0 ? steps : kDefaultSteps;
}

// The Transform Editor's plugin id: what it creates is the user's, undoable.
constexpr const char* kTransformEditor = "toolbox-transform-editor";

// A saved layout parsed and written again, so line ends inside text compare as XML reads them. Tagged: on Windows, a
// layout saved, loaded and saved again changes the line ends of a Luau filter's script (seen on Windows CI, seed 6;
// not traced), which XML parsing normalizes. The tag goes with its fix.
QByteArray normalizedLayout(const QByteArray& layout) {
  QDomDocument doc;
  return doc.setContent(layout) ? doc.toByteArray(2) : layout;
}

// Whether a layout saved without sources names each curve of a plot once: it names a curve by topic and field only, so
// the same series of two files becomes one curve when loaded.
bool unboundKeepsEveryCurve(const QString& path) {
  QFile file(path);
  QDomDocument doc;
  if (!file.open(QIODevice::ReadOnly) || !doc.setContent(file.readAll())) {
    return false;
  }
  const QDomNodeList plots = doc.elementsByTagName(u"plot"_s);
  for (int i = 0; i < plots.size(); ++i) {
    QSet<QString> named;
    for (QDomElement curve = plots.at(i).firstChildElement(u"curve"_s); !curve.isNull();
         curve = curve.nextSiblingElement(u"curve"_s)) {
      const QString name = curve.attribute(u"topic"_s) + u'/' + curve.attribute(u"field"_s);
      if (named.contains(name)) {
        return false;
      }
      named.insert(name);
    }
  }
  return true;
}

// A layout with its dataset ids taken out: a reload mints new ones for the same data.
void removeDatasetIds(QDomElement element) {
  const QDomNamedNodeMap attributes = element.attributes();
  QStringList ids;
  for (int a = 0; a < attributes.size(); ++a) {
    if (const QString name = attributes.item(a).nodeName(); name.endsWith(u"dataset_id"_s)) {
      ids << name;
    }
  }
  for (const QString& name : ids) {
    element.removeAttribute(name);
  }
  for (QDomElement child = element.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
    removeDatasetIds(child);
  }
}

QByteArray withoutDatasetIds(const QByteArray& layout) {
  QDomDocument doc;
  if (!doc.setContent(layout)) {
    return layout;
  }
  removeDatasetIds(doc.documentElement());
  return doc.toByteArray(2);
}

// What the driver says to each question an operation raises, by the button it presses. A question with none of these
// stays open and fails the step: a new question on some path is worth knowing about.
const QStringList kConfirmations = {u"Delete"_s, u"Remove"_s, u"Merge"_s};

class OperationDriverTest : public ::testing::TestWithParam<uint32_t> {
 protected:
  void SetUp() override {
    ASSERT_TRUE(extensions_dir_.isValid());
    ASSERT_TRUE(data_dir_.isValid());
    ASSERT_TRUE(settings_dir_.isValid());
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir_.path());
    for (const char* plugin : {PJ_MOCK_FILE_SOURCE_PLUGIN_PATH, PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH}) {
      const QString path = QString::fromUtf8(plugin);
      ASSERT_TRUE(QFile::copy(path, extensions_dir_.filePath(QFileInfo(path).fileName())));
    }
    for (const QString& name : {u"a.mock"_s, u"b.mock"_s, u"c.mock"_s, u"p.reloadprobe"_s}) {
      files_.push_back(pj_app_test::makeMockFile(data_dir_, name).toStdString());
    }
    probe_file_ = files_.back();
    growing_file_ = pj_app_test::makeMockFile(data_dir_, u"grow.fanoutprobe"_s).toStdString();
    window_ = std::make_unique<PJ::MainWindow>(extensions_dir_.path());
    auto& plugins = app().extensionCatalog().pluginCatalog();
    pj_app_test::resetFanoutProbe();
    // A step between two releases can outlast the default under a sanitizer.
    pj_app_test::setFanoutProbeProgressTimeout(std::chrono::minutes(2));
    ASSERT_TRUE(plugins.registerStaticDataSource(pj_app_test::fanoutProbeVtable()));
    ASSERT_TRUE(plugins.registerStaticDataSource(pj_app_test::reloadProbeVtable()));
    QObject::connect(&app(), &PJ::AppSession::datasetsMerged, [this](PJ::DatasetId anchor) {
      merged_anchors_.insert(anchor);
      last_merge_anchor_ = anchor;
      rules_run_since_merge_[anchor].clear();
      ++merges_;
    });
    // A merged rule runs again on a change of its rule or its input: its set is then a run's, which the oracle checks.
    // Seen through the coalesced runningChanged, a run may finish unseen: its rule then stays unchecked.
    QObject::connect(&app().sessionManager().batchEngine(), &PJ::BatchEngine::runningChanged, [this] {
      const PJ::BatchEngine& rules = app().sessionManager().batchEngine();
      for (const std::string& id : rules.runningIds()) {
        for (const PJ::BatchEngine::GeneratorRecipe& rule : rules.recipes()) {
          if (rule.id == id && rules_run_since_merge_.contains(rule.dataset_id)) {
            rules_run_since_merge_[rule.dataset_id].insert(id);
          }
        }
      }
    });
    // Shown, as a user's is: a hidden window's splitters report sizes no user sees, which layouts then save.
    window_->resize(1400, 820);
    window_->show();
    startAnswering();
    // The Transform Editor is not installed here: name it, so its transforms are the user's to delete.
    app().extensionCatalog().setCustomTopicsEditorIdForTest(QString::fromLatin1(kTransformEditor));
    window_->openMcpPublicAccess();
    QFile discovery(QDir(PJ::mcp::instancesDir()).filePath(u"%1.json"_s.arg(QCoreApplication::applicationPid())));
    ASSERT_TRUE(discovery.open(QIODevice::ReadOnly)) << "no discovery file: public access did not open";
    const json advertised = json::parse(discovery.readAll().toStdString(), nullptr, false);
    port_ = static_cast<quint16>(advertised.value("port", 0));
    token_ = advertised.value("token", "");
    ASSERT_NE(port_, 0);
    ASSERT_FALSE(token_.empty());
    const json tools = rpc({{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}});
    for (const json& tool : tools.value("result", json::object()).value("tools", json::array())) {
      if (tool.value("name", "") == "add_filter") {
        filters_ = tool["inputSchema"]["properties"]["filter"].value("enum", std::vector<std::string>{});
      }
    }
    ASSERT_FALSE(filters_.empty()) << "add_filter lists no filter";
  }

  void TearDown() override {
    if (HasFailure() && seed_.has_value()) {
      std::fprintf(stderr, "operation driver: seed %u failed (PJ_DRIVER_SEED=%u replays it)\n", *seed_, *seed_);
    }
    // A run that returned early leaves the growing load parked on its next release: teardown would wait for it.
    pj_app_test::releaseFanoutProbeProgressStep(3);
    answerer_.reset();
    window_.reset();
  }

  void startAnswering() {
    answerer_ = std::make_unique<pj_app_test::ModalAnswerer>();
    answerer_->every(pj_app_test::messageBoxWithButton(kConfirmations), [this](QWidget* box) {
      note(
          "  answered '" + box->windowTitle().toStdString() + "' with '" +
          pj_app_test::clickMessageBoxButton(box, kConfirmations).toStdString() + "'");
    });
  }

  // Each operation and reply, as it happens: on a failure or a timeout, the output shows what ran.
  void note(std::string line) {
    std::fprintf(stderr, "driver: %s\n", line.c_str());
  }

  // One JSON-RPC exchange over loopback HTTP; null when the connection fails or the reply does not parse.
  json rpc(const json& message) const {
    QTcpSocket socket;
    socket.connectToHost(QHostAddress::LocalHost, port_);
    if (!pumpUntil([&] { return socket.state() == QAbstractSocket::ConnectedState; })) {
      return nullptr;
    }
    const QByteArray body = QByteArray::fromStdString(message.dump());
    socket.write(
        "POST /mcp HTTP/1.1\r\nAuthorization: Bearer " + QByteArray::fromStdString(token_) +
        "\r\nX-PJ-Client: driver\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    QByteArray received;
    const bool closed = pumpUntil(
        [&] {
          received += socket.readAll();
          return socket.state() == QAbstractSocket::UnconnectedState;
        },
        60000);
    EXPECT_TRUE(closed) << "no MCP reply to " << message.dump();
    received += socket.readAll();
    const qsizetype header_end = received.indexOf("\r\n\r\n");
    return header_end < 0 ? json(nullptr) : json::parse(received.mid(header_end + 4).toStdString(), nullptr, false);
  }

  struct ToolReply {
    json value;  // the result text parsed as JSON, or a string
    bool error = true;
  };

  // Calls agent tool `tool`; the reply's text, parsed when it is JSON.
  ToolReply call(const std::string& tool, const json& args) {
    const json answer = rpc(
        {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", tool}, {"arguments", args}}}});
    const json result = answer.is_object() ? answer.value("result", json::object()) : json::object();
    const json content = result.value("content", json::array());
    const std::string text = content.empty() ? std::string() : content[0].value("text", "");
    // A success carries no isError.
    const bool error = !answer.is_object() || answer.contains("error") || result.value("isError", false);
    ToolReply reply{.value = json::parse(text, nullptr, false), .error = error};
    if (reply.value.is_discarded()) {
      reply.value = text;
    }
    const std::string shown = reply.value.dump().substr(0, 160);
    note("  " + std::string(reply.error ? "refused: " : "-> ") + shown);
    if (reply.error && tool != "widget_state") {
      refused_ = true;
    }
    return reply;
  }

  [[nodiscard]] PJ::AppSession& app() const {
    return PresetTestPeer::session(*window_);
  }
  [[nodiscard]] PJ::StreamingSourceManager& streams() const {
    return PresetTestPeer::streams(*window_);
  }
  [[nodiscard]] PJ::FileLoader& loader() const {
    return PresetTestPeer::fileLoader(*window_);
  }
  // A merge's consumed datasets stay listed, merged away: their data is the anchor's.
  [[nodiscard]] std::vector<PJ::DatasetId> datasets() const {
    const PJ::DataEngine& engine = app().sessionManager().dataEngine();
    std::vector<PJ::DatasetId> listed = engine.listDatasets();
    std::erase_if(listed, [&engine](PJ::DatasetId dataset) { return engine.isMergedAway(dataset); });
    return listed;
  }
  [[nodiscard]] std::vector<PJ::DatasetId> liveStreams() const {
    std::vector<PJ::DatasetId> live;
    for (const PJ::DatasetId dataset : datasets()) {
      if (!streams().layoutSourceId(dataset).isEmpty()) {
        live.push_back(dataset);
      }
    }
    return live;
  }
  [[nodiscard]] QPushButton* pauseButton() const {
    return window_->findChild<QPushButton*>(u"buttonStreamingPause"_s);
  }
  [[nodiscard]] bool paused() const {
    return pauseButton() != nullptr && pauseButton()->isChecked();
  }
  // The scalar series each dataset holds, as "label:topic/field".
  [[nodiscard]] std::vector<std::string> seriesPaths() const {
    std::vector<std::string> paths;
    for (const PJ::CurveDescriptor& curve : app().catalogModel().curves()) {
      const auto label = app().catalogModel().datasetLabel(curve.dataset_id);
      if (label.has_value()) {
        paths.push_back((*label + u':' + curve.topic_name + u'/' + curve.field_name).toStdString());
      }
    }
    std::ranges::sort(paths);
    return paths;
  }
  // The first dock of the user's current tab, holding a plot.
  [[nodiscard]] PJ::DockWidget* userDock() const {
    auto* tabs = window_->findChild<PJ::TabbedPlotWidget*>(u"tabbedPlotWidget"_s);
    PJ::PlotDocker* docker = tabs != nullptr ? tabs->currentTab() : nullptr;
    PJ::DockWidget* dock = docker != nullptr ? docker->plotAt(0) : nullptr;
    if (dock != nullptr && dock->plotWidget() == nullptr) {
      // An empty dock becomes a plot the way a user makes one, by its placeholder's plot icon: its undo step included.
      auto* placeholder = dock->findChild<PJ::VisualizationPlaceholderWidget*>();
      if (placeholder == nullptr || !placeholder->isVisibleTo(dock)) {
        return nullptr;  // another widget family
      }
      emit placeholder->visualizationRequested(PJ::VisualizationKind::kPlot);
    }
    return dock != nullptr && dock->plotWidget() != nullptr ? dock : nullptr;
  }

  template <typename Container>
  const auto& pick(const Container& from) {
    const auto at = std::uniform_int_distribution<std::ptrdiff_t>(0, std::ssize(from) - 1)(rng_);
    return *std::next(std::begin(from), at);
  }

  // --- Operations. Each returns false when it does not apply to the current state, and runs nothing then. ---

  // The probe file takes its content from the config: opened again, it is a reload with new rows.
  // A load waits for the one in flight, which waits for the driver's next step: not while one runs.
  bool openFile() {
    if (loader().isBusy()) {
      return false;
    }
    const std::string& path = pick(files_);
    json args = {{"path", path}};
    if (path == probe_file_) {
      args["config"] = {
          {"first_value", static_cast<int>(rng_() % 100) - 50}, {"rows", 2 + static_cast<int>(rng_() % 5)}};
    }
    note("open_file " + QFileInfo(QString::fromStdString(path)).fileName().toStdString() + " " + args.dump());
    (void)call("open_file", args);
    return true;
  }

  // The datasets a file loaded and a reload can read again.
  [[nodiscard]] std::vector<PJ::DatasetId> fileDatasets() const {
    std::vector<PJ::DatasetId> files;
    for (const PJ::DatasetId dataset : datasets()) {
      if (!app().sessionManager().datasetSourcePath(dataset).isEmpty()) {
        files.push_back(dataset);
      }
    }
    return files;
  }

  [[nodiscard]] bool loaded(const std::string& path) const {
    return std::ranges::any_of(datasets(), [this, &path](PJ::DatasetId dataset) {
      return app().sessionManager().datasetSourcePath(dataset).toStdString() == path;
    });
  }

  // reload_file: the file read again with the configuration it was loaded with, committed in place.
  bool reloadFile() {
    const std::vector<PJ::DatasetId> files = fileDatasets();
    if (files.empty() || loader().isBusy()) {
      return false;
    }
    const PJ::DatasetId dataset = pick(files);
    note("reload_file " + std::to_string(dataset));
    (void)call("reload_file", {{"dataset", dataset}});
    return true;
  }

  // The loaded probe file opened again with a source that fails once it has started: the reload rolls back, and the
  // dataset keeps what it had.
  bool failingReload() {
    if (!loaded(probe_file_) || loader().isBusy()) {
      return false;
    }
    note("open_file p.reloadprobe with a source that fails: the reload rolls back");
    const ToolReply reply =
        call("open_file", {{"path", probe_file_}, {"config", {{"stop_failure", "the source went away"}}}});
    EXPECT_TRUE(reply.error) << "a reload whose source failed was reported as loaded";
    refused_ = false;  // its failure is the operation
    EXPECT_TRUE(loaded(probe_file_)) << "a reload that rolled back took its dataset with it";
    return true;
  }

  // A load whose rows arrive over several progress flushes, one per step the release timer lets through, while the
  // next operations run: open_file returns its job at once (wait_s 0).
  bool startGrowingLoad() {
    if (loader().isBusy()) {
      return false;
    }
    pj_app_test::resetFanoutProbe();
    released_steps_ = 0;
    note("open_file grow.fanoutprobe, three rows over three flushes, wait_s 0");
    const ToolReply reply =
        call("open_file", {{"path", growing_file_}, {"config", {{"display_suffix", "progressive"}}}, {"wait_s", 0}});
    // FileLoader sets the load's dataset and starts its flush clock together, before its worker runs.
    growing_ = !reply.error && pumpUntil([this] { return loader().activeLoadDatasetId() != 0; }, 120000);
    growing_dataset_ = loader().activeLoadDatasetId();
    return true;
  }

  // Rows of `dataset`'s fan-out probe topic its loads have published.
  [[nodiscard]] std::size_t probeRowsPublished(PJ::DatasetId dataset) const {
    const auto scalar = app().catalogModel().findScalarForMarkerKey(dataset, "fanout_probe/value/value");
    return scalar.has_value() ? stored(scalar->topic_id, scalar->column_index).size() : 0;
  }

  // The growing load writes one row per driver step, and the step ends once that row is published: every step sees
  // the same rows on any machine. FileLoader publishes at a progress update past its flush interval since its last
  // flush (or its worker's launch), so each release waits that interval out first. The step after the last row waits
  // for the load to end.
  void advanceTheGrowingLoad() {
    if (!growing_) {
      return;
    }
    QElapsedTimer waited;
    waited.start();
    (void)pumpUntil([&waited] { return waited.elapsed() > pj_app_test::kPastFlushInterval.count(); });
    pj_app_test::releaseFanoutProbeProgressStep(++released_steps_);
    const auto ended = [this] { return loader().activeLoadDatasetId() != growing_dataset_; };
    EXPECT_TRUE(pumpUntil(
        [&] { return ended() || probeRowsPublished(growing_dataset_) >= static_cast<std::size_t>(released_steps_); },
        120000))
        << "row " << released_steps_ << " of the growing load was not published";
    // An unload or a removal of its dataset can end it before its last row.
    if (ended() || released_steps_ >= 3) {
      EXPECT_TRUE(pumpUntil([this] { return !loader().isBusy(); }, 120000)) << "the growing load never finished";
      growing_ = false;
    }
  }

  // The curve tree's Merge on two datasets, answered "Merge": DatasetMergeActions, as the user does it. Neither may be
  // a live stream, and their object topics must not conflict: the app refuses those with a warning instead.
  bool mergeTwoDatasets() {
    if (loader().isBusy()) {
      return false;
    }
    std::vector<PJ::DatasetId> candidates;
    const std::vector<PJ::DatasetId> live = liveStreams();
    for (const PJ::DatasetId dataset : datasets()) {
      if (std::ranges::find(live, dataset) == live.end() && dataset != app().activeStreamingDataset()) {
        candidates.push_back(dataset);
      }
    }
    if (candidates.size() < 2) {
      return false;
    }
    std::ranges::shuffle(candidates, rng_);
    const PJ::DatasetId first = candidates[0];
    const PJ::DatasetId second = candidates[1];
    if (!app().objectMergeConflicts({first, second}).empty()) {
      return false;
    }
    note("merge datasets " + std::to_string(first) + " and " + std::to_string(second));
    const int merges = merges_;  // the answer can come, and the merge run, before the emit returns
    emit window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s)->mergeDatasetsRequested({first, second});
    if (!pumpUntil([&] { return merges_ > merges; }, 5000)) {
      note("  -> nothing merged");
      refused_ = true;
    } else {
      budgets_.erase(last_merge_anchor_ == first ? second : first);  // merged away into the anchor
    }
    return true;
  }

  bool unloadFile() {
    const std::vector<PJ::DatasetId> loaded = datasets();
    if (loaded.empty()) {
      return false;
    }
    const PJ::DatasetId dataset = pick(loaded);
    note("unload_file " + std::to_string(dataset));
    if (!call("unload_file", {{"dataset", dataset}}).error) {
      budgets_.erase(dataset);
    }
    return true;
  }

  bool startStream() {
    const std::string topic = "s" + std::to_string(++streams_started_) + "/data";
    const std::string budget_file =
        data_dir_.filePath(QString::fromStdString("budget-" + topic.substr(0, topic.find('/')))).toStdString();
    note("start_stream " + topic);
    const ToolReply reply = call(
        "start_stream",
        {{"source", "Mock Layout Stream"}, {"config", {{"topic", topic}, {"budget_file", budget_file}}}});
    const PJ::DatasetId started =
        !reply.error && reply.value.is_object() ? reply.value.value("dataset_id", PJ::DatasetId{0}) : PJ::DatasetId{0};
    if (started == 0) {
      note("  -> not started");
      refused_ = true;
      return true;
    }
    const std::vector<PJ::DatasetId> live = liveStreams();
    EXPECT_NE(std::ranges::find(live, started), live.end()) << "start_stream's dataset is not live";
    budgets_[started] = {.file = budget_file, .topic = topic};
    return true;
  }

  // Releases a few rows of a running stream and waits until they are stored (in the paused buffer while paused) and,
  // running, until an ingest tick has announced them, so the filters have consumed them.
  bool releaseRows() {
    std::vector<PJ::DatasetId> budgeted;
    for (const PJ::DatasetId dataset : liveStreams()) {
      if (budgets_.contains(dataset)) {
        budgeted.push_back(dataset);
      }
    }
    if (budgeted.empty()) {
      return false;
    }
    const PJ::DatasetId dataset = pick(budgeted);
    Budget& budget = budgets_[dataset];
    const int rows = std::uniform_int_distribution<int>(1, 6)(rng_);
    budget.released += rows;
    note("release " + std::to_string(rows) + " rows of " + budget.topic);
    QSignalSpy ingested(&app().sessionManager(), &PJ::SessionManager::samplesIngested);
    QFile file(QString::fromStdString(budget.file));
    EXPECT_TRUE(file.open(QIODevice::WriteOnly | QIODevice::Truncate));
    file.write(QByteArray::number(budget.released));
    file.close();
    const auto stored_rows = [&] {
      return rowsOf(app().sessionManager().dataEngine(), dataset, budget.topic).size() +
             rowsOf(streams().secondaryEngineForTests(), dataset, budget.topic).size();
    };
    EXPECT_TRUE(pumpUntil([&] { return std::cmp_greater_equal(stored_rows(), budget.released); }))
        << budget.topic << ": " << stored_rows() << " of the " << budget.released << " released rows arrived";
    if (!paused_) {
      ingested.clear();  // a tick from here on ran after the rows were stored, so its processors consumed them
      const auto announced = [&] {
        const auto topic = topicOf(app().sessionManager().dataEngine(), dataset, budget.topic);
        for (const QList<QVariant>& emission : ingested) {
          if (topic.has_value() && emission.at(0).value<QVector<PJ::TopicId>>().contains(*topic) &&
              emission.at(1).toBool()) {
            return true;
          }
        }
        return false;
      };
      EXPECT_TRUE(pumpUntil(announced)) << budget.topic << ": no ingest tick announced the released rows";
    }
    return true;
  }

  bool stopStream() {
    const std::vector<PJ::DatasetId> live = liveStreams();
    if (live.empty()) {
      return false;
    }
    const PJ::DatasetId dataset = pick(live);
    note("stop_stream " + std::to_string(dataset));
    (void)call("stop_stream", {{"dataset", dataset}});
    if (paused_) {
      if (const auto budget = budgets_.find(dataset); budget != budgets_.end()) {
        budget->second.released = budget->second.released_at_pause;  // a stop while paused drops the paused rows
      }
    }
    return true;
  }

  bool pause() {
    if (paused_ || pauseButton() == nullptr || liveStreams().empty()) {
      return false;
    }
    note("pause");
    for (auto& [_dataset, budget] : budgets_) {
      budget.released_at_pause = budget.released;
    }
    pauseButton()->click();
    paused_ = true;
    return true;
  }

  bool resume() {
    if (!paused_) {
      return false;
    }
    note("resume");
    pauseButton()->click();
    paused_ = false;
    return true;
  }

  bool addFilter() {
    const std::vector<std::string> inputs = seriesPaths();
    if (inputs.empty()) {
      return false;
    }
    const std::string name = "f" + std::to_string(++series_made_);
    const std::string& input = pick(inputs);
    const std::string& filter = pick(filters_);
    note("add_filter " + name + " = " + filter + "(" + input + ")");
    if (!call("add_filter", {{"input", input}, {"filter", filter}, {"name", name}}).error) {
      agent_series_.push_back(name);
    }
    return true;
  }

  bool addScriptSeries() {
    const std::vector<std::string> inputs = seriesPaths();
    if (inputs.empty()) {
      return false;
    }
    const std::string name = "s" + std::to_string(++series_made_);
    const std::string& input = pick(inputs);
    note("add_script_series " + name + " = 2 * " + input);
    const std::string script =
        "return { name = \"doubled\", create = function(params) return { calculate = function(t, v) return v * 2 end } "
        "end }";
    if (!call("add_script_series", {{"name", name}, {"inputs", {input}}, {"script", script}}).error) {
      agent_series_.push_back(name);
    }
    return true;
  }

  bool removeScriptSeries() {
    if (agent_series_.empty()) {
      return false;
    }
    const std::string name = pick(agent_series_);
    note("remove_script_series " + name);
    if (!call("remove_script_series", {{"name", name}}).error) {
      std::erase(agent_series_, name);
    }
    return true;
  }

  // The Transform Editor's apply: a transform the user owns, so not history-exempt, over the inputs an agent series
  // resolved. Installed as the plugin's pj.data_processors.v1 call does, then recorded as its history step.
  bool applyUserTransform() {
    PJ::DataProcessorService& processors = app().sessionManager().dataProcessorService();
    const std::vector<PJ::DataProcessorService::TransformRecipe> recipes = processors.transformRecipes();
    std::vector<const PJ::DataProcessorService::TransformRecipe*> mine;
    std::vector<const PJ::DataProcessorService::TransformRecipe*> agents;
    for (const auto& recipe : recipes) {
      (recipe.owner_plugin == kTransformEditor ? mine : agents).push_back(&recipe);
    }
    std::vector<std::string> inputs;
    std::string id;
    if (!mine.empty() && rng_() % 2 == 0) {  // a Modify
      const auto* recipe = pick(mine);
      inputs = recipe->inputs;
      id = recipe->user_id;
    } else if (!agents.empty()) {
      // An agent series' output: unique by name, where the files' topics are not.
      inputs = {pick(agents)->outputs.front() + "/value"};
      id = "u" + std::to_string(++series_made_);
    } else {
      return false;
    }
    const int factor = static_cast<int>(rng_() % 5) + 2;
    note("transform editor applies " + id + " = " + std::to_string(factor) + " * " + inputs.front());
    const std::string script = "-- pj-script: luau\nreturn { id=\"" + id + "\", name=\"Scaled\", output=\"same\",\n" +
                               "  create = function(p) return { calculate = function(t, v) return " +
                               std::to_string(factor) + " * v end } end }\n";
    const auto applied =
        processors.upsertTransform(kTransformEditor, id, {inputs.front()}, {"user/" + id}, script, "{}");
    if (!applied.has_value()) {
      note("  -> refused: " + applied.error());
      refused_ = true;
      return true;
    }
    PresetTestPeer::syncCustomTopicsPanel(*window_);
    PresetTestPeer::recordDiscreteState(*window_);  // what plugin_history_step_ does when the call returns
    return true;
  }

  // The Custom Topics panel's Delete on a transform the user owns.
  bool deleteUserTransform() {
    QStringList keys;
    for (const PJ::CatalogItem& item : app().catalogModel().items()) {
      if (item.topic_name.startsWith(u"user/"_s)) {
        keys << item.key;
      }
    }
    if (keys.isEmpty()) {
      return false;
    }
    const QString& key = pick(keys);
    note("custom topics: delete " + key.toStdString());
    emit window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s)->deleteCustomTopicsRequested({key});
    return true;
  }

  bool createMarkers() {
    const std::vector<std::string> inputs = seriesPaths();
    if (inputs.empty()) {
      return false;
    }
    const std::string& series = pick(inputs);
    note("create_markers " + series + " > 0.5");
    (void)call("create_markers", {{"series", series}, {"comparison", ">"}, {"threshold", 0.5}});
    return true;
  }

  // An edit of the user's dock through set_widget_state: `edit` changes its saved state. A change is one undo step.
  bool editUserDock(const std::string& what, const std::function<bool(QDomDocument&)>& edit) {
    PJ::DockWidget* dock = userDock();
    if (dock == nullptr) {
      return false;
    }
    const std::string id = dock->stateId().toStdString();
    const ToolReply got = call("widget_state", {{"action", "get"}, {"dock", id}});
    if (got.error || !got.value.is_object()) {
      return false;
    }
    const std::string before = got.value.value("xml", "");
    QDomDocument doc;
    if (!doc.setContent(QString::fromStdString(before))) {
      return false;
    }
    if (!edit(doc)) {
      return false;
    }
    note("set_widget_state " + id + ": " + what);
    const std::size_t steps = PresetTestPeer::undoStates(*window_);
    const ToolReply set = call("set_widget_state", {{"dock", id}, {"xml", doc.toString().toStdString()}});
    const ToolReply after = call("widget_state", {{"action", "get"}, {"dock", id}});
    if (!set.error && !after.error && after.value.is_object() && after.value.value("xml", "") == before) {
      refused_ = true;
    }
    // A set that leaves the dock as it was (a curve it already shows) records nothing. A live stream moves the plot's
    // range, so the dock's state tells nothing then.
    if (!set.error && !after.error && after.value.is_object() && after.value.value("xml", "") != before &&
        liveStreams().empty()) {
      EXPECT_EQ(PresetTestPeer::undoStates(*window_), std::min(steps + 1, PresetTestPeer::undoCapacity()))
          << "an edit of the user's dock is one undo step";
    }
    return true;
  }

  bool addCurveToUserPlot() {
    const std::vector<std::string> inputs = seriesPaths();
    if (inputs.empty()) {
      return false;
    }
    const QString path = QString::fromStdString(pick(inputs));
    const QString series = path.section(u':', 1);
    PJ::DatasetId dataset = 0;  // the files share their topic names
    for (const auto& [id, label] : app().catalogModel().datasets()) {
      if (label == path.section(u':', 0, 0)) {
        dataset = id;
      }
    }
    return editUserDock("curve " + path.toStdString(), [dataset, &series](QDomDocument& doc) {
      QDomElement curve = doc.createElement(u"curve"_s);
      curve.setAttribute(u"dataset_id"_s, QString::number(dataset));
      curve.setAttribute(u"topic"_s, series.section(u'/', 0, -2));
      curve.setAttribute(u"field"_s, series.section(u'/', -1));
      doc.documentElement().appendChild(curve);
      return true;
    });
  }

  bool restyleUserPlot() {
    static const QStringList kStyles = {u"Lines"_s,  u"Dots"_s,  u"LinesAndDots"_s,
                                        u"Sticks"_s, u"Steps"_s, u"StepsInverted"_s};
    const QString& style = pick(kStyles);
    return editUserDock("style " + style.toStdString(), [&style](QDomDocument& doc) {
      doc.documentElement().setAttribute(u"style"_s, style);
      return true;
    });
  }

  bool undo() {
    if (PresetTestPeer::undoStates(*window_) <= 1) {
      return false;
    }
    note("undo");
    undoOrRedo(/*undo=*/true);
    return true;
  }

  bool redo() {
    if (PresetTestPeer::redoStates(*window_) == 0) {
      return false;
    }
    note("redo");
    undoOrRedo(/*undo=*/false);
    return true;
  }

  // Undo or Redo; whether it applied. A refused restore leaves both stacks as they were and runs no audit, so it must
  // be one the app refuses by design, with its reason in the status bar (an undo that would take a protected
  // series' input), never the generic "Unable to restore".
  bool undoOrRedo(bool undo) {
    const std::size_t undo_states = PresetTestPeer::undoStates(*window_);
    const std::size_t redo_states = PresetTestPeer::redoStates(*window_);
    window_->statusBar()->clearMessage();
    undo ? PresetTestPeer::undo(*window_) : PresetTestPeer::redo(*window_);
    if (PresetTestPeer::undoStates(*window_) == undo_states && PresetTestPeer::redoStates(*window_) == redo_states) {
      const QString reason = window_->statusBar()->currentMessage();
      note("  -> refused: " + reason.toStdString());
      refused_ = true;
      EXPECT_FALSE(reason.isEmpty() || reason.startsWith(u"Unable to restore"_s))
          << (undo ? "the undo" : "the redo") << " was refused with no reason: " << reason.toStdString();
      return false;
    }
    EXPECT_EQ(PresetTestPeer::undoStates(*window_), undo ? undo_states - 1 : undo_states + 1);
    EXPECT_EQ(PresetTestPeer::redoStates(*window_), undo ? redo_states + 1 : redo_states - 1);
    return true;
  }

  // Undo then redo gives back the workspace. Only without a stream, whose data moves the views between captures.
  bool undoThenRedo() {
    if (PresetTestPeer::undoStates(*window_) <= 1 || !liveStreams().empty() || loader().isBusy()) {
      return false;
    }
    note("undo, redo");  // the redo's runtime audit checks it restores the state before the undo
    if (undoOrRedo(/*undo=*/true)) {
      flushQueuedEvents();
      undoOrRedo(/*undo=*/false);
    }
    flushQueuedEvents();
    return true;
  }

  bool removeAll() {
    auto* panel = window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s);
    // A load in flight runs on after "Remove all" (ARCHITECTURE "Known gaps"): what it adds lands in the emptied
    // session, which is then no restart.
    if (panel == nullptr || loader().isBusy()) {
      return false;
    }
    note("remove all datasets");
    removeAllFromTheMenu(*panel);
    budgets_.clear();
    paused_ = false;  // a wipe ends the pause
    PJ::expectWhatARestartLeaves(*window_);
    return true;
  }

  // In the data folder by its canonical path, as the data files are (makeMockFile): a load resolves the sources
  // against the layout's folder, and the macOS temp folder sits behind a symlink (/var -> /private/var).
  [[nodiscard]] QString layoutPath(const QString& name) const {
    return QDir(QFileInfo(data_dir_.path()).canonicalFilePath()).filePath(name);
  }

  void removeAllFromTheMenu(PJ::CurveListPanel& panel) {
    answerer_.reset();  // the helper answers its own question, and counts it
    pj_app_test::removeAllFromTheMenu(panel);
    startAnswering();
    agent_series_.clear();
  }

  // The two saved layouts are the same, the tagged defect aside, and with `ignore_dataset_ids` the ids a reload mints.
  static void expectSameLayouts(
      const QString& first, const QString& second, bool ignore_dataset_ids, const char* what) {
    const auto read = [ignore_dataset_ids](const QString& path) {
      QFile file(path);
      const QByteArray layout = normalizedLayout(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray());
      return ignore_dataset_ids ? withoutDatasetIds(layout) : layout;
    };
    const std::string changed = PJ::audit::firstDifference(read(first), read(second)).toStdString();
    EXPECT_TRUE(changed.empty()) << what << ", " << changed;
  }

  // A restart with this layout: File > Save Layout bound to its data sources, "Remove all Datasets", then the layout
  // opened as `-l` opens it at startup: its plots restore first and its curves bind as its files reload. Saved again,
  // it is the same layout, its dataset ids aside (a reload mints new ones). Only without a stream: a layout restarts
  // none.
  bool restartWithLayout() {
    const std::vector<PJ::DatasetId> loaded_ids = datasets();
    const std::size_t loaded = loaded_ids.size();
    // A stream's dataset outlives the stream, and a merge's holds more than its file: no layout brings either back.
    const bool files_only = std::ranges::none_of(
        loaded_ids, [this](PJ::DatasetId id) { return stream_datasets_.contains(id) || merged_anchors_.contains(id); });
    if (!liveStreams().empty() || paused() || loaded == 0 || !files_only || loader().isBusy()) {
      return false;
    }
    note("save the layout with its sources, remove all, load it");
    const QString first = layoutPath(u"restart_first.pj4.xml"_s);
    const QString second = layoutPath(u"restart_second.pj4.xml"_s);
    PresetTestPeer::saveLayoutFile(*window_, first, /*include_data_source=*/true);
    removeAllFromTheMenu(*window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s));
    QSignalSpy settled(window_.get(), &PJ::MainWindow::layoutRestoreSettled);
    window_->loadAtStartup({}, first, /*interactive=*/false);  // plotjuggler4 -l <first>
    EXPECT_TRUE(pumpUntil([&] { return !settled.isEmpty() && datasets().size() == loaded; }))
        << "the layout settled with " << datasets().size() << " of its " << loaded << " datasets";
    flushQueuedEvents();
    PresetTestPeer::saveLayoutFile(*window_, second, /*include_data_source=*/true);
    expectSameLayouts(first, second, /*ignore_dataset_ids=*/true, "a layout restarted with its data changed");
    return true;
  }

  // File > Save Layout, File > Load Layout of that file, File > Save Layout again: the same bytes. Only without a
  // stream (its data moves the views) and with sources left out, so the load replaces no data.
  bool saveLoadSave() {
    if (!liveStreams().empty() || paused() || loader().isBusy()) {
      return false;
    }
    note("save layout, load it, save again");
    const QString first = layoutPath(u"first.pj4.xml"_s);
    const QString second = layoutPath(u"second.pj4.xml"_s);
    PresetTestPeer::saveLayoutFile(*window_, first, /*include_data_source=*/false);
    if (!unboundKeepsEveryCurve(first)) {
      note("  a plot shows one series of two files, which a layout without sources cannot keep apart: not loaded");
      refused_ = true;
      return true;
    }
    QSignalSpy settled(window_.get(), &PJ::MainWindow::layoutRestoreSettled);
    PresetTestPeer::loadLayoutFile(*window_, first);
    EXPECT_TRUE(pumpUntil([&] { return !settled.isEmpty(); })) << "the layout load never settled";
    flushQueuedEvents();
    PresetTestPeer::saveLayoutFile(*window_, second, /*include_data_source=*/false);
    expectSameLayouts(first, second, /*ignore_dataset_ids=*/false, "a layout saved, loaded and saved again changed");
    // Agent series in the layout come back as the user's, so they are no longer the agent's to remove.
    agent_series_.clear();
    return true;
  }

  // --- Checks after every operation. ---

  // The catalog the incremental path built equals one built from scratch over the same stores, which leaves the app's
  // catalog as it is. Only without a stream, whose writers add topics between the two.
  void expectTheCatalogEqualsARebuild() {
    if (!liveStreams().empty()) {
      return;
    }
    PJ::CatalogModel& catalog = app().catalogModel();
    catalog.rebuildIfChanged();  // what its ingest timer does once the deferral ends
    PJ::CatalogModel fresh(&app().sessionManager());
    const QSignalBlocker quiet(fresh);  // its itemsAdded would publish shared markers into the session
    fresh.rebuildFromDatastore();
    const auto by_key = [](const PJ::CatalogModel& model) {
      std::map<QString, PJ::CatalogItem> items;
      for (const PJ::CatalogItem& item : model.items()) {
        items.emplace(item.key, item);
      }
      return items;
    };
    const std::map<QString, PJ::CatalogItem> incremental = by_key(catalog);
    const std::map<QString, PJ::CatalogItem> rebuilt = by_key(fresh);
    EXPECT_TRUE(incremental == rebuilt) << "the catalog differs from a full rebuild: " << incremental.size()
                                        << " items, rebuilt " << rebuilt.size();
  }

  // Once no undo step is pending, the newest one is the workspace as it is: a change that records none would leave
  // the user's next undo to skip it. A stream or a load in flight moves the plots' views and records nothing, so not
  // while one runs, nor until a step is recorded after it.
  void expectTheHistoryIsCurrent() {
    ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::historySettled(*window_); }));
    const std::optional<PresetTestPeer::Workspace> tip = PresetTestPeer::historyTip(*window_);
    ASSERT_TRUE(tip.has_value());
    if (!liveStreams().empty() || paused() || loader().isBusy()) {
      tip_under_stream_ = tip->xml;
      return;
    }
    if (tip_under_stream_ == tip->xml) {
      return;
    }
    tip_under_stream_.reset();
    const QStringList stale = PresetTestPeer::historyDifferences(
        *window_, *tip, PresetTestPeer::capture(*window_, PJ::SnapshotScope::kHistory));
    EXPECT_TRUE(stale.isEmpty()) << "the newest undo step is not the workspace: " << stale.join(u"; "_s).toStdString();
  }

  [[nodiscard]] static std::optional<PJ::TopicId> topicOf(
      const PJ::DataEngine& engine, PJ::DatasetId dataset, const std::string& name) {
    const PJ::DataReader reader(engine);
    for (const PJ::TopicId topic : reader.listTopics(dataset)) {
      if (const auto meta = reader.getMetadata(topic); meta.has_value() && meta->name == name) {
        return topic;
      }
    }
    return std::nullopt;
  }

  // The rows of a stream's one topic as `engine` stores them, its first column.
  [[nodiscard]] static std::vector<std::pair<PJ::Timestamp, double>> rowsOf(
      const PJ::DataEngine& engine, PJ::DatasetId dataset, const std::string& name) {
    std::vector<std::pair<PJ::Timestamp, double>> rows;
    const auto topic = topicOf(engine, dataset, name);
    if (!topic.has_value()) {
      return rows;
    }
    const PJ::DataReader reader(engine);
    const auto series = reader.series(*topic, 0);
    for (std::size_t i = 0; series.has_value() && i < series->size(); ++i) {
      if (const auto sample = series->sampleAt(i); sample.has_value()) {
        rows.emplace_back(sample->timestamp, sample->value);
      }
    }
    return rows;
  }

  // --- The pause equivalence: a stream's dataset holds exactly the rows released to it (the n-th valued n, 1 ms
  // apart), the ones released since a pause in the paused buffer until the resume. A merge's datasets hold more. ---
  void expectStreamsHoldTheReleasedRows() {
    EXPECT_EQ(paused(), paused_) << "the Pause button no longer shows the pause the driver set";
    const std::vector<PJ::DatasetId> loaded = datasets();
    for (const auto& [dataset, budget] : budgets_) {
      if (std::ranges::find(loaded, dataset) == loaded.end()) {
        ADD_FAILURE() << budget.topic << ": dataset " << dataset << " is gone, though the driver never removed it";
        continue;
      }
      if (merged_anchors_.contains(dataset)) {
        continue;
      }
      const int held_back = paused_ ? budget.released - budget.released_at_pause : 0;
      const auto primary = rowsOf(app().sessionManager().dataEngine(), dataset, budget.topic);
      const auto pending = rowsOf(streams().secondaryEngineForTests(), dataset, budget.topic);
      ++oracle_comparisons_;
      EXPECT_EQ(std::ssize(primary), budget.released - held_back)
          << budget.topic << " (dataset " << dataset << ") stores " << primary.size() << " rows, " << budget.released
          << " released" << (paused_ ? ", " + std::to_string(held_back) + " held by the pause" : std::string{});
      EXPECT_EQ(std::ssize(pending), held_back) << budget.topic << ": " << pending.size() << " paused rows";
      // Both buffers together, in order: the n-th row is valued n, and 1 ms after the one before it.
      std::vector<std::pair<PJ::Timestamp, double>> rows = primary;
      rows.insert(rows.end(), pending.begin(), pending.end());
      for (std::size_t i = 0; i < rows.size(); ++i) {
        const bool spaced = i == 0 || rows[i].first - rows[i - 1].first == 1'000'000;
        if (rows[i].second != static_cast<double>(i + 1) || !spaced) {
          ADD_FAILURE() << budget.topic << ": row " << i << " is (" << rows[i].first << ", " << rows[i].second
                        << "), not the released row " << (i + 1);
          break;
        }
      }
    }
  }

  // --- The value oracle: every derived output equals its recipe run afresh over its input as stored. A load in flight
  // has rows stored that it has not published yet, so it is not checked until it ends; a stream the driver started
  // holds still between its releases, so it is. ---

  struct Point {
    PJ::Timestamp t = 0;
    double value = 0.0;
  };

  [[nodiscard]] std::vector<Point> stored(PJ::TopicId topic, std::size_t column) const {
    std::vector<Point> points;
    const PJ::DataReader reader = app().sessionManager().createReader();
    const auto series = reader.series(topic, column);
    for (std::size_t i = 0; series.has_value() && i < series->size(); ++i) {
      if (const auto sample = series->sampleAt(i); sample.has_value()) {
        points.push_back({sample->timestamp, sample->value});
      }
    }
    return points;
  }

  // One run of `processor` over the whole of `input`, as the filter preview runs one.
  static std::vector<Point> freshRun(PJ::proc::DataProcessor& processor, const std::vector<Point>& input) {
    std::vector<PJ::proc::Sample> samples;
    for (const Point& point : input) {
      samples.push_back(PJ::proc::Sample::scalar(point.t, point.value));
    }
    std::vector<Point> out;
    for (const PJ::proc::Sample& sample : processor.applyBatch(samples)) {
      const double value = std::visit(
          [](const auto& v) {
            if constexpr (std::is_same_v<std::decay_t<decltype(v)>, std::string>) {
              return std::nan("");
            } else {
              return static_cast<double>(v);
            }
          },
          sample.value(0));
      out.push_back({sample.raw_ts_ns, value});
    }
    return out;
  }

  // Exact, NaN equal to NaN: the fresh run repeats the live run's float operations in the same order.
  void expectSameSeries(const std::string& what, const std::vector<Point>& fresh, const std::vector<Point>& live) {
    ++oracle_comparisons_;
    const auto same = [](const Point& a, const Point& b) {
      return a.t == b.t && (a.value == b.value || (std::isnan(a.value) && std::isnan(b.value)));
    };
    const auto [f, l] = std::ranges::mismatch(fresh, live, same);
    if (f == fresh.end() && l == live.end()) {
      return;
    }
    const auto show = [](const std::vector<Point>& points, auto at) {
      return at == points.end() ? std::string("none")
                                : "(" + std::to_string(at->t) + ", " + std::to_string(at->value) + ")";
    };
    ADD_FAILURE() << what << ": " << live.size() << " rows where a fresh run gives " << fresh.size()
                  << "; first difference at row " << (f - fresh.begin()) << ": " << show(live, l) << ", fresh "
                  << show(fresh, f);
  }

  void expectFiltersMatchAFreshRun(const std::set<PJ::DatasetId>& moving) {
    const PJ::DataProcessorService& processors = app().sessionManager().dataProcessorService();
    for (const PJ::DataProcessorService::FilterRecipe& filter : processors.recipes()) {
      if (moving.contains(filter.dataset_id)) {
        continue;
      }
      const std::unique_ptr<PJ::proc::DataProcessor> fresh =
          processors.makeRestoredProcessor(filter.processor_id, filter.processor->saveParams(), filter.filter_source);
      if (fresh == nullptr) {
        ADD_FAILURE() << "filter " << filter.output_name << " (" << filter.processor_id << ") cannot be made again";
        continue;
      }
      expectSameSeries(
          "filter " + filter.output_name + " = " + filter.processor_id,
          freshRun(*fresh, stored(filter.input_topic_id, filter.input_column_index)),
          stored(filter.output_topic_id, 0));
    }
  }

  // The single-input Luau transforms, which are the ones the driver makes.
  void expectTransformsMatchAFreshRun(const std::set<PJ::DatasetId>& moving) {
    const PJ::DataProcessorService& processors = app().sessionManager().dataProcessorService();
    const PJ::scripting::FilterCatalogue* catalogue = processors.filterCatalogue();
    ASSERT_NE(catalogue, nullptr);
    for (const PJ::DataProcessorService::TransformRecipe& transform : processors.transformRecipes()) {
      if (transform.input_topic_ids.size() != 1 || transform.output_topic_ids.size() != 1 ||
          transform.backend != "luau" || moving.contains(transform.dataset_id)) {
        continue;
      }
      auto fresh = catalogue->makeProcessorFromSource(transform.script, transform.user_id, transform.params_json);
      if (!fresh.has_value()) {
        ADD_FAILURE() << "transform " << transform.key << " cannot be made again: " << fresh.error();
        continue;
      }
      expectSameSeries(
          "transform " + transform.key,
          freshRun(**fresh, stored(transform.input_topic_ids.front(), transform.input_column_index)),
          stored(transform.output_topic_ids.front(), 0));
    }
  }

  [[nodiscard]] static std::vector<PJ::sdk::PlotMarker> markersOf(
      const PJ::ObjectStore& store, PJ::DatasetId dataset, const std::string& topic) {
    const std::optional<PJ::ObjectTopicId> id = store.findTopic(dataset, topic);
    const std::optional<PJ::ResolvedObjectEntry> entry = id ? PJ::test::latestEntry(store, *id) : std::nullopt;
    if (!entry.has_value() || entry->payload.bytes.empty()) {
      return {};
    }
    auto decoded = PJ::deserializePlotMarkers(entry->payload.bytes.data(), entry->payload.bytes.size());
    return decoded.has_value() ? decoded->markers : std::vector<PJ::sdk::PlotMarker>{};
  }

  // Each rule's published set equals a run of the same recipe in a scratch engine over the same catalog. Skipped: a
  // rule still stale once the brake has had its turn (it runs again anyway, or its dataset is not demanded), a failed
  // one, one over every dataset, and one on a merge's anchor until it runs again: a merge appends the consumed
  // datasets' sets to the anchor's instead of running the rule (BatchEngine::mergeMarkerTopics), so that set is no
  // single run.
  void expectMarkersMatchAFreshRun(const std::set<PJ::DatasetId>& moving) {
    PJ::BatchEngine& rules = app().sessionManager().batchEngine();
    (void)pumpUntil([&rules] { return rules.runningIds().empty() && rules.staleIds().empty(); }, 2000);
    PJ::ObjectStore scratch_store;
    // AppSession's resolver, over the same catalog and stores.
    PJ::BatchEngine scratch(
        scratch_store,
        [this](PJ::DatasetId dataset, const std::string& key, const PJ::BatchEngine::Window& window)
            -> std::optional<PJ::BatchEngine::ResolvedSeries> {
          const auto scalar = app().catalogModel().findScalarForMarkerKey(dataset, key);
          if (!scalar.has_value()) {
            return std::nullopt;
          }
          app().sessionManager().dataEngine().awaitCompleteSeries(scalar->topic_id);
          const PJ::DataReader reader = app().sessionManager().createReader();
          const auto series = reader.series(scalar->topic_id, scalar->column_index);
          return series.has_value() ? std::optional{PJ::readResolvedSeries(*series, window)} : std::nullopt;
        });
    const std::vector<PJ::DatasetId> loaded = datasets();
    for (const PJ::BatchEngine::GeneratorRecipe& rule : rules.recipes()) {
      const auto merged = rules_run_since_merge_.find(rule.dataset_id);
      if (merged != rules_run_since_merge_.end() && !merged->second.contains(rule.id)) {
        continue;
      }
      if (rule.all_datasets || moving.contains(rule.dataset_id) ||
          std::ranges::find(loaded, rule.dataset_id) == loaded.end() || rules.isStale(rule.id) ||
          !rules.errorOf(rule.id).empty()) {
        continue;
      }
      const auto topics = scratch.upsertGenerator(rule);
      if (!topics.has_value() || topics->empty()) {
        ADD_FAILURE() << "marker rule " << rule.id
                      << " does not run again: " << (topics.has_value() ? "no topic" : topics.error());
        continue;
      }
      const std::vector<PJ::sdk::PlotMarker> fresh = markersOf(scratch_store, rule.dataset_id, topics->front());
      const std::vector<PJ::sdk::PlotMarker> live =
          markersOf(app().sessionManager().objectStore(), rule.dataset_id, topics->front());
      ++oracle_comparisons_;
      EXPECT_TRUE(fresh == live) << "marker rule " << rule.id << " on dataset " << rule.dataset_id << ": "
                                 << live.size() << " markers where a fresh run gives " << fresh.size();
    }
  }

  void expectDerivedValuesMatchAFreshRun() {
    if (loader().isBusy()) {
      return;
    }
    PJ::DataProcessorService& processors = app().sessionManager().dataProcessorService();
    ASSERT_TRUE(pumpUntil([&processors] { return !processors.materializationPending(); }));
    // A stream the driver started publishes only the rows it released, all stored and announced by then.
    std::set<PJ::DatasetId> moving;
    for (const PJ::DatasetId dataset : liveStreams()) {
      if (!budgets_.contains(dataset)) {
        moving.insert(dataset);
      }
    }
    expectFiltersMatchAFreshRun(moving);
    expectTransformsMatchAFreshRun(moving);
    expectMarkersMatchAFreshRun(moving);
  }

  void run(uint32_t seed) {
    seed_ = seed;
    rng_.seed(seed);
    using Operation = bool (OperationDriverTest::*)();
    // Weighted: data first, then the edits on top of it.
    struct Entry {
      const char* name;
      Operation operation;
      int weight;
    };
    const std::vector<Entry> operations = {
        {"open_file", &OperationDriverTest::openFile, 4},
        {"unload_file", &OperationDriverTest::unloadFile, 1},
        {"start_stream", &OperationDriverTest::startStream, 2},
        {"stop_stream", &OperationDriverTest::stopStream, 2},
        {"release_rows", &OperationDriverTest::releaseRows, 4},
        {"pause", &OperationDriverTest::pause, 2},
        {"resume", &OperationDriverTest::resume, 2},
        {"add_filter", &OperationDriverTest::addFilter, 2},
        {"add_script_series", &OperationDriverTest::addScriptSeries, 2},
        {"remove_script_series", &OperationDriverTest::removeScriptSeries, 1},
        {"create_markers", &OperationDriverTest::createMarkers, 1},
        {"add_curve_to_user_plot", &OperationDriverTest::addCurveToUserPlot, 3},
        {"restyle_user_plot", &OperationDriverTest::restyleUserPlot, 1},
        {"undo", &OperationDriverTest::undo, 2},
        {"redo", &OperationDriverTest::redo, 1},
        {"undo_then_redo", &OperationDriverTest::undoThenRedo, 2},
        {"remove_all", &OperationDriverTest::removeAll, 1},
        {"save_load_save", &OperationDriverTest::saveLoadSave, 1},
        {"apply_user_transform", &OperationDriverTest::applyUserTransform, 2},
        {"delete_user_transform", &OperationDriverTest::deleteUserTransform, 1},
        {"restart_with_layout", &OperationDriverTest::restartWithLayout, 1},
        {"reload_file", &OperationDriverTest::reloadFile, 2},
        {"failing_reload", &OperationDriverTest::failingReload, 1},
        {"start_growing_load", &OperationDriverTest::startGrowingLoad, 1},
        {"merge_two_datasets", &OperationDriverTest::mergeTwoDatasets, 1},
    };
    std::vector<int> weights;
    for (const Entry& entry : operations) {
      weights.push_back(entry.weight);
    }
    std::discrete_distribution<std::size_t> choose(weights.begin(), weights.end());
    const int steps = stepsFromEnvironment();
    for (int step = 0; step < steps && !HasFatalFailure(); ++step) {
      // An operation that does not apply draws again; a bounded number of times, so a state where few apply ends.
      bool applied = false;
      for (int attempt = 0; attempt < 8 && !applied; ++attempt) {
        const Entry& entry = operations[choose(rng_)];
        refused_ = false;
        applied = (this->*entry.operation)();
        if (applied) {
          ran_[entry.name].first += 1;
          ran_[entry.name].second += refused_ ? 1 : 0;
        }
      }
      idle_steps_ += applied ? 0 : 1;
      advanceTheGrowingLoad();
      flushQueuedEvents();
      for (const PJ::DatasetId stream : liveStreams()) {
        stream_datasets_.insert(stream);
      }
      window_->auditInvariants(u"driver step %1"_s.arg(step));
      EXPECT_TRUE(answerer_->unmatched().isEmpty())
          << "a question the driver has no answer for: " << answerer_->unmatched().join(u", "_s).toStdString();
      expectTheCatalogEqualsARebuild();
      expectTheHistoryIsCurrent();
      expectStreamsHoldTheReleasedRows();
      expectDerivedValuesMatchAFreshRun();
    }
    // A growing load still in flight would hold the window's teardown on its probe's release points.
    while (growing_) {
      advanceTheGrowingLoad();
    }
    EXPECT_TRUE(pumpUntil([this] { return !loader().isBusy(); }, 15000)) << "a load never finished";
    expectDerivedValuesMatchAFreshRun();
    expectMostStepsChangedSomething(steps);
  }

  void expectMostStepsChangedSomething(int steps) {
    int unchanged = idle_steps_;
    std::string each;
    for (const auto& [name, counts] : ran_) {
      unchanged += counts.second;
      each += " " + name + " " + std::to_string(counts.first) + "/" + std::to_string(counts.second);
    }
    std::fprintf(
        stderr,
        "operation driver: seed %u: %d steps, %d refused or no-op (%d with no operation that applied); %d oracle "
        "comparisons; ran/refused:%s\n",
        *seed_, steps, unchanged, idle_steps_, oracle_comparisons_, each.c_str());
    EXPECT_LE(unchanged, static_cast<int>(steps * kMaxUnchangedShare))
        << "seed " << *seed_ << ": " << unchanged << " of " << steps << " steps were refused or changed nothing";
  }

  QTemporaryDir extensions_dir_;
  QTemporaryDir data_dir_;
  QTemporaryDir settings_dir_;
  std::unique_ptr<PJ::MainWindow> window_;
  std::unique_ptr<pj_app_test::ModalAnswerer> answerer_;
  quint16 port_ = 0;
  std::string token_;
  std::vector<std::string> filters_;
  std::vector<std::string> files_;
  std::string probe_file_;    // the reload probe's: its content comes from its config
  std::string growing_file_;  // the fan-out probe's: its rows wait for advanceTheGrowingLoad
  bool growing_ = false;      // a growing load has rows left to release
  PJ::DatasetId growing_dataset_ = 0;
  int released_steps_ = 0;
  std::set<PJ::DatasetId> merged_anchors_;  // every dataset a merge kept: it holds more than its file
  // Per merge anchor, its marker rules that ran since the merge; the others' sets append the consumed ones
  // (mergeMarkerTopics).
  std::map<PJ::DatasetId, std::set<std::string>> rules_run_since_merge_;
  int merges_ = 0;
  std::vector<std::string> agent_series_;
  std::mt19937 rng_;
  std::optional<uint32_t> seed_;  // unset in the focused cases
  int streams_started_ = 0;
  std::optional<QByteArray> tip_under_stream_;  // the newest undo step while a stream last ran
  std::set<PJ::DatasetId> stream_datasets_;     // every dataset seen streaming: it stays after its stream ends
  int series_made_ = 0;
  bool refused_ = false;                            // the operation running was refused, or changed nothing
  std::map<std::string, std::pair<int, int>> ran_;  // per operation: {ran, refused or changed nothing}
  int idle_steps_ = 0;                              // steps where no operation applied
  int oracle_comparisons_ = 0;
  bool paused_ = false;  // the pause the driver set, which the Pause button must show
  PJ::DatasetId last_merge_anchor_ = 0;
  struct Budget {
    std::string file;   // the mock's budget_file
    std::string topic;  // the one topic it writes
    int released = 0;   // rows the dataset must hold once no pause holds any back
    int released_at_pause = 0;
  };
  std::map<PJ::DatasetId, Budget> budgets_;  // every stream the driver started, by its dataset
};

TEST_P(OperationDriverTest, RandomSequence) {
  const std::optional<uint32_t> replay = seedFromEnvironment();
  if (replay.has_value() && GetParam() != kSeeds.front()) {
    GTEST_SKIP() << "PJ_DRIVER_SEED replays one seed, in the first instance";
  }
  run(replay.value_or(GetParam()));
}

INSTANTIATE_TEST_SUITE_P(Seeds, OperationDriverTest, ::testing::ValuesIn(kSeeds));

// What the driver found, each case entered as the driver enters it.
class OperationDriverFindingTest : public OperationDriverTest {
 protected:
  [[nodiscard]] PJ::DatasetId datasetOf(const std::string& path) const {
    for (const PJ::DatasetId dataset : datasets()) {
      if (app().sessionManager().datasetSourcePath(dataset).toStdString() == path) {
        return dataset;
      }
    }
    ADD_FAILURE() << path << " is not loaded";
    return 0;
  }

  // The growing file, loaded with all its rows.
  PJ::DatasetId loadTheGrowingFile() {
    pj_app_test::releaseFanoutProbeProgressStep(3);
    EXPECT_FALSE(call("open_file", {{"path", growing_file_}, {"config", {{"display_suffix", "progressive"}}}}).error);
    return datasetOf(growing_file_);
  }

  // Opened again, it reloads in place: returns once its refill is open, and with `partial` once a flush has published
  // two of its three rows (FileLoader flushes at a progress update past the flush interval).
  void startReloading(PJ::DatasetId growing, bool partial) {
    pj_app_test::resetFanoutProbe();
    (void)call("open_file", {{"path", growing_file_}, {"config", {{"display_suffix", "progressive"}}}, {"wait_s", 0}});
    ASSERT_TRUE(pumpUntil([&] { return app().sessionManager().refillOpen(growing); }));
    if (partial) {
      pj_app_test::releaseFanoutProbeProgressStep(1);
      QElapsedTimer waited;
      waited.start();
      (void)pumpUntil([&] { return waited.elapsed() > pj_app_test::kPastFlushInterval.count(); });
      pj_app_test::releaseFanoutProbeProgressStep(2);
      // Its held extent answers datasetRawTimeRange all along: the published rows tell that the refill wrote some.
      ASSERT_TRUE(pumpUntil([&] { return probeRowsPublished(growing) >= 2; }, 120000));
    }
  }

  // The curve tree's Merge of `datasets`: how often it said it cannot merge them. A merge it made fails the case.
  int refusedMerges(const QList<PJ::DatasetId>& datasets) {
    const auto warnings = std::make_shared<int>(0);
    answerer_->next(
        [](QWidget* box) { return box->windowTitle() == u"Cannot merge datasets"_s; },
        [warnings](QWidget* box) {
          ++*warnings;
          qobject_cast<QDialog*>(box)->reject();
        });
    const int merges = merges_;
    emit window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s)->mergeDatasetsRequested(datasets);
    (void)pumpUntil([&warnings] { return *warnings > 0; }, 2000);
    EXPECT_EQ(merges_, merges) << "the datasets were merged";
    return *warnings;
  }

  void finishTheReload() {
    pj_app_test::releaseFanoutProbeProgressStep(3);
    ASSERT_TRUE(pumpUntil([this] { return !loader().isBusy(); }));
    flushQueuedEvents();
  }
};

// A reload in place detaches the dataset's rows until its refill closes. An undo meanwhile rebuilds the Source Timeline
// tracks; the reloading dataset's bar keeps its place, during the reload and after it.
TEST_P(OperationDriverFindingTest, AnUndoDuringAReloadKeepsTheReloadingDatasetsTrack) {
  ASSERT_FALSE(call("open_file", {{"path", files_[0]}}).error);
  const PJ::DatasetId growing = loadTheGrowingFile();
  ASSERT_FALSE(call("open_file", {{"path", files_[2]}}).error);
  flushQueuedEvents();
  const std::vector<PJ::DatasetId> order = PresetTestPeer::timelineOrder(*window_);
  ASSERT_EQ(order.size(), 3U);
  ASSERT_TRUE(restyleUserPlot());  // an undo step
  ASSERT_NO_FATAL_FAILURE(startReloading(growing, /*partial=*/false));
  PresetTestPeer::undo(*window_);
  flushQueuedEvents();
  EXPECT_EQ(PresetTestPeer::timelineOrder(*window_), order) << "during the reload";
  ASSERT_NO_FATAL_FAILURE(finishTheReload());
  EXPECT_EQ(PresetTestPeer::timelineOrder(*window_), order) << "after the reload";
}

// A track rebuilt while the reload has published part of its rows keeps the extent the dataset had when the reload
// began, not that part: the partial bar would stay once the reload ends on the same playback range.
TEST_P(OperationDriverFindingTest, ABarRebuiltDuringAReloadKeepsTheDatasetsExtent) {
  const PJ::DatasetId growing = loadTheGrowingFile();
  ASSERT_TRUE(restyleUserPlot());  // an undo step
  ASSERT_NO_FATAL_FAILURE(startReloading(growing, /*partial=*/true));
  PresetTestPeer::undo(*window_);
  flushQueuedEvents();
  const PJ::Timeline& timeline = *window_->findChild<PJ::Timeline*>();
  EXPECT_EQ(timeline.sceneExtentForTest().max, 300) << "the rebuilt bar shows only the reload's first flush";
  ASSERT_NO_FATAL_FAILURE(finishTheReload());
  EXPECT_EQ(timeline.sceneExtentForTest().min, 100);
  EXPECT_EQ(timeline.sceneExtentForTest().max, 300);
}

// The bar of a dataset whose own extent changes while the playback range does not (another dataset spans it):
// `p.reloadprobe` alone, through the Source Timeline's dataset filter.
PJ::TimeSpan probeBar(PJ::Timeline& timeline) {
  timeline.setDatasetFilter(u"p.reloadprobe"_s);
  const PJ::TimeSpan bar = timeline.sceneExtentForTest();
  timeline.setDatasetFilter(QString());
  return bar;
}

// A reload that shortens a dataset shortens its bar, also when a wider dataset keeps the playback range as it was.
TEST_P(OperationDriverFindingTest, AReloadThatShortensADatasetShortensItsBar) {
  const std::string wide = pj_app_test::makeMockFile(data_dir_, u"wide.reloadprobe"_s).toStdString();
  ASSERT_FALSE(call("open_file", {{"path", wide}, {"config", {{"rows", 9}}}}).error);
  ASSERT_FALSE(call("open_file", {{"path", probe_file_}, {"config", {{"rows", 6}}}}).error);
  auto& timeline = *window_->findChild<PJ::Timeline*>();
  flushQueuedEvents();
  ASSERT_EQ(probeBar(timeline).max, 600);
  ASSERT_FALSE(call("open_file", {{"path", probe_file_}, {"config", {{"rows", 2}}}}).error);
  flushQueuedEvents();
  EXPECT_EQ(probeBar(timeline).max, 200) << "the bar kept the extent from before the reload";
}

// A merge waits for a reload of one of its datasets to end: it would take a dataset its refill still writes into,
// possibly as the anchor. The curve tree's Merge says why; AppSession refuses it too.
TEST_P(OperationDriverFindingTest, AMergeWaitsForAReloadToEnd) {
  ASSERT_FALSE(call("open_file", {{"path", files_[0]}}).error);
  const PJ::DatasetId growing = loadTheGrowingFile();
  const PJ::DatasetId mock = datasetOf(files_[0]);
  ASSERT_NO_FATAL_FAILURE(startReloading(growing, /*partial=*/true));
  EXPECT_EQ(refusedMerges({mock, growing}), 1) << "the merge was not refused with a reason";
  EXPECT_EQ(app().mergeDatasets({mock, growing}), 0U) << "AppSession merged a dataset under reload";
  ASSERT_NO_FATAL_FAILURE(finishTheReload());
}

// The same for a dataset's first load: its rows still arrive.
TEST_P(OperationDriverFindingTest, AMergeWaitsForALoadToEnd) {
  ASSERT_FALSE(call("open_file", {{"path", files_[0]}}).error);
  const PJ::DatasetId mock = datasetOf(files_[0]);
  ASSERT_TRUE(startGrowingLoad());
  ASSERT_TRUE(growing_);
  advanceTheGrowingLoad();  // one row published, two to come
  ASSERT_EQ(refusedMerges({mock, growing_dataset_}), 1) << "the merge was not refused with a reason";
  EXPECT_EQ(app().mergeDatasets({mock, growing_dataset_}), 0U) << "AppSession merged a dataset still loading";
  while (growing_) {
    advanceTheGrowingLoad();
  }
}

// The merge question does not block: a reload that starts while it is open is refused when the user answers "Merge",
// with the same reason, not silently.
TEST_P(OperationDriverFindingTest, AMergeAnsweredAfterAReloadStartedIsRefused) {
  ASSERT_FALSE(call("open_file", {{"path", files_[0]}}).error);
  ASSERT_FALSE(call("open_file", {{"path", files_[1]}}).error);
  const PJ::DatasetId first = datasetOf(files_[0]);
  const PJ::DatasetId second = datasetOf(files_[1]);
  answerer_ = std::make_unique<pj_app_test::ModalAnswerer>();
  std::optional<PJ::RefillGuard> refill;
  answerer_->next(
      [](QWidget* box) { return box->windowTitle() == u"Merge datasets"_s; },
      [&](QWidget* box) {
        refill.emplace(app().sessionManager().beginRefill(second));
        (void)pj_app_test::clickMessageBoxButton(box, {u"Merge"_s});
      });
  EXPECT_EQ(refusedMerges({first, second}), 1) << "\"Merge\" did nothing, and said nothing";
  refill.reset();  // rolls back
}

// A reload of a merge's anchor reads the anchor's own file again: the topics the merge brought in go. A marker rule
// over one of them ends as a fresh run of it does, failed for want of its input, not drawing nothing as if it ran.
TEST_P(OperationDriverFindingTest, AReloadOfAMergeAnchorFailsARuleOverATopicTheMergeBroughtIn) {
  ASSERT_FALSE(call("open_file", {{"path", files_[0]}}).error);
  ASSERT_FALSE(call("open_file", {{"path", probe_file_}}).error);
  const PJ::DatasetId mock = datasetOf(files_[0]);
  const PJ::DatasetId probe = datasetOf(probe_file_);
  std::map<PJ::DatasetId, std::vector<std::string>> fields;
  for (const PJ::CurveDescriptor& curve : app().catalogModel().curves()) {
    fields[curve.dataset_id].push_back((curve.topic_name + u'/' + curve.field_name).toStdString());
  }
  emit window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s)->mergeDatasetsRequested({mock, probe});
  ASSERT_TRUE(pumpUntil([this] { return merges_ == 1; }));
  const PJ::DatasetId anchor = *merged_anchors_.begin();
  const PJ::DatasetId consumed = anchor == mock ? probe : mock;
  ASSERT_FALSE(fields[consumed].empty());
  const std::string input = fields[consumed].front();
  const std::string anchor_label = app().catalogModel().datasetLabel(anchor).value_or(QString()).toStdString();
  ASSERT_FALSE(
      call("create_markers", {{"series", anchor_label + ":" + input}, {"comparison", ">"}, {"threshold", 0.5}}).error);
  ASSERT_EQ(app().sessionManager().batchEngine().recipes().size(), 1U);
  const std::string rule = app().sessionManager().batchEngine().recipes().front().id;

  ASSERT_FALSE(call("reload_file", {{"dataset", anchor}}).error);
  flushQueuedEvents();
  const PJ::BatchEngine& rules = app().sessionManager().batchEngine();
  (void)pumpUntil([&rules] { return rules.runningIds().empty() && rules.staleIds().empty(); }, 2000);
  EXPECT_NE(rules.errorOf(rule).find("no series named"), std::string::npos)
      << "the rule over " << input << " shows neither the error a fresh run gives nor stale: '" << rules.errorOf(rule)
      << "'";
}

// Removing a dataset while its first load still writes into it ends that load as a discard does: cancelled, with no
// failure and no "Could not load" diagnostic.
TEST_P(OperationDriverFindingTest, RemovingADatasetWhileItLoadsCancelsTheLoad) {
  std::vector<std::pair<PJ::LoadOutcome, QString>> ends;
  // Disconnected on every exit: an early ASSERT leaves the window's teardown emitting into a dead vector otherwise.
  const QMetaObject::Connection recording = QObject::connect(
      &loader(), &PJ::FileLoader::loadFinished, &loader(),
      [&ends](
          quint64, PJ::LoadOutcome outcome, const QString&, PJ::DatasetId, const QVector<PJ::DatasetId>&,
          const QString& reason) { ends.emplace_back(outcome, reason); });
  const auto disconnect = qScopeGuard([&recording] { QObject::disconnect(recording); });
  ASSERT_TRUE(startGrowingLoad());
  ASSERT_TRUE(growing_);
  advanceTheGrowingLoad();  // one row published, two to come
  ASSERT_FALSE(call("unload_file", {{"dataset", growing_dataset_}}).error);
  pj_app_test::releaseFanoutProbeProgressStep(3);
  ASSERT_TRUE(pumpUntil([this] { return !loader().isBusy(); }));
  flushQueuedEvents();
  ASSERT_EQ(ends.size(), 1U);
  EXPECT_EQ(ends.front().first, PJ::LoadOutcome::kCancelled) << ends.front().second.toStdString();
  EXPECT_TRUE(ends.front().second.isEmpty()) << ends.front().second.toStdString();
  EXPECT_FALSE(loaded(growing_file_));
}

// The same for a reload in place: removing the dataset it refills ends it as a discard, and the rollback does not bring
// the dataset back.
TEST_P(OperationDriverFindingTest, RemovingADatasetWhileItReloadsCancelsTheReload) {
  const PJ::DatasetId growing = loadTheGrowingFile();
  flushQueuedEvents();
  std::vector<std::pair<PJ::LoadOutcome, QString>> ends;
  const QMetaObject::Connection recording = QObject::connect(
      &loader(), &PJ::FileLoader::loadFinished, &loader(),
      [&ends](
          quint64, PJ::LoadOutcome outcome, const QString&, PJ::DatasetId, const QVector<PJ::DatasetId>&,
          const QString& reason) { ends.emplace_back(outcome, reason); });
  const auto disconnect = qScopeGuard([&recording] { QObject::disconnect(recording); });
  ASSERT_NO_FATAL_FAILURE(startReloading(growing, /*partial=*/true));
  ASSERT_FALSE(call("unload_file", {{"dataset", growing}}).error);
  ASSERT_NO_FATAL_FAILURE(finishTheReload());
  ASSERT_EQ(ends.size(), 1U);
  EXPECT_EQ(ends.front().first, PJ::LoadOutcome::kCancelled) << ends.front().second.toStdString();
  EXPECT_TRUE(ends.front().second.isEmpty()) << ends.front().second.toStdString();
  EXPECT_FALSE(loaded(growing_file_));
  EXPECT_EQ(std::ranges::count(datasets(), growing), 0) << "the rollback brought the dataset back";
  EXPECT_FALSE(app().catalogModel().datasetLabel(growing).has_value());
}

INSTANTIATE_TEST_SUITE_P(Once, OperationDriverFindingTest, ::testing::Values(0U));

}  // namespace
