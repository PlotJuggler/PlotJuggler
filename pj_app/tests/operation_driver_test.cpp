// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The seeded operation driver: random sequences of what an agent and a user do, run against an offscreen window, with
// checks that need no expected value. An agent's operations go through the MCP tools over loopback, with the token the
// discovery file advertises, as a real agent's bridge sends them; the user's are the window's own entry points (Undo,
// Redo, the Pause button, "Remove all Datasets", File > Save and Load Layout). Data enters through the production
// write path: the mock file source and the mock stream are plugins.
//
// After every operation: the runtime audits (RuntimeAudit.h, on in every test run), and the catalog equals what a
// full rebuild of it gives. Some operations carry their own check: undo then redo restores the workspace, an edit
// of the user's dock is one undo step, a layout saved, loaded and saved again is the same bytes, and "Remove all
// Datasets" leaves what a restart leaves.
//
// A failure prints the seed and the operations run. PJ_DRIVER_SEED=<n> runs one seed, PJ_DRIVER_STEPS=<n> sets the
// sequence length.

#include <gtest/gtest.h>

#include <QApplication>
#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <array>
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
#include <vector>

#include "MainWindow.h"
#include "RuntimeAudit.h"
#include "StreamingSourceManager.h"
#include "mcp/McpProtocol.h"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/TabbedPlotWidget.h"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DataProcessorService.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/SessionManager.h"
#include "pj_widgets/VisualizationPlaceholderWidget.h"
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

uint64_t datasetRowCount(PJ::DataEngine& engine, PJ::DatasetId dataset) {
  PJ::DataReader reader(engine);
  uint64_t rows = 0;
  for (const PJ::TopicId topic : engine.listTopics(dataset)) {
    const auto meta = reader.getMetadata(topic);
    rows += meta.has_value() ? meta->total_row_count : 0;
  }
  return rows;
}

// The Transform Editor's plugin id: what it creates is the user's, undoable.
constexpr const char* kTransformEditor = "toolbox-transform-editor";

// A saved layout with the differences of known, open defects taken out, so a run still checks everything else. Each
// tag goes with its fix.
QByteArray withoutTaggedDefects(const QByteArray& layout) {
  QDomDocument doc;
  if (!doc.setContent(layout)) {
    return layout;
  }
  const QDomElement root = doc.documentElement();
  // Tagged: the derived series save in the order of DataProcessorService's unordered_map, which a load reshuffles.
  QDomElement processors = root.firstChildElement(u"data_processors"_s);
  std::vector<QDomElement> entries;
  for (QDomElement entry = processors.firstChildElement(); !entry.isNull(); entry = entry.nextSiblingElement()) {
    entries.push_back(entry);
  }
  std::ranges::stable_sort(entries, {}, [](const QDomElement& entry) { return entry.attribute(u"id"_s); });
  for (QDomElement& entry : entries) {
    processors.appendChild(entry);  // moves it to the end, in id order
  }
  // Tagged: a layout load can put the Source Timeline's scroll one pixel off what was saved, when the time origin moved
  // since the timeline last rebuilt.
  root.firstChildElement(u"source_timeline"_s).removeAttribute(u"scroll_left_ns"_s);
  return doc.toByteArray(2);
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
const QStringList kConfirmations = {u"Delete"_s, u"Remove"_s};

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
    for (const QString& name : {u"a.mock"_s, u"b.mock"_s, u"c.mock"_s}) {
      files_.push_back(pj_app_test::makeMockFile(data_dir_, name).toStdString());
    }
    window_ = std::make_unique<PJ::MainWindow>(extensions_dir_.path());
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
    if (HasFailure()) {
      std::fprintf(stderr, "operation driver: seed %u failed (PJ_DRIVER_SEED=%u replays it)\n", seed_, seed_);
    }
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
    return reply;
  }

  [[nodiscard]] PJ::AppSession& app() const {
    return PresetTestPeer::session(*window_);
  }
  [[nodiscard]] PJ::StreamingSourceManager& streams() const {
    return PresetTestPeer::streams(*window_);
  }
  [[nodiscard]] std::vector<PJ::DatasetId> datasets() const {
    return app().sessionManager().dataEngine().listDatasets();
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

  template <typename T>
  const T& pick(const std::vector<T>& from) {
    return from[std::uniform_int_distribution<std::size_t>(0, from.size() - 1)(rng_)];
  }

  // --- Operations. Each returns false when it does not apply to the current state, and runs nothing then. ---

  bool openFile() {
    const std::string& path = pick(files_);
    note("open_file " + QFileInfo(QString::fromStdString(path)).fileName().toStdString());
    (void)call("open_file", {{"path", path}});
    return true;
  }

  bool unloadFile() {
    const std::vector<PJ::DatasetId> loaded = datasets();
    if (loaded.empty()) {
      return false;
    }
    const PJ::DatasetId dataset = pick(loaded);
    note("unload_file " + std::to_string(dataset));
    (void)call("unload_file", {{"dataset", dataset}});
    return true;
  }

  bool startStream() {
    // Defect 19, tagged: a stream started while paused brings a topic first seen mid-pause, whose id the pause buffer
    // takes from its own counter and a loaded file's topic may already hold; every resume then merges nothing. The
    // tag goes with its fix.
    if (paused()) {
      return false;
    }
    const std::string topic = "s" + std::to_string(++streams_started_) + "/data";
    note("start_stream " + topic);
    (void)call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", topic}}}});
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
    return true;
  }

  bool pause() {
    // Defect 19, tagged: a pause before a stream's first row makes its topic one first seen mid-pause.
    PJ::DataEngine& primary = app().sessionManager().dataEngine();
    const std::vector<PJ::DatasetId> live = liveStreams();
    if (paused() || pauseButton() == nullptr || live.empty() || !pumpUntil([&] {
          return std::ranges::all_of(live, [&](PJ::DatasetId stream) { return datasetRowCount(primary, stream) > 0; });
        })) {
      return false;
    }
    note("pause");
    pauseButton()->click();
    return true;
  }

  bool resume() {
    if (!paused()) {
      return false;
    }
    note("resume");
    pauseButton()->click();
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
      const auto* recipe = mine[rng_() % mine.size()];
      inputs = recipe->inputs;
      id = recipe->user_id;
    } else if (!agents.empty()) {
      // An agent series' output: unique by name, where the files' topics are not.
      inputs = {agents[rng_() % agents.size()]->outputs.front() + "/value"};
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
      return true;
    }
    app().catalogModel().rebuildFromDatastore();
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
    const QString key = keys.at(static_cast<qsizetype>(rng_() % static_cast<std::size_t>(keys.size())));
    note("custom topics: delete " + key.toStdString());
    PresetTestPeer::deleteCustomTopic(*window_, key);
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
    QDomDocument doc;
    if (got.error || !got.value.is_object() || !doc.setContent(QString::fromStdString(got.value.value("xml", "")))) {
      return false;
    }
    const std::string before = got.value.value("xml", "");
    if (!edit(doc)) {
      return false;
    }
    note("set_widget_state " + id + ": " + what);
    const std::size_t steps = PresetTestPeer::undoStates(*window_);
    const ToolReply set = call("set_widget_state", {{"dock", id}, {"xml", doc.toString().toStdString()}});
    const ToolReply after = call("widget_state", {{"action", "get"}, {"dock", id}});
    // A set that leaves the dock as it was (a curve it already shows) records nothing. A live stream moves the plot's
    // range, so the dock's state tells nothing then.
    if (!set.error && !after.error && after.value.is_object() && after.value.value("xml", "") != before &&
        liveStreams().empty()) {
      EXPECT_EQ(PresetTestPeer::undoStates(*window_), steps + 1) << "an edit of the user's dock is one undo step";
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
      // Tagged: an undo past a curve added beside the same series of another file can keep that file's curve and drop
      // the first one.
      for (QDomElement shown = doc.documentElement().firstChildElement(u"curve"_s); !shown.isNull();
           shown = shown.nextSiblingElement(u"curve"_s)) {
        if (shown.attribute(u"topic"_s) == series.section(u'/', 0, -2) &&
            shown.attribute(u"field"_s) == series.section(u'/', -1) &&
            shown.attribute(u"dataset_id"_s) != QString::number(dataset)) {
          return false;
        }
      }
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
    const QString style = kStyles.at(static_cast<qsizetype>(rng_() % kStyles.size()));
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
    PresetTestPeer::undo(*window_);
    return true;
  }

  bool redo() {
    if (PresetTestPeer::redoStates(*window_) == 0) {
      return false;
    }
    note("redo");
    PresetTestPeer::redo(*window_);
    return true;
  }

  // Undo then redo gives back the workspace. Only without a stream, whose data moves the views between captures.
  bool undoThenRedo() {
    if (PresetTestPeer::undoStates(*window_) <= 1 || !liveStreams().empty()) {
      return false;
    }
    note("undo, redo");
    const PresetTestPeer::Workspace before = PresetTestPeer::capture(*window_);
    PresetTestPeer::undo(*window_);
    flushQueuedEvents();
    PresetTestPeer::redo(*window_);
    flushQueuedEvents();
    const PresetTestPeer::Workspace after = PresetTestPeer::capture(*window_);
    const QStringList changed = PresetTestPeer::historyDifferences(*window_, before, after);
    EXPECT_TRUE(changed.isEmpty()) << "undo then redo changed the workspace: " << changed.join(u"; "_s).toStdString();
    return true;
  }

  bool removeAll() {
    auto* panel = window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s);
    if (panel == nullptr) {
      return false;
    }
    note("remove all datasets");
    answerer_.reset();  // the helper answers its own question, and counts it
    pj_app_test::removeAllFromTheMenu(*panel);
    startAnswering();
    PJ::expectWhatARestartLeaves(*window_);
    agent_series_.clear();
    return true;
  }

  // A restart with this layout: File > Save Layout bound to its data sources, "Remove all Datasets", then the layout
  // opened as `-l` opens it at startup: its plots restore first and its curves bind as its files reload. Saved again,
  // it is the same layout, its dataset ids aside (a reload mints new ones). Only without a stream: a layout restarts
  // none.
  bool restartWithLayout() {
    const std::vector<PJ::DatasetId> loaded_ids = datasets();
    const std::size_t loaded = loaded_ids.size();
    // A stream's dataset outlives the stream, and no layout brings it back: files only.
    const bool files_only =
        std::ranges::none_of(loaded_ids, [this](PJ::DatasetId id) { return stream_datasets_.contains(id); });
    if (!liveStreams().empty() || paused() || loaded == 0 || !files_only) {
      return false;
    }
    note("save the layout with its sources, remove all, load it");
    const QString first = data_dir_.filePath(u"restart_first.pj4.xml"_s);
    const QString second = data_dir_.filePath(u"restart_second.pj4.xml"_s);
    PresetTestPeer::saveLayoutFile(*window_, first, /*include_data_source=*/true);
    answerer_.reset();  // the helper answers its own question
    pj_app_test::removeAllFromTheMenu(*window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s));
    startAnswering();
    agent_series_.clear();  // agent series in the layout come back as the user's
    QSignalSpy settled(window_.get(), &PJ::MainWindow::layoutRestoreSettled);
    window_->loadAtStartup({}, first, /*interactive=*/false);  // plotjuggler4 -l <first>
    EXPECT_TRUE(pumpUntil([&] { return !settled.isEmpty() && datasets().size() == loaded; }))
        << "the layout settled with " << datasets().size() << " of its " << loaded << " datasets";
    flushQueuedEvents();
    PresetTestPeer::saveLayoutFile(*window_, second, /*include_data_source=*/true);
    const auto read = [](const QString& path) {
      QFile file(path);
      return withoutDatasetIds(withoutTaggedDefects(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray()));
    };
    const std::string changed = PJ::audit::firstDifference(read(first), read(second)).toStdString();
    EXPECT_TRUE(changed.empty()) << "a layout restarted with its data changed, " << changed;
    return true;
  }

  // File > Save Layout, File > Load Layout of that file, File > Save Layout again: the same bytes. Only without a
  // stream (its data moves the views) and with sources left out, so the load replaces no data.
  bool saveLoadSave() {
    if (!liveStreams().empty() || paused()) {
      return false;
    }
    note("save layout, load it, save again");
    const QString first = data_dir_.filePath(u"first.pj4.xml"_s);
    const QString second = data_dir_.filePath(u"second.pj4.xml"_s);
    PresetTestPeer::saveLayoutFile(*window_, first, /*include_data_source=*/false);
    if (!unboundKeepsEveryCurve(first)) {
      note("  a plot shows one series of two files, which a layout without sources cannot keep apart: not loaded");
      return true;
    }
    QSignalSpy settled(window_.get(), &PJ::MainWindow::layoutRestoreSettled);
    PresetTestPeer::loadLayoutFile(*window_, first);
    EXPECT_TRUE(pumpUntil([&] { return !settled.isEmpty(); })) << "the layout load never settled";
    flushQueuedEvents();
    PresetTestPeer::saveLayoutFile(*window_, second, /*include_data_source=*/false);
    const auto read = [](const QString& path) {
      QFile file(path);
      return withoutTaggedDefects(file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray());
    };
    const std::string changed = PJ::audit::firstDifference(read(first), read(second)).toStdString();
    EXPECT_TRUE(changed.empty()) << "a layout saved, loaded and saved again changed, " << changed;
    // Agent series in the layout come back as the user's, so they are no longer the agent's to remove.
    agent_series_.clear();
    return true;
  }

  // --- Checks after every operation. ---

  // The catalog the incremental path built equals a full rebuild. Only without a stream, whose writers add topics
  // between the two.
  void expectTheCatalogEqualsARebuild() {
    if (!liveStreams().empty()) {
      return;
    }
    PJ::CatalogModel& catalog = app().catalogModel();
    catalog.rebuildIfChanged();
    const auto by_key = [&catalog] {
      std::map<QString, PJ::CatalogItem> items;
      for (const PJ::CatalogItem& item : catalog.items()) {
        items.emplace(item.key, item);
      }
      return items;
    };
    const std::map<QString, PJ::CatalogItem> incremental = by_key();
    catalog.rebuildFromDatastore();
    const std::map<QString, PJ::CatalogItem> rebuilt = by_key();
    EXPECT_TRUE(incremental == rebuilt) << "the catalog differs from a full rebuild: " << incremental.size()
                                        << " items, rebuilt " << rebuilt.size();
  }

  // Once no undo step is pending, the newest one is the workspace as it is: a change that records none would leave
  // the user's next undo to skip it. A stream moves the plots' views and records nothing, so not while one runs, nor
  // until a step is recorded after it.
  void expectTheHistoryIsCurrent() {
    ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::historySettled(*window_); }));
    const std::optional<PresetTestPeer::Workspace> tip = PresetTestPeer::historyTip(*window_);
    ASSERT_TRUE(tip.has_value());
    if (!liveStreams().empty() || paused()) {
      tip_under_stream_ = tip->xml;
      return;
    }
    if (tip_under_stream_ == tip->xml) {
      return;
    }
    tip_under_stream_.reset();
    const QStringList stale =
        PresetTestPeer::historyDifferences(*window_, *tip, PresetTestPeer::historyCapture(*window_));
    EXPECT_TRUE(stale.isEmpty()) << "the newest undo step is not the workspace: " << stale.join(u"; "_s).toStdString();
  }

  void run(uint32_t seed) {
    seed_ = seed;
    rng_.seed(seed);
    using Operation = bool (OperationDriverTest::*)();
    // Weighted: data first, then the edits on top of it.
    const std::vector<std::pair<Operation, int>> operations = {
        {&OperationDriverTest::openFile, 4},
        {&OperationDriverTest::unloadFile, 1},
        {&OperationDriverTest::startStream, 2},
        {&OperationDriverTest::stopStream, 2},
        {&OperationDriverTest::pause, 1},
        {&OperationDriverTest::resume, 1},
        {&OperationDriverTest::addFilter, 2},
        {&OperationDriverTest::addScriptSeries, 2},
        {&OperationDriverTest::removeScriptSeries, 1},
        {&OperationDriverTest::createMarkers, 1},
        {&OperationDriverTest::addCurveToUserPlot, 3},
        {&OperationDriverTest::restyleUserPlot, 1},
        {&OperationDriverTest::undo, 2},
        {&OperationDriverTest::redo, 1},
        {&OperationDriverTest::undoThenRedo, 2},
        {&OperationDriverTest::removeAll, 1},
        {&OperationDriverTest::saveLoadSave, 1},
        {&OperationDriverTest::applyUserTransform, 2},
        {&OperationDriverTest::deleteUserTransform, 1},
        {&OperationDriverTest::restartWithLayout, 1},
    };
    std::vector<int> weights;
    for (const auto& [operation, weight] : operations) {
      weights.push_back(weight);
    }
    std::discrete_distribution<std::size_t> choose(weights.begin(), weights.end());
    const int steps = stepsFromEnvironment();
    for (int step = 0; step < steps && !HasFatalFailure(); ++step) {
      // An operation that does not apply draws again; a bounded number of times, so a state where few apply ends.
      for (int attempt = 0; attempt < 8; ++attempt) {
        if ((this->*operations[choose(rng_)].first)()) {
          break;
        }
      }
      flushQueuedEvents();
      for (const PJ::DatasetId stream : liveStreams()) {
        stream_datasets_.insert(stream);
      }
      window_->auditInvariants(u"driver step %1"_s.arg(step));
      EXPECT_TRUE(answerer_->unmatched().isEmpty())
          << "a question the driver has no answer for: " << answerer_->unmatched().join(u", "_s).toStdString();
      expectTheCatalogEqualsARebuild();
      expectTheHistoryIsCurrent();
    }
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
  std::vector<std::string> agent_series_;
  std::mt19937 rng_;
  uint32_t seed_ = 0;
  int streams_started_ = 0;
  std::optional<QByteArray> tip_under_stream_;
  std::set<PJ::DatasetId> stream_datasets_;  // every dataset seen streaming: it stays after its stream ends  // the
                                             // newest undo step while a stream last ran
  int series_made_ = 0;
};

TEST_P(OperationDriverTest, RandomSequence) {
  run(seedFromEnvironment().value_or(GetParam()));
}

INSTANTIATE_TEST_SUITE_P(Seeds, OperationDriverTest, ::testing::ValuesIn(kSeeds));

}  // namespace
