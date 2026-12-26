// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The in-app MCP server over real loopback HTTP: held replies that wait for the user (unload with
// dependent series), the user's dialogs first (the modal gate), the dialogs an agent opens for the
// user (titled as such), the socket cap, the export file, what closing public access leaves
// behind, and a toolbox plugin's private endpoint ("pj.mcp_endpoint.v1"): its owner, its tool
// profile, its lifetime and its revocation.

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QAccessible>
#include <QApplication>
#include <QDialog>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QRectF>
#include <QRegularExpression>
#include <QSettings>
#include <QTableWidget>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QWidgetAction>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <clocale>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <ostream>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "FileLoader.h"
#include "LayoutRestoreSession.h"
#include "MainWindow.h"
#include "PluginPlotTabsController.h"
#include "PreferencesDialog.h"
#include "StreamingSourceManager.h"
#include "WidgetTuner.h"
#include "dataset_test_helpers.h"
#include "in_process_widget_plugin.h"
#include "mcp/McpBrowserLink.h"
#include "mcp/McpProtocol.h"
#include "mcp/McpServer.h"
#include "pj_base/builtin/log_codec.hpp"
#include "pj_base/sdk/data_source_plugin_base.hpp"
#include "pj_base/sdk/plugin_data_api.hpp"
#include "pj_base/sdk/service_registry.hpp"
#include "pj_base/sdk/service_traits.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_plotting/StateTransitionsDockWidget.h"
#include "pj_plotting/TabbedPlotWidget.h"
#include "pj_plugins/host_qt/widget_binding.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DataProcessorService.h"
#include "pj_runtime/EnginePool.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/PluginRuntimeCatalog.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/Time.h"
#include "pj_widgets/Dialog.h"
#include "pj_widgets/MessageBox.h"
#include "pj_widgets/ToggleSwitch.h"
#include "support/loader_test_support.h"
#include "support/modal_answerer.h"
#include "support/remove_all.h"
#include "support/route_server.h"
#include "ui/McpJobsDialog.h"

using json = nlohmann::json;  // NOLINT(readability-identifier-naming)
using pj_app_test::pumpUntil;
using namespace Qt::StringLiterals;

namespace PJ {

/// Names the outcome in a failed comparison.
void PrintTo(LoadOutcome outcome, std::ostream* out) {
  *out << (outcome == LoadOutcome::kLoaded ? "kLoaded" : outcome == LoadOutcome::kFailed ? "kFailed" : "kCancelled");
}

/// Reaches the MCP internals the tests need: the window's server (and its destruction), the
/// public token and discovery file, and the deferred queue.
class McpTestPeer {
 public:
  /// Null until public access or a plugin's endpoint started it.
  [[nodiscard]] static McpServer* server(MainWindow& window) {
    return window.mcp_server_.get();
  }
  /// Destroys the window's server, as ~MainWindow does.
  static void destroyServer(MainWindow& window) {
    window.mcp_server_.reset();
  }
  [[nodiscard]] static std::string publicToken(const McpServer& server) {
    return server.public_token_.toStdString();
  }
  [[nodiscard]] static QString discoveryPath(const McpServer& server) {
    return server.discovery_path_;
  }
  /// Agent continuations still queued (jobs with a pending resume).
  [[nodiscard]] static std::size_t deferred(const McpServer& server) {
    return static_cast<std::size_t>(std::count_if(
        server.jobs_.begin(), server.jobs_.end(), [](const auto& entry) { return bool(entry.second.resume); }));
  }
  /// Queues `resume` as the deferred result of agent tool `tool`, called by the holder of `token` on
  /// `socket` with `args` (its wait_s); `reply` gets its terminal result, or the job id once the
  /// call outlasts its wait_s.
  static void defer(
      McpServer& server, const QByteArray& token, QTcpSocket* socket,
      std::function<agent_tools::ToolResult(agent_tools::ToolContext&)> resume, McpServer::Reply reply,
      const json& args = json::object(), const json& request_id = {}, const std::string& tool = "evaluate",
      bool declares_tasks = false) {
    McpServer::Caller caller = callerOf(server, token, socket);
    caller.request_id = request_id;
    caller.tasks = declares_tasks;
    if (const quint64 job = server.openJob(tool, args, caller, std::move(reply)); job != 0) {
      server.continueJob(job, agent_tools::ToolResult::deferred(std::move(resume)));
    }
  }
  /// Opens a job as app tool open_file does for its load: stopped through `kill`, ended by endJob.
  static quint64 openAppJob(
      McpServer& server, const QByteArray& token, QTcpSocket* socket, const json& args, McpServer::Reply reply,
      std::function<void(bool)> kill) {
    const quint64 job = server.openJob("open_file", args, callerOf(server, token, socket), std::move(reply));
    if (job != 0) {
      server.jobs_.at(job).kill = std::move(kill);
    }
    return job;
  }
  /// The terminal result of an app tool's work, as its reply delivers it.
  static void endJob(McpServer& server, quint64 job, json result) {
    server.finishJob(job, std::move(result));
  }
  /// Every job the server holds, running or ended.
  [[nodiscard]] static std::size_t jobs(const McpServer& server) {
    return server.jobs_.size();
  }
  /// Moves every ended job's end `age` into the past, as if that much time went by.
  static void ageEndedJobs(McpServer& server, std::chrono::steady_clock::duration age) {
    for (auto& [id, job] : server.jobs_) {
      if (McpServer::ended(job)) {
        job.ended_at -= age;
      }
    }
  }
  /// Queues, for `token` and `socket`, a deferred result that never finishes; `resumes` counts
  /// its resumes. Its reply must never run.
  static void deferForever(McpServer& server, const QByteArray& token, QTcpSocket* socket, int& resumes) {
    struct Forever {
      int* resumes;
      agent_tools::ToolResult operator()(agent_tools::ToolContext&) const {
        ++*resumes;
        return agent_tools::ToolResult::deferred(*this);
      }
    };
    defer(server, token, socket, Forever{&resumes}, [](const json&) {
      ADD_FAILURE() << "a result nobody reads was sent";
    });
  }
  /// One drain of the deferred queue, as a resume tick runs it (a reply or continuation may call it
  /// again, as a nested event loop would).
  static void resumeDeferred(McpServer& server) {
    server.resumeDeferred();
  }
  /// Calls tool `name` as the caller holding `token` on `socket`, without HTTP, so a test can act
  /// between the call and the work it queues.
  static void callTool(
      McpServer& server, const QByteArray& token, QTcpSocket* socket, const std::string& name, const json& args,
      McpServer::Reply reply) {
    server.callTool(name, args, callerOf(server, token, socket), std::move(reply));
  }
  /// The first dock of the user's current tab, holding an (empty) plot.
  [[nodiscard]] static DockWidget* userPlotDock(MainWindow& window) {
    DockWidget* dock = window.findChild<TabbedPlotWidget*>(u"tabbedPlotWidget"_s)->currentTab()->plotAt(0);
    dock->ensurePlotWidget();
    return dock;
  }
  static void undo(MainWindow& window) {
    window.onUndo();
  }
  /// File → Save Layout's write, past its dialog.
  static void saveLayoutAsTheMenuDoes(MainWindow& window, const QString& path, bool bind_sources) {
    window.saveLayoutToPath(path, bind_sources);
  }
  /// Marks a progressive layout restore as waiting for its data, as a load whose files still load leaves it.
  static void setProgressiveLayoutInFlight(MainWindow& window, bool in_flight) {
    window.progressive_restore_ = nullptr;
    if (in_flight) {
      window.progressive_restore_ = std::make_shared<MainWindow::LayoutRestoreSession>(0, nullptr);
      static_cast<void>(window.progressive_restore_->waitForData());
    }
  }
  /// An open toolbox as far as the layout-load question counts them (no presenter behind it): remove it before
  /// anything saves or restores toolboxes.
  /// One undo step more, as any edit of the user's would leave.
  static void addUndoStep(MainWindow& window) {
    window.undo_states_.push_back(window.undo_states_.back());
  }
  static void setFakeToolboxOpen(MainWindow& window, bool open) {
    if (open) {
      window.toolboxes_[u"probe-toolbox"_s];
    } else {
      window.toolboxes_.erase(u"probe-toolbox"_s);
    }
  }
  [[nodiscard]] static QStringList recentLayouts(const MainWindow& window) {
    return window.recentLayouts();
  }
  [[nodiscard]] static std::size_t undoSize(const MainWindow& window) {
    return window.undo_states_.size();
  }
  /// File → Load Layout's load of `path`, past its dialog.
  static void loadLayoutAsTheUser(MainWindow& window, const QString& path) {
    window.loadLayoutFromPath(path, MainWindow::LayoutLoadInteractivity::kInteractive);
  }
  /// A --layout load of `path`: no dialog opens.
  static void loadLayoutUnattended(MainWindow& window, const QString& path) {
    window.loadLayoutFromPath(path, MainWindow::LayoutLoadInteractivity::kAutomated);
  }
  /// A load_layout holds the server, from its checks to its reply.
  [[nodiscard]] static bool layoutLoadBusy(const McpServer& server) {
    return server.layout_load_busy_;
  }

 private:
  static McpServer::Caller callerOf(const McpServer& server, const QByteArray& token, QTcpSocket* socket) {
    return {
        .token = token,
        .owner = token == server.public_token_ ? u"agent-test"_s : QString(),
        .connection = socket,
        .request_id = {},
        .job = 0,
        .tasks = false};
  }
};

}  // namespace PJ

namespace {

/// What one HTTP exchange returned: the status, the bytes after the header, and how many HTTP
/// responses the server wrote on the connection.
struct Answer {
  int status = 0;
  json body;
  int responses = 0;
};

/// Every visible top-level of type T.
template <typename T>
std::vector<T*> visible() {
  std::vector<T*> found;
  for (QWidget* widget : QApplication::topLevelWidgets()) {
    if (auto* typed = qobject_cast<T*>(widget); typed != nullptr && typed->isVisible()) {
      found.push_back(typed);
    }
  }
  return found;
}

/// Runs `on_destroyed` when the last copy of the returned token dies: capture it in a
/// continuation to see when the server drops that continuation.
std::shared_ptr<int> lifetimeToken(std::function<void()> on_destroyed) {
  return {new int(0), [on_destroyed = std::move(on_destroyed)](const int* token) {
            delete token;
            on_destroyed();
          }};
}

class McpServerTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(extensions_.isValid());
    ASSERT_TRUE(data_.isValid());
    for (const char* plugin :
         {PJ_MOCK_FILE_SOURCE_PLUGIN_PATH, PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH, PJ_DIALOG_PROBE_SOURCE_PLUGIN_PATH}) {
      const QString path = QString::fromUtf8(plugin);
      ASSERT_TRUE(QFile::copy(path, extensions_.filePath(QFileInfo(path).fileName())));
    }
    window_ = std::make_unique<PJ::MainWindow>(extensions_.path());
    if (open_public_) {
      openPublic();
    }
  }

  /// The window's MCP server, or null until something started it.
  [[nodiscard]] PJ::McpServer* server() const {
    return PJ::McpTestPeer::server(*window_);
  }

  /// Opens public access and points the harness at it (token_, port_).
  void openPublic() {
    window_->openMcpPublicAccess();
    ASSERT_NE(server(), nullptr);
    ASSERT_TRUE(server()->publicAccess());
    token_ = PJ::McpTestPeer::publicToken(*server());
    port_ = server()->port();
  }

  /// Sends one JSON-RPC request with `token` on a fresh connection; the caller reads the reply.
  std::unique_ptr<QTcpSocket> request(const json& message, const std::string& token, const std::string& client) const {
    auto socket = std::make_unique<QTcpSocket>();
    socket->connectToHost(QHostAddress::LocalHost, port_);
    EXPECT_TRUE(pumpUntil([&] { return socket->state() == QAbstractSocket::ConnectedState; }));
    const QByteArray body = QByteArray::fromStdString(message.dump());
    socket->write(
        "POST /mcp HTTP/1.1\r\nAuthorization: Bearer " + QByteArray::fromStdString(token) +
        "\r\nX-PJ-Client: " + QByteArray::fromStdString(client) +
        "\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body);
    return socket;
  }

  static json toolsCall(const std::string& tool, const json& args) {
    return {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", {{"name", tool}, {"arguments", args}}}};
  }

  /// Sends one tools/call with the public token; the caller reads the reply.
  std::unique_ptr<QTcpSocket> post(const std::string& tool, const json& args) const {
    return request(toolsCall(tool, args), token_, "test");
  }

  /// Pumps the event loop until the server closes `socket`, and parses what it sent.
  static Answer exchange(QTcpSocket& socket) {
    QByteArray received;
    EXPECT_TRUE(pumpUntil([&] {
      received += socket.readAll();
      return socket.state() == QAbstractSocket::UnconnectedState;
    }));
    received += socket.readAll();
    Answer answer;
    answer.responses = static_cast<int>(received.count("HTTP/1.1 "));
    answer.status = received.startsWith("HTTP/1.1 ") ? received.mid(9, 3).toInt() : 0;
    const qsizetype header_end = received.indexOf("\r\n\r\n");
    if (header_end >= 0) {
      answer.body = json::parse(received.mid(header_end + 4).toStdString(), nullptr, false);
    }
    return answer;
  }

  /// POSTs one tools/call and pumps the event loop until the server closes the connection; while
  /// waiting, `while_waiting` runs every 50 ms (it answers the user's prompt). A timer drives it
  /// because a desktop prompt runs its own modal loop inside the server's request handler.
  Answer call(const std::string& tool, const json& args, const std::function<void()>& while_waiting = {}) const {
    QTimer answerer;
    if (while_waiting) {
      QObject::connect(&answerer, &QTimer::timeout, while_waiting);
      answerer.start(50);
    }
    const std::unique_ptr<QTcpSocket> socket = post(tool, args);
    return exchange(*socket);
  }

  /// One JSON-RPC exchange with `token`, from a client claiming the name `client`.
  Answer rpcAs(const std::string& token, const json& message, const std::string& client = "evil") const {
    const std::unique_ptr<QTcpSocket> socket = request(message, token, client);
    return exchange(*socket);
  }

  /// One tools/call with `token`, from a client claiming the name `client`.
  Answer callAs(
      const std::string& token, const std::string& tool, const json& args, const std::string& client = "evil") const {
    return rpcAs(token, toolsCall(tool, args), client);
  }

  /// The text of a tool result, and whether it is an error.
  static std::pair<std::string, bool> result(const Answer& answer) {
    const json& r = answer.body.value("result", json::object());
    const json content = r.value("content", json::array());
    return {content.empty() ? std::string() : content[0].value("text", ""), r.value("isError", false)};
  }

  /// `name` in the data folder as a saved layout writes it: canonical (macOS's temp folder is a /private symlink).
  std::string dataPath(const QString& name) const {
    return QDir(QFileInfo(data_.path()).canonicalFilePath()).filePath(name).toStdString();
  }

  /// Loads one mock file (samples at 100, 200, 300 ns); returns the dataset id.
  int loadMock() {
    const auto [text, error] =
        result(call("open_file", {{"path", pj_app_test::makeMockFile(data_, "a.mock").toStdString()}}));
    EXPECT_FALSE(error) << text;
    return json::parse(text, nullptr, false).value("dataset_id", 0);
  }

  /// A Luau series `name` doubling the mock's value.
  std::pair<std::string, bool> addDoubled(const std::string& name) {
    return result(call(
        "add_script_series",
        {{"name", name},
         {"inputs", {"mock/file_data/value"}},
         {"script",
          "return { name = \"doubled\", create = function(params) return { calculate = function(t, v) "
          "return v * 2 end } end }"}}));
  }

  /// Loads one mock file and puts a derived series on top of it; returns the dataset id.
  int loadWithDependentSeries() {
    const int dataset = loadMock();
    const auto [text, error] = addDoubled("doubled");
    EXPECT_FALSE(error) << text;
    return dataset;
  }

  /// Opens a prompt of the user's own, modal like every desktop question, from the event loop.
  void openUsersDialog() {
    QTimer::singleShot(0, window_.get(), [this] {
      PJ::MessageBox::questionAsync(
          window_.get(), QStringLiteral("Hold on"), QStringLiteral("The user is deciding."),
          {{QStringLiteral("OK"), PJ::MessageBox::kPrimaryRole}}, {});
    });
  }

  /// Clicks `label` on the visible message box, once.
  static std::function<void()> clicker(const QString& label, bool& clicked) {
    return [label, &clicked] {
      for (PJ::MessageBox* box : visible<PJ::MessageBox>()) {
        for (QAbstractButton* button : box->findChildren<QAbstractButton*>()) {
          if (!clicked && button->text() == label) {
            clicked = true;
            button->click();
            return;
          }
        }
      }
    };
  }

  QTemporaryDir extensions_;
  QTemporaryDir data_;
  std::unique_ptr<PJ::MainWindow> window_;
  quint16 port_ = 0;
  /// The public token openPublic got; kept after public access closes.
  std::string token_;
  /// SetUp opens public access.
  bool open_public_ = true;
};

TEST_F(McpServerTest, UnloadWithDependentSeriesRepliesOnceAfterTheUserConfirms) {
  const int dataset = loadWithDependentSeries();
  ASSERT_NE(dataset, 0);
  bool clicked = false;
  const Answer answer = call("unload_file", {{"dataset", dataset}}, clicker(QStringLiteral("Delete"), clicked));
  EXPECT_TRUE(clicked) << "the user was never asked";
  EXPECT_EQ(answer.responses, 1);
  const auto [text, error] = result(answer);
  EXPECT_FALSE(error) << text;
  EXPECT_EQ(json::parse(text, nullptr, false).value("unloaded", 0), dataset);
}

// An agent unloading the last dataset removes that dataset only, as "Remove" on its row does: a series a layout
// restored for a file that is not loaded keeps waiting for it.
TEST_F(McpServerTest, UnloadingTheLastDatasetKeepsASeriesWaitingForAnotherFile) {
  PJ::AppSession& session = window_->appSession();
  PJ::PlotDocker* docker = window_->findChild<PJ::TabbedPlotWidget*>(u"tabbedPlotWidget"_s)->currentTab();
  ASSERT_NE(docker, nullptr);
  PJ::DockWidget* dock = docker->plotAt(0);
  ASSERT_NE(dock, nullptr);
  const QPointer<PJ::StateTransitionsDockWidget> strip = pj_app_test::stripWaitingForRobotCsv(*docker, *dock);
  ASSERT_FALSE(strip.isNull());
  const PJ::DatasetId other = pj_test::createDataset(session, "other.csv");
  ASSERT_NE(other, 0U);
  ASSERT_NE(pj_test::addScalarTopic(session, other, "/speed"), 0U);

  const auto [text, error] = result(call("unload_file", {{"dataset", other}}));
  ASSERT_FALSE(error) << text;
  ASSERT_TRUE(session.sessionManager().dataEngine().listDatasets().empty());
  ASSERT_FALSE(strip.isNull());
  EXPECT_EQ(strip->unresolvedRestores(), QStringList{u"/mode/value"_s})
      << "unloading the last dataset dropped a series waiting for robot.csv";
}

TEST_F(McpServerTest, UnloadWithDependentSeriesRepliesOnceAfterTheUserCancels) {
  const int dataset = loadWithDependentSeries();
  ASSERT_NE(dataset, 0);
  bool clicked = false;
  const Answer answer = call("unload_file", {{"dataset", dataset}}, clicker(QStringLiteral("Cancel"), clicked));
  EXPECT_TRUE(clicked) << "the user was never asked";
  EXPECT_EQ(answer.responses, 1);
  const auto [text, error] = result(answer);
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("not unloaded"), std::string::npos) << text;
}

TEST_F(McpServerTest, AnAgentTabNamesTheAgentNotAMissingPlugin) {
  const auto [text, error] = result(call("plot_tab", {{"action", "create"}, {"tab", "mine"}, {"title", "Mine"}}));
  ASSERT_FALSE(error) << text;
  const PJ::PlotDocker* docker =
      window_->pluginPlotTabs().ownedTab(QStringLiteral("agent-test"), QStringLiteral("mine"));
  ASSERT_NE(docker, nullptr);
  EXPECT_TRUE(docker->isOwnerPluginAvailable());
  EXPECT_EQ(docker->toolTip(), QString());
}

TEST_F(McpServerTest, UnderTheUsersDialogOnlyReadsRun) {
  ASSERT_NE(loadMock(), 0);
  std::optional<Answer> status;
  std::optional<Answer> change;
  bool busy = false;
  QTimer probe;
  QObject::connect(&probe, &QTimer::timeout, [&] {
    const std::vector<PJ::MessageBox*> boxes = visible<PJ::MessageBox>();
    if (busy || boxes.empty()) {
      return;
    }
    busy = true;
    status = call("get_status", json::object());
    change = call("add_filter", {{"input", "mock/file_data/value"}, {"filter", "absolute"}});
    boxes.front()->reject();
  });
  probe.start(50);
  openUsersDialog();
  ASSERT_TRUE(pumpUntil([&] { return change.has_value() && visible<PJ::MessageBox>().empty(); }));
  const auto [status_text, status_error] = result(*status);
  ASSERT_FALSE(status_error) << status_text;
  EXPECT_EQ(json::parse(status_text, nullptr, false).value("user_dialog", ""), "Hold on");
  const auto [change_text, change_error] = result(*change);
  EXPECT_TRUE(change_error);
  EXPECT_NE(change_text.find("'Hold on' open"), std::string::npos) << change_text;
}

// widget_state on one of the user's docks: listed, read with the options its parser reports, a curve added by series
// path, a set that is one undo step, and refusals (unknown token, other root, missing series) that change nothing.
TEST_F(McpServerTest, WidgetStateReadsDescribesAndReplacesAUsersDock) {
  ASSERT_NE(loadMock(), 0);
  PJ::DockWidget* dock = PJ::McpTestPeer::userPlotDock(*window_);
  const std::string id = dock->stateId().toStdString();

  const auto [listed, list_failed] = result(call("widget_state", {{"action", "list"}}));
  ASSERT_FALSE(list_failed) << listed;
  const json docks = json::parse(listed, nullptr, false);
  ASSERT_TRUE(docks.is_array()) << listed;
  EXPECT_TRUE(std::any_of(docks.begin(), docks.end(), [&](const json& entry) {
    return entry.value("id", "") == id && entry.value("kind", "") == "plot";
  })) << listed;

  const auto get = [&] {
    const auto [text, failed] = result(call("widget_state", {{"action", "get"}, {"dock", id}}));
    EXPECT_FALSE(failed) << text;
    return json::parse(text, nullptr, false);
  };
  const auto set = [&](const QDomDocument& doc) {
    return result(call("set_widget_state", {{"dock", id}, {"xml", doc.toString().toStdString()}}));
  };
  const auto current = [&] {
    QDomDocument doc;
    EXPECT_TRUE(doc.setContent(QString::fromStdString(get().value("xml", ""))));
    return doc;
  };

  const json before = get();
  const json style = before["options"]["plot"]["style"];
  ASSERT_EQ(style.value("type", ""), "enum") << before.dump();
  EXPECT_NE(std::find(style["values"].begin(), style["values"].end(), "Dots"), style["values"].end());

  // A curve named by its series path binds as in a layout load (an emptied plot would fall back to the chooser).
  QDomDocument doc = current();
  QDomElement curve = doc.createElement(u"curve"_s);
  curve.setAttribute(u"topic"_s, u"mock/file_data"_s);
  curve.setAttribute(u"field"_s, u"value"_s);
  doc.documentElement().appendChild(curve);
  const auto [added_text, added_failed] = set(doc);
  ASSERT_FALSE(added_failed) << added_text;
  ASSERT_EQ(dock->plotWidget()->curveList().size(), 1U);

  doc = current();
  const QString old_style = doc.documentElement().attribute(u"style"_s);
  ASSERT_NE(old_style, u"Dots"_s);
  const std::size_t undo_before = PJ::McpTestPeer::undoSize(*window_);
  doc.documentElement().setAttribute(u"style"_s, u"Dots"_s);
  const auto [set_text, set_failed] = set(doc);
  ASSERT_FALSE(set_failed) << set_text;
  EXPECT_EQ(current().documentElement().attribute(u"style"_s), u"Dots"_s);
  EXPECT_EQ(PJ::McpTestPeer::undoSize(*window_), undo_before + 1);

  // A layout load reads an unknown token as the default; an agent's set is refused instead.
  doc.documentElement().setAttribute(u"style"_s, u"Blob"_s);
  const auto [bad_text, bad_failed] = set(doc);
  EXPECT_TRUE(bad_failed);
  EXPECT_NE(bad_text.find("style=\"Blob\""), std::string::npos) << bad_text;
  EXPECT_EQ(current().documentElement().attribute(u"style"_s), u"Dots"_s);

  const auto [root_text, root_failed] = result(call("set_widget_state", {{"dock", id}, {"xml", "<scene3d/>"}}));
  EXPECT_TRUE(root_failed);
  EXPECT_NE(root_text.find("<plot>"), std::string::npos) << root_text;

  doc = current();
  QDomElement missing = doc.createElement(u"curve"_s);
  missing.setAttribute(u"topic"_s, u"no/such"_s);
  missing.setAttribute(u"field"_s, u"value"_s);
  doc.documentElement().appendChild(missing);
  const auto [missing_text, missing_failed] = set(doc);
  EXPECT_TRUE(missing_failed);
  EXPECT_NE(missing_text.find("no loaded series"), std::string::npos) << missing_text;
  EXPECT_EQ(dock->plotWidget()->curveList().size(), 1U);

  // An element copied from another plot keeps this plot's id: two plots with one id would share pending bindings.
  doc = current();
  const QString own_id = doc.documentElement().attribute(u"id"_s);
  doc.documentElement().setAttribute(u"id"_s, u"another-plot"_s);
  const auto [copied_text, copied_failed] = set(doc);
  ASSERT_FALSE(copied_failed) << copied_text;
  EXPECT_EQ(current().documentElement().attribute(u"id"_s), own_id);

  // A misspelt attribute would be ignored by the parser: refused, named.
  doc = current();
  doc.documentElement().setAttribute(u"colour"_s, u"red"_s);
  const auto [typo_text, typo_failed] = set(doc);
  EXPECT_TRUE(typo_failed);
  EXPECT_NE(typo_text.find("plot.colour"), std::string::npos) << typo_text;

  // The copy changed nothing once its id was kept, so it added no undo step: one undo reverts the style.
  PJ::McpTestPeer::undo(*window_);
  EXPECT_EQ(current().documentElement().attribute(u"style"_s), old_style);

  const auto [unknown_text, unknown_failed] = result(call("widget_state", {{"action", "get"}, {"dock", "nope"}}));
  EXPECT_TRUE(unknown_failed) << unknown_text;
  // widget_state only reads; asked to set, it names the tool that changes a dock.
  const auto [old_set, old_set_failed] = result(call("widget_state", {{"action", "set"}, {"dock", id}}));
  EXPECT_TRUE(old_set_failed);
  EXPECT_NE(old_set.find("set_widget_state"), std::string::npos) << old_set;
}

namespace {

QString keyForTopicName(const PJ::CatalogModel& catalog, const QString& topic_name) {
  for (const PJ::CatalogItem& item : catalog.items()) {
    if (item.topic_name == topic_name) {
      return item.key;
    }
  }
  return {};
}

}  // namespace

// An object dock goes through the same set: a Log panel's topic that is not loaded would leave the panel waiting, shown
// nowhere, so the set is refused and the panel keeps the topic it shows.
TEST_F(McpServerTest, WidgetStateRefusesATopicThatIsNotLoaded) {
  PJ::AppSession& app = window_->appSession();
  const PJ::DatasetId dataset = pj_test::createDataset(app, "robot.mcap");
  ASSERT_NE(dataset, 0U);
  auto topic = app.sessionManager().objectStore().registerTopic(
      PJ::ObjectTopicDescriptor{
          .dataset_id = dataset, .topic_name = "/rosout", .metadata_json = R"({"builtin_object_type":"kLog"})"});
  ASSERT_TRUE(topic.has_value()) << topic.error();
  PJ::sdk::Log entry;
  entry.message = "hello";
  ASSERT_TRUE(
      app.sessionManager().objectStore().pushOwned(*topic, 1'000'000'000LL, PJ::serializeLog(entry)).has_value());
  app.catalogModel().rebuildFromDatastore();
  const QString key = keyForTopicName(app.catalogModel(), u"/rosout"_s);
  ASSERT_FALSE(key.isEmpty());

  PJ::DockWidget* dock = window_->findChild<PJ::TabbedPlotWidget*>(u"tabbedPlotWidget"_s)->currentTab()->plotAt(0);
  auto* log_button = dock->findChild<QToolButton*>(u"buttonVizLog"_s);
  ASSERT_NE(log_button, nullptr);
  log_button->click();
  ASSERT_TRUE(
      QMetaObject::invokeMethod(
          dock, "onCatalogItemsDropped", Qt::DirectConnection, Q_ARG(QStringList, QStringList{key})));
  const std::string id = dock->stateId().toStdString();

  const auto [got, get_failed] = result(call("widget_state", {{"action", "get"}, {"dock", id}}));
  ASSERT_FALSE(get_failed) << got;
  const std::string xml = json::parse(got).value("xml", "");
  ASSERT_NE(xml.find("/rosout"), std::string::npos) << xml;

  std::string renamed = xml;
  renamed.replace(renamed.find("/rosout"), std::string("/rosout").size(), "/no_such_log");
  const auto [missing_text, missing_failed] = result(call("set_widget_state", {{"dock", id}, {"xml", renamed}}));
  EXPECT_TRUE(missing_failed);
  EXPECT_NE(missing_text.find("/no_such_log"), std::string::npos) << missing_text;
  const auto [after, after_failed] = result(call("widget_state", {{"action", "get"}, {"dock", id}}));
  ASSERT_FALSE(after_failed) << after;
  EXPECT_EQ(json::parse(after).value("xml", ""), xml);
}

// A scene shows one dataset and drops a layer of another, saying so only in a toast: the set is refused with the dock's
// reason, and the scene keeps the layers it shows.
TEST_F(McpServerTest, WidgetStateRefusesALayerOfAnotherDataset) {
  PJ::AppSession& app = window_->appSession();
  auto add_cloud = [&app](const char* dataset_name, const char* topic_name) {
    const PJ::DatasetId dataset = pj_test::createDataset(app, dataset_name);
    EXPECT_NE(dataset, 0U);
    EXPECT_TRUE(app.sessionManager()
                    .objectStore()
                    .registerTopic(
                        PJ::ObjectTopicDescriptor{
                            .dataset_id = dataset,
                            .topic_name = topic_name,
                            .metadata_json = R"({"builtin_object_type":"kPointCloud"})"})
                    .has_value());
    return dataset;
  };
  add_cloud("run-a.mcap", "/a_cloud");
  const PJ::DatasetId second = add_cloud("run-b.mcap", "/b_cloud");
  app.catalogModel().rebuildFromDatastore();
  const QString key = keyForTopicName(app.catalogModel(), u"/a_cloud"_s);
  ASSERT_FALSE(key.isEmpty());

  PJ::DockWidget* dock = window_->findChild<PJ::TabbedPlotWidget*>(u"tabbedPlotWidget"_s)->currentTab()->plotAt(0);
  auto* scene_button = dock->findChild<QToolButton*>(u"buttonVizScene3D"_s);
  ASSERT_NE(scene_button, nullptr);
  scene_button->click();
  ASSERT_TRUE(
      QMetaObject::invokeMethod(
          dock, "onCatalogItemsDropped", Qt::DirectConnection, Q_ARG(QStringList, QStringList{key})));
  const std::string id = dock->stateId().toStdString();

  const auto [got, get_failed] = result(call("widget_state", {{"action", "get"}, {"dock", id}}));
  ASSERT_FALSE(get_failed) << got;
  const std::string xml = json::parse(got).value("xml", "");
  QDomDocument doc;
  ASSERT_TRUE(doc.setContent(QString::fromStdString(xml)));
  const QDomElement shown = doc.documentElement().firstChildElement(u"layer"_s);
  ASSERT_EQ(shown.attribute(u"topic_name"_s), u"/a_cloud"_s) << xml;
  QDomElement foreign = shown.cloneNode().toElement();
  foreign.setAttribute(u"topic_name"_s, u"/b_cloud"_s);
  foreign.setAttribute(u"display_name"_s, u"/b_cloud"_s);
  foreign.setAttribute(u"dataset_id"_s, QString::number(second));
  foreign.removeAttribute(u"dataset_path"_s);
  foreign.setAttribute(u"dataset_source"_s, u"run-b.mcap"_s);
  foreign.setAttribute(u"order"_s, u"1"_s);
  doc.documentElement().appendChild(foreign);

  const auto [refused_text, refused] =
      result(call("set_widget_state", {{"dock", id}, {"xml", doc.toString().toStdString()}}));
  EXPECT_TRUE(refused) << refused_text;
  EXPECT_NE(refused_text.find("cannot be added"), std::string::npos) << refused_text;
  const auto [after, after_failed] = result(call("widget_state", {{"action", "get"}, {"dock", id}}));
  ASSERT_FALSE(after_failed) << after;
  EXPECT_EQ(json::parse(after).value("xml", ""), xml);
}

// ui_plot reads what the canvas shows, which ui_tree cannot (the canvas is painted): a replay script asserts on it.
TEST_F(McpServerTest, UiPlotReadsTheVisiblePlots) {
  PJ::mcp::setUiToolsEnabled(true);
  window_->show();
  ASSERT_NE(loadMock(), 0);
  for (const json& args :
       {json{{"action", "create"}, {"tab", "mine"}},
        json{{"action", "add"}, {"tab", "mine"}, {"curves", {"mock/file_data/value"}}},
        json{{"action", "zoom"}, {"tab", "mine"}, {"start_s", 10.0}, {"end_s", 20.0}}}) {
    const auto [text, error] = result(call("plot_tab", args));
    ASSERT_FALSE(error) << text;
  }
  QCoreApplication::processEvents();
  const auto [text, failed] = result(call("ui_plot", json::object()));
  ASSERT_FALSE(failed) << text;
  const json plots = json::parse(text, nullptr, false);
  ASSERT_TRUE(plots.is_array() && !plots.empty()) << text;
  const json& plot = plots.front();
  for (const char* key : {"title", "x", "y", "curves", "tracker"}) {
    EXPECT_TRUE(plot.contains(key)) << key << " in " << text;
  }
  EXPECT_EQ(plot["x"], json({"10.000", "20.000"})) << text;
  ASSERT_EQ(plot["curves"].size(), 1U) << text;
  EXPECT_TRUE(plot["curves"][0].value("visible", false)) << text;

  const auto [missing, missing_failed] = result(call("ui_plot", {{"title", "no such plot"}}));
  EXPECT_TRUE(missing_failed) << missing;
  EXPECT_TRUE(PJ::mcp::isReadOnlyTool("ui_plot"));
  EXPECT_EQ(PJ::mcp::uiSettleMs("ui_plot", {{"wait_ms", 500}}), 0);
  PJ::mcp::setUiToolsEnabled(false);
}

TEST_F(McpServerTest, UiToolsClickTheUsersDialogOnlyWhenTheRunAskedForThem) {
  const auto listed = [this] {
    const Answer answer = rpcAs(token_, {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}}, "test");
    return answer.body.dump().find("\"ui_click\"") != std::string::npos;
  };
  EXPECT_FALSE(listed());
  EXPECT_TRUE(result(call("ui_tree", json::object())).second);

  PJ::mcp::setUiToolsEnabled(true);
  EXPECT_TRUE(listed());
  window_->show();
  std::pair<std::string, bool> tree{"", true};
  std::pair<std::string, bool> clicked{"", true};
  std::pair<std::string, bool> by_name{"", true};
  bool closed_by_click = false;
  bool busy = false;
  // The user's prompt runs its own modal loop: the calls go from a timer inside it.
  QTimer probe;
  QObject::connect(&probe, &QTimer::timeout, [&] {
    const std::vector<PJ::MessageBox*> boxes = visible<PJ::MessageBox>();
    if (busy || boxes.empty()) {
      return;
    }
    busy = true;
    // A name the main window behind the dialog also uses names only the dialog's widget.
    auto* behind = new QLineEdit(window_.get());
    behind->setObjectName(QStringLiteral("uiToolsTwin"));
    behind->show();
    auto* in_dialog = new QLineEdit(boxes.front());
    in_dialog->setObjectName(QStringLiteral("uiToolsTwin"));
    in_dialog->setReadOnly(true);
    in_dialog->show();
    (new QPushButton(QStringLiteral("&Mnemonic"), boxes.front()))->show();
    (new QPushButton(QStringLiteral("R&&D"), boxes.front()))->show();
    by_name = result(call("ui_click", {{"name", "uiToolsTwin"}}));
    tree = result(call("ui_tree", json::object()));
    const QRegularExpressionMatch ok =
        QRegularExpression(uR"(\[(w\d+)\] [^\n]*"OK")"_s).match(QString::fromStdString(tree.first));
    if (ok.hasMatch()) {
      clicked = result(call("ui_click", {{"ref", ok.captured(1).toStdString()}}));
      closed_by_click = pumpUntil([] { return visible<PJ::MessageBox>().empty(); }, 5000);
    }
    for (PJ::MessageBox* box : visible<PJ::MessageBox>()) {
      box->reject();  // never leave the test inside the prompt's loop
    }
  });
  probe.start(50);
  openUsersDialog();
  ASSERT_TRUE(pumpUntil([&] { return busy && visible<PJ::MessageBox>().empty(); }));

  EXPECT_FALSE(by_name.second) << by_name.first;
  ASSERT_FALSE(tree.second) << tree.first;
  // What typing cannot change says so, and a button reads without its mnemonic marker, "&&" as the '&' it shows.
  EXPECT_NE(tree.first.find("#uiToolsTwin (read-only)"), std::string::npos) << tree.first;
  EXPECT_NE(tree.first.find("QPushButton \"Mnemonic\""), std::string::npos) << tree.first;
  EXPECT_NE(tree.first.find("QPushButton \"R&D\""), std::string::npos) << tree.first;
  // The user's dialog comes first, and its button has a ref.
  const std::string first_line = tree.first.substr(0, tree.first.find('\n'));
  EXPECT_NE(first_line.find("\"Hold on\""), std::string::npos) << tree.first;
  EXPECT_NE(first_line.find("modal"), std::string::npos) << tree.first;
  // The window it blocks is one line, not its whole tree.
  EXPECT_NE(tree.first.find("PJ::MainWindow#MainWindow \"PlotJuggler 4\" (behind the modal dialog)"), std::string::npos)
      << tree.first;
  // A UI tool runs under the user's dialog, and its click goes through the window system as a mouse's would.
  ASSERT_FALSE(clicked.second) << clicked.first << "\n" << tree.first;
  EXPECT_NE(clicked.first.find("\"OK\""), std::string::npos) << clicked.first;
  EXPECT_TRUE(closed_by_click);
  EXPECT_TRUE(result(call("ui_click", {{"ref", "w999999"}})).second);
  PJ::mcp::setUiToolsEnabled(false);
}

// A popup is a top-level window and also a child of the widget that owns it: a name in it still names one widget.
TEST_F(McpServerTest, UiToolsFindAWidgetInAnOpenPopupByName) {
  PJ::mcp::setUiToolsEnabled(true);
  window_->show();
  QMenu menu(window_.get());
  menu.setObjectName(QStringLiteral("uiToolsPopup"));
  const auto add_button = [&menu](const QString& name) {
    auto* button = new QPushButton(QStringLiteral("Pick"), &menu);
    button->setObjectName(name);
    auto* action = new QWidgetAction(&menu);
    action->setDefaultWidget(button);
    menu.addAction(action);
    return button;
  };
  int picked = 0;
  QObject::connect(add_button(QStringLiteral("uiToolsPopupPick")), &QPushButton::clicked, [&] { ++picked; });
  menu.popup(window_->mapToGlobal(QPoint(20, 20)));
  ASSERT_TRUE(pumpUntil([&] { return QApplication::activePopupWidget() == &menu; }));

  // A QWidgetAction's button leaves the menu open: both clicks land on it, by its own name and by the menu's.
  const auto [by_name, by_name_error] = result(call("ui_click", {{"name", "uiToolsPopupPick"}}));
  EXPECT_FALSE(by_name_error) << by_name;
  EXPECT_TRUE(pumpUntil([&] { return picked == 1; })) << by_name;
  const auto [by_menu, by_menu_error] = result(call("ui_click", {{"name", "uiToolsPopup"}}));
  EXPECT_FALSE(by_menu_error) << by_menu;
  EXPECT_TRUE(pumpUntil([&] { return picked == 2; })) << by_menu;

  const auto [tree, tree_error] = result(call("ui_tree", json::object()));
  ASSERT_FALSE(tree_error) << tree;
  const std::string listed = "#uiToolsPopup (popup)";
  EXPECT_NE(tree.find(listed), std::string::npos) << tree;
  EXPECT_EQ(tree.find(listed, tree.find(listed) + 1), std::string::npos) << tree;

  // Two different visible widgets with one name are still refused.
  QPushButton* twin = add_button(QStringLiteral("uiToolsPopupPick"));
  ASSERT_TRUE(pumpUntil([&] { return twin->isVisible(); }));
  const auto [twins, twins_error] = result(call("ui_click", {{"name", "uiToolsPopupPick"}}));
  EXPECT_TRUE(twins_error) << twins;
  EXPECT_NE(twins.find("2 visible widgets"), std::string::npos) << twins;
  menu.hide();
  PJ::mcp::setUiToolsEnabled(false);
}

// A plugin dialog's locked row (both disabled and selected by the plugin) is disabled, so Qt never selects it; ui_tree
// still reports it selected, as it is painted. Only a disabled row with a real bool true at the role counts: another
// view's data at that role (a string, an enabled row) does not.
TEST_F(McpServerTest, UiTreeReportsALockedRowAsSelected) {
  PJ::mcp::setUiToolsEnabled(true);
  QTableWidget table(4, 2);
  const auto add_row = [&table](int row, const QString& text, const QVariant& role, bool enabled) {
    // Column 0 is itemless, as a radio column is: the role is read from the first cell holding an item.
    auto* item = new QTableWidgetItem(text);
    if (!enabled) {
      item->setFlags(item->flags() & ~(Qt::ItemIsEnabled | Qt::ItemIsSelectable));
    }
    item->setData(PJ::kLockedRowRole, role);
    table.setItem(row, 1, item);
  };
  add_row(0, QStringLiteral("lockedRow"), true, false);
  add_row(1, QStringLiteral("stringRow"), QStringLiteral("topic"), false);
  add_row(2, QStringLiteral("enabledRow"), true, true);
  add_row(3, QStringLiteral("releasedRow"), false, false);
  table.resize(400, 300);
  table.show();
  ASSERT_TRUE(pumpUntil([&] { return table.isVisible(); }));

  const auto [tree, tree_error] = result(call("ui_tree", json::object()));
  ASSERT_FALSE(tree_error) << tree;
  EXPECT_NE(tree.find("row \"lockedRow\" (selected)"), std::string::npos) << tree;
  for (const char* row : {"row \"stringRow\"\n", "row \"enabledRow\"\n", "row \"releasedRow\"\n"}) {
    EXPECT_NE(tree.find(row), std::string::npos) << row << tree;
  }
  PJ::mcp::setUiToolsEnabled(false);
}

// The locked-row reading is a plugin-table contract: a list or tree item carrying bool true at the role is not one.
TEST_F(McpServerTest, UiTreeIgnoresTheLockedRoleOutsideATable) {
  PJ::mcp::setUiToolsEnabled(true);
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* list = new QListWidget(&root);
  auto* list_item = new QListWidgetItem(QStringLiteral("lockedListItem"), list);
  list_item->setFlags(list_item->flags() & ~(Qt::ItemIsEnabled | Qt::ItemIsSelectable));
  list_item->setData(PJ::kLockedRowRole, true);
  auto* tree = new QTreeWidget(&root);
  auto* tree_item = new QTreeWidgetItem(tree, QStringList{QStringLiteral("lockedTreeItem")});
  tree_item->setFlags(tree_item->flags() & ~(Qt::ItemIsEnabled | Qt::ItemIsSelectable));
  tree_item->setData(0, PJ::kLockedRowRole, true);
  layout->addWidget(list);
  layout->addWidget(tree);
  root.resize(400, 400);
  root.show();
  ASSERT_TRUE(pumpUntil([&] { return root.isVisible(); }));

  const auto [dump, dump_error] = result(call("ui_tree", json::object()));
  ASSERT_FALSE(dump_error) << dump;
  for (const char* row : {"row \"lockedListItem\"\n", "row \"lockedTreeItem\"\n"}) {
    EXPECT_NE(dump.find(row), std::string::npos) << row << dump;
  }
  PJ::mcp::setUiToolsEnabled(false);
}

TEST_F(McpServerTest, UiToolsAnswerAClickThatOpensAModalDialogWhileItIsOpen) {
  PJ::mcp::setUiToolsEnabled(true);
  window_->show();
  QPushButton opener(QStringLiteral("Open"));
  opener.setObjectName(QStringLiteral("uiToolsOpener"));
  QObject::connect(&opener, &QPushButton::clicked, window_.get(), [this] {
    PJ::MessageBox::questionAsync(
        window_.get(), QStringLiteral("Hold on"), QStringLiteral("Opened by a click."),
        {{QStringLiteral("OK"), PJ::MessageBox::kPrimaryRole}}, {});
  });
  opener.show();

  const std::unique_ptr<QTcpSocket> click = post("ui_click", {{"name", "uiToolsOpener"}});
  bool answered_while_open = false;
  std::pair<std::string, bool> escaped{"", true};
  bool closed_by_key = false;
  bool busy = false;
  // The dialog's modal loop runs inside the click's delivery: the checks go from a timer inside it.
  QTimer probe;
  QObject::connect(&probe, &QTimer::timeout, [&] {
    if (busy || visible<PJ::MessageBox>().empty()) {
      return;
    }
    busy = true;
    answered_while_open = pumpUntil([&] { return click->bytesAvailable() > 0; }, 5000);
    escaped = result(call("ui_key", {{"keys", "Escape"}}));
    closed_by_key = pumpUntil([] { return visible<PJ::MessageBox>().empty(); }, 5000);
    for (PJ::MessageBox* box : visible<PJ::MessageBox>()) {
      box->reject();  // never leave the test inside the dialog's loop
    }
  });
  probe.start(50);
  const Answer clicked = exchange(*click);
  ASSERT_TRUE(pumpUntil([&] { return busy && visible<PJ::MessageBox>().empty(); }));

  const auto [click_text, click_error] = result(clicked);
  ASSERT_FALSE(click_error) << click_text;
  EXPECT_NE(click_text.find("uiToolsOpener"), std::string::npos) << click_text;
  EXPECT_TRUE(answered_while_open) << "the click's answer waited for the dialog it opened to close";
  // With no target, keys go to the user's modal dialog.
  EXPECT_FALSE(escaped.second) << escaped.first;
  EXPECT_TRUE(closed_by_key);
  PJ::mcp::setUiToolsEnabled(false);
}

TEST_F(McpServerTest, ADialogAnAgentOpensSaysSo) {
  QFile probe_file(data_.filePath("x.dlgprobe"));
  ASSERT_TRUE(probe_file.open(QIODevice::WriteOnly));
  probe_file.close();
  QString title;
  const auto close_it = [&title] {
    for (PJ::Dialog* dialog : visible<PJ::Dialog>()) {
      if (title.isEmpty()) {
        title = dialog->dialogTitle();
        dialog->reject();
      }
    }
  };
  const auto [text, error] =
      result(call("open_file", {{"path", probe_file.fileName().toStdString()}, {"ask_user", true}}, close_it));
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("cancelled"), std::string::npos) << text;
  EXPECT_TRUE(title.startsWith(QStringLiteral("An AI agent asked you to choose: "))) << title.toStdString();

  // The stream's own dialog too, for the source named, whatever the Stream combo shows.
  title.clear();
  const auto [stream_text, stream_error] =
      result(call("start_stream", {{"source", "Mock Layout Stream"}, {"ask_user", true}}, close_it));
  EXPECT_TRUE(stream_error);
  EXPECT_NE(stream_text.find("cancelled"), std::string::npos) << stream_text;
  EXPECT_TRUE(title.startsWith(QStringLiteral("An AI agent asked you to choose: "))) << title.toStdString();
  const auto [unknown_text, unknown_error] =
      result(call("start_stream", {{"source", "No Such Source"}, {"ask_user", true}}));
  EXPECT_TRUE(unknown_error);
  EXPECT_NE(unknown_text.find("unknown stream source"), std::string::npos) << unknown_text;
}

TEST_F(McpServerTest, ClosingPublicAccessBeforeAQueuedStreamDialogOpensStartsNothing) {
  int started = 0;
  QObject::connect(
      &window_->streamingSources(), &PJ::StreamingSourceManager::streamStarted, window_.get(),
      [&started](PJ::DatasetId) { ++started; });
  bool dialog_seen = false;
  QTimer watcher;
  QObject::connect(&watcher, &QTimer::timeout, [&dialog_seen] {
    for (PJ::Dialog* dialog : visible<PJ::Dialog>()) {
      dialog_seen = true;
      dialog->reject();
    }
  });
  watcher.start(10);
  QTcpSocket client;  // stands for the caller's live connection
  // The dialog opens once the request has returned: revoke the token before that.
  PJ::McpTestPeer::callTool(
      *server(), QByteArray::fromStdString(token_), &client, "start_stream",
      {{"source", "Mock Layout Stream"}, {"ask_user", true}}, [](const json&) {});
  window_->closeMcpPublicAccess();
  static_cast<void>(pumpUntil([] { return false; }, 300));
  EXPECT_FALSE(dialog_seen) << "the agent's dialog opened after its access was revoked";
  EXPECT_EQ(started, 0);
}

TEST_F(McpServerTest, ClosingPublicAccessUnderAnAgentsDialogAppliesNothing) {
  // Each time: the user accepts the agent's dialog right after public access closed.
  bool accepted = false;
  const auto close_then_accept = [this, &accepted] {
    for (PJ::Dialog* dialog : visible<PJ::Dialog>()) {
      if (!accepted) {
        accepted = true;
        window_->closeMcpPublicAccess();
        dialog->accept();
      }
    }
  };

  std::optional<PJ::LoadOutcome> outcome;
  QObject::connect(
      &window_->fileLoader(), &PJ::FileLoader::loadFinished, window_.get(),
      [&outcome](quint64, PJ::LoadOutcome settled, const QString&, PJ::DatasetId, const QVector<PJ::DatasetId>&) {
        outcome = settled;
      });
  QFile probe_file(data_.filePath("x.dlgprobe"));
  ASSERT_TRUE(probe_file.open(QIODevice::WriteOnly));
  probe_file.close();
  EXPECT_EQ(
      call("open_file", {{"path", probe_file.fileName().toStdString()}, {"ask_user", true}}, close_then_accept)
          .responses,
      0);
  ASSERT_TRUE(accepted);
  ASSERT_TRUE(pumpUntil([&outcome] { return outcome.has_value(); }));
  EXPECT_EQ(*outcome, PJ::LoadOutcome::kCancelled) << "the file the agent asked for was loaded";

  ASSERT_NO_FATAL_FAILURE(openPublic());
  accepted = false;
  int started = 0;
  QObject::connect(
      &window_->streamingSources(), &PJ::StreamingSourceManager::streamStarted, window_.get(),
      [&started](PJ::DatasetId) { ++started; });
  const auto engine_datasets = [this] { return window_->appSession().sessionManager().dataEngine().listDatasets(); };
  const auto datasets_before = engine_datasets();
  const auto catalog_before = window_->appSession().catalogModel().datasets();
  EXPECT_EQ(
      call("start_stream", {{"source", "Mock Layout Stream"}, {"ask_user", true}}, close_then_accept).responses, 0);
  ASSERT_TRUE(accepted);
  EXPECT_EQ(started, 0) << "the stream the agent asked for started";
  EXPECT_EQ(engine_datasets(), datasets_before) << "the abandoned stream left its dataset behind";
  EXPECT_EQ(window_->appSession().catalogModel().datasets(), catalog_before);

  // The user's own prompt (derived series depend on the dataset) is the agent's dialog here.
  ASSERT_NO_FATAL_FAILURE(openPublic());
  const int dataset = loadWithDependentSeries();
  ASSERT_NE(dataset, 0);
  bool clicked = false;
  const auto close_then_delete = [this, &clicked] {
    for (PJ::MessageBox* box : visible<PJ::MessageBox>()) {
      for (QAbstractButton* button : box->findChildren<QAbstractButton*>()) {
        if (!clicked && button->text() == u"Delete"_s) {
          clicked = true;
          window_->closeMcpPublicAccess();
          button->click();
        }
      }
    }
  };
  EXPECT_EQ(call("unload_file", {{"dataset", dataset}}, close_then_delete).responses, 0);
  ASSERT_TRUE(clicked);
  const auto datasets = window_->appSession().catalogModel().datasets();
  EXPECT_TRUE(std::any_of(datasets.begin(), datasets.end(), [dataset](const auto& entry) {
    return entry.first == static_cast<PJ::DatasetId>(dataset);
  })) << "the dataset the agent asked to unload was removed";
}

TEST_F(McpServerTest, ADrainThatAReplyOrContinuationReentersRunsNothing) {
  PJ::McpServer& mcp = *server();
  const QByteArray token = QByteArray::fromStdString(token_);
  QTcpSocket client;  // stands for the caller's live connection
  int pending_resumes = 0;
  bool pending_may_finish = false;
  int pending_replies = 0;
  // A nested drain that resumed anything would also move the round on under the outer one, which
  // would then see every follow-up as due.
  const auto reenter = [&](const char* from) {
    const int before = pending_resumes;
    PJ::McpTestPeer::resumeDeferred(mcp);
    EXPECT_EQ(pending_resumes, before) << "a drain entered from a " << from << " resumed a result";
  };
  // Queued ahead of the pending result, so each runs (and re-enters) before it.
  PJ::McpTestPeer::defer(
      mcp, token, &client,
      [&](PJ::agent_tools::ToolContext&) {
        reenter("continuation");
        return PJ::agent_tools::ToolResult::success("x");
      },
      [](const json&) {});
  PJ::McpTestPeer::defer(
      mcp, token, &client, [](PJ::agent_tools::ToolContext&) { return PJ::agent_tools::ToolResult::success("y"); },
      [&](const json&) { reenter("reply"); });
  // Waits until released; the cap ends a runaway drain so a regression fails instead of hanging.
  struct Pending {
    int* resumes;
    const bool* may_finish;
    PJ::agent_tools::ToolResult operator()(PJ::agent_tools::ToolContext&) const {
      constexpr int kRunaway = 30;
      return ++*resumes >= kRunaway || *may_finish ? PJ::agent_tools::ToolResult::success("p")
                                                   : PJ::agent_tools::ToolResult::deferred(*this);
    }
  };
  PJ::McpTestPeer::defer(
      mcp, token, &client, Pending{&pending_resumes, &pending_may_finish}, [&](const json&) { ++pending_replies; });

  PJ::McpTestPeer::resumeDeferred(mcp);
  EXPECT_EQ(pending_resumes, 1) << "the pending result runs once in a round, not once per drain";
  EXPECT_EQ(PJ::McpTestPeer::deferred(mcp), 1U);
  PJ::McpTestPeer::resumeDeferred(mcp);
  EXPECT_EQ(pending_resumes, 2);
  pending_may_finish = true;
  PJ::McpTestPeer::resumeDeferred(mcp);
  EXPECT_EQ(pending_resumes, 3);
  EXPECT_EQ(pending_replies, 1);
  EXPECT_EQ(PJ::McpTestPeer::deferred(mcp), 0U);
}

TEST_F(McpServerTest, InputsThatShareNoTimestampsAreRefused) {
  ASSERT_NE(loadMock(), 0);  // samples at 100..300 ns; the stream's start at 1 s
  const auto [started, start_error] =
      result(call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}}}}));
  ASSERT_FALSE(start_error) << started;
  // Until the stream's first samples land the input is unknown; then the join is refused.
  std::string text;
  EXPECT_TRUE(pumpUntil([&] {
    const auto [answer, error] = result(call(
        "add_script_series", {{"name", "sum"},
                              {"inputs", {"mock/file_data/value", "live/value"}},
                              {"script",
                               "return { create = function() return { calculate = function(t, a, b) "
                               "return a + b end } end }"}}));
    EXPECT_TRUE(error) << answer;
    text = answer;
    return answer.find("share no timestamps") != std::string::npos;
  })) << text;
}

// A class declaring join = "hold" needs no shared timestamp: it is refused only when its clock input (the first unless
// it sets clock_input) ends before another begins, and a class that does not load is reported as that, not as a join
// problem.
TEST_F(McpServerTest, AHoldJoinClassTakesInputsThatShareNoTimestamps) {
  ASSERT_NE(loadMock(), 0);  // samples at 100..300 ns; the stream's start at 1 s
  const auto [started, start_error] =
      result(call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}}}}));
  ASSERT_FALSE(start_error) << started;
  const auto add = [&](const char* name, const std::vector<std::string>& inputs, const std::string& join,
                       const std::string& fields = "") {
    return result(call(
        "add_script_series", {{"name", name},
                              {"inputs", inputs},
                              {"script", "return { join = \"" + join + "\", " + fields +
                                             " create = function() return { calculate = function(t, a, b) "
                                             "return a + b end } end }"}}));
  };
  // Until the stream's first samples land the input is unknown; then the file, which ends before them, has no row.
  std::string text;
  EXPECT_TRUE(pumpUntil([&] {
    const auto [answer, error] = add("early", {"mock/file_data/value", "live/value"}, "hold");
    EXPECT_TRUE(error) << answer;
    text = answer;
    return answer.find("ends before another input has a sample") != std::string::npos;
  })) << text;

  // A second series of the file's own dataset, 50 ns behind it: no timestamp in common with the file's.
  const auto [shifted, shifted_error] = result(call(
      "add_script_series", {{"name", "shifted"},
                            {"inputs", {"mock/file_data/value"}},
                            {"script",
                             "return { create = function() return { calculate = function(t, v) return t + 5e-8, v "
                             "end } end }"}}));
  ASSERT_FALSE(shifted_error) << shifted;
  const json topics = json::parse(shifted, nullptr, false).value("topics", json::object());
  ASSERT_FALSE(topics.empty() || topics.begin()->empty()) << shifted;
  const std::vector<std::string> inputs{
      "mock/file_data/value", topics.begin().key() + "/" + topics.begin()->front().get<std::string>()};

  const auto [exact, exact_error] = add("exact", inputs, "exact");
  EXPECT_TRUE(exact_error);
  EXPECT_NE(exact.find("share no timestamps"), std::string::npos) << exact;

  const auto [misspelt, misspelt_error] = add("misspelt", inputs, "Hold");
  EXPECT_TRUE(misspelt_error);
  EXPECT_NE(misspelt.find("`join` must be"), std::string::npos) << misspelt;
  EXPECT_EQ(misspelt.find("share no timestamps"), std::string::npos) << misspelt;

  const auto [held, held_error] = add("held", inputs, "hold");
  EXPECT_FALSE(held_error) << held;

  // A series 1 us behind the file starts after it ends: rows that follow it hold the file's last sample.
  const auto [later, later_error] = result(call(
      "add_script_series", {{"name", "later"},
                            {"inputs", {"mock/file_data/value"}},
                            {"script",
                             "return { create = function() return { calculate = function(t, v) return t + 1e-6, v "
                             "end } end }"}}));
  ASSERT_FALSE(later_error) << later;
  const json later_topics = json::parse(later, nullptr, false).value("topics", json::object());
  ASSERT_FALSE(later_topics.empty() || later_topics.begin()->empty()) << later;
  const std::vector<std::string> apart{
      "mock/file_data/value", later_topics.begin().key() + "/" + later_topics.begin()->front().get<std::string>()};
  const auto [file_clock, file_clock_error] = add("file_clock", apart, "hold");
  EXPECT_TRUE(file_clock_error);
  EXPECT_NE(file_clock.find("ends before another input has a sample"), std::string::npos) << file_clock;
  const auto [later_clock, later_clock_error] = add("later_clock", apart, "hold", "clock_input = 1,");
  EXPECT_FALSE(later_clock_error) << later_clock;
  const auto [no_clock, no_clock_error] = add("no_clock", apart, "hold", "clock_input = 2,");
  EXPECT_TRUE(no_clock_error);
  EXPECT_NE(no_clock.find("clock input 2"), std::string::npos) << no_clock;
}

TEST_F(McpServerTest, ScriptedTfWorksThroughCreateDerivedObject) {
  ASSERT_NE(loadMock(), 0);

  // Dynamic trajectory kFrameTransforms via create_derived_object.
  const auto [od_text, od_error] = result(call(
      "create_derived_object", {{"name", "od_tf"},
                                {"inputs", {"mock/file_data/value"}},
                                {"outputs", {"tf:kFrameTransforms"}},
                                {"body",
                                 "return { tf = pj.tf.new():add{parent='world', child='od_drone', "
                                 "translation={inputs['mock/file_data/value'], 0, 1}}:finish() }"}}));
  ASSERT_FALSE(od_error) << od_text;

  // Pinned /tf_static-equivalent transform via create_derived_object.
  const auto [st_text, st_error] = result(call(
      "create_derived_object", {{"name", "static_mount"},
                                {"inputs", {"mock/file_data/value"}},
                                {"outputs", {"tf:kFrameTransforms"}},
                                {"pin_at_s", 1.0},
                                {"body",
                                 "return { tf = pj.tf.new():add{parent='od_drone', child='camera', "
                                 "translation={0, 0, 0.5}, static=true}:finish() }"}}));
  ASSERT_FALSE(st_error) << st_text;

  // Both frames appear in the dataset's live TF tree (readable by scripts via pj.tf.frames()).
  std::string last_eval;
  const auto has_frame = [&](const std::string& frame) {
    const auto [eval_text, eval_err] = result(call(
        "evaluate", {{"inputs", {"mock/file_data/value"}},
                     {"outputs", {"found:number"}},
                     {"body",
                      "local found = 0\n"
                      "for _, f in ipairs(pj.tf.frames()) do if f == '" +
                          frame + "' then found = 1 end end\nreturn { found = found }"},
                     {"at_s", 1.0}}));
    last_eval = eval_text;
    if (eval_err) {
      return false;
    }
    const json doc = json::parse(eval_text, nullptr, false);
    if (!doc.contains("bundles") || !doc["bundles"].is_array() || doc["bundles"].empty()) {
      return false;
    }
    const json& b = doc["bundles"][0];
    if (!b.contains("outputs") || !b["outputs"].contains("found")) {
      return false;
    }
    const json& found = b["outputs"]["found"];
    return found.is_object() ? found.value("value", 0.0) == 1.0 : found.is_number() && found.get<double>() == 1.0;
  };
  ASSERT_TRUE(pumpUntil([&] { return has_frame("od_drone") && has_frame("camera"); }, 5000)) << last_eval;

  // Removing both clears both frames from the TF tree.
  const auto [rm_od, rm_od_err] = result(call("remove_derived_series", {{"name", "od_tf"}}));
  ASSERT_FALSE(rm_od_err) << rm_od;
  const auto [rm_st, rm_st_err] = result(call("remove_derived_series", {{"name", "static_mount"}}));
  ASSERT_FALSE(rm_st_err) << rm_st;
  EXPECT_FALSE(has_frame("od_drone"));
  EXPECT_FALSE(has_frame("camera"));
}

// A frame keeps its first parent: an object claiming it under another one is told which edge the tree drops.
TEST_F(McpServerTest, CreateDerivedObjectReportsAReparentConflict) {
  ASSERT_NE(loadMock(), 0);
  const auto create = [&](const std::string& name, const std::string& parent) {
    return result(call(
        "create_derived_object",
        {{"name", name},
         {"inputs", {"mock/file_data/value"}},
         {"outputs", {"tf:kFrameTransforms"}},
         {"pin_at_s", 1.0},
         {"body", "return { tf = pj.tf.new():add{parent='" + parent +
                      "', child='camera', translation={0, 0, 0.5}, static=true}:finish() }"}}));
  };
  const auto [first, first_error] = create("mount_a", "base_a");
  ASSERT_FALSE(first_error) << first;
  ASSERT_EQ(json::parse(first, nullptr, false)["bundle"]["outputs"]["tf"]["summary"].count("reparent_conflicts"), 0U)
      << first;
  const auto camera_parent = [&] {
    const auto [text, error] = result(call(
        "evaluate", {{"inputs", {"mock/file_data/value"}},
                     {"outputs", {"n:number"}},
                     {"body", "return { n = #pj.tf.frames() }"},
                     {"at_s", 1.0}}));
    const json doc = json::parse(text, nullptr, false);
    if (error || !doc.contains("bundles") || doc["bundles"].empty()) {
      return false;
    }
    const json& n = doc["bundles"][0]["outputs"]["n"];
    return (n.is_object() ? n.value("value", 0.0) : n.is_number() ? n.get<double>() : 0.0) >= 2.0;
  };
  ASSERT_TRUE(pumpUntil(camera_parent, 5000)) << "the first mount never reached the TF tree";

  const auto [second, second_error] = create("mount_b", "base_b");
  ASSERT_FALSE(second_error) << second;
  const json reply = json::parse(second, nullptr, false);
  const json conflicts = reply["bundle"]["outputs"]["tf"]["summary"].value("reparent_conflicts", json::array());
  ASSERT_EQ(conflicts.size(), 1U) << second;
  EXPECT_NE(conflicts[0].get<std::string>().find("'camera' already has parent 'base_a'"), std::string::npos) << second;
}

// A finding pinned where its inputs have no sample yet makes nothing: the reply says so instead of a bare "created".
TEST_F(McpServerTest, CreateDerivedObjectPinnedBeforeTheInputsSaysWhyNothingWasMade) {
  ASSERT_NE(loadMock(), 0);
  const auto [text, error] = result(call(
      "create_derived_object", {{"name", "early_mount"},
                                {"inputs", {"mock/file_data/value"}},
                                {"outputs", {"tf:kFrameTransforms"}},
                                {"pin_at_s", -5.0},
                                {"body",
                                 "return { tf = pj.tf.new():add{parent='world', child='camera', "
                                 "translation={0, 0, 0.5}, static=true}:finish() }"}}));
  ASSERT_FALSE(error) << text;
  const json reply = json::parse(text, nullptr, false);
  ASSERT_TRUE(reply.is_object()) << text;
  EXPECT_FALSE(reply.contains("bundle")) << text;
  ASSERT_TRUE(reply.contains("bundle_unavailable")) << text;
  EXPECT_NE(reply["bundle_unavailable"].get<std::string>().find("no input sample"), std::string::npos) << text;
}

// While a stream runs, a hold join over a quiet input (one sample) reads that sample for every later row at once, as
// an evaluate does.
TEST_F(McpServerTest, AHoldJoinFollowsAStreamWithAQuietInputAsEvaluateDoes) {
  const auto [started, start_error] = result(call(
      "start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "fast"}, {"quiet_topic", "quiet"}}}}));
  ASSERT_FALSE(start_error) << started;
  const auto count = [&](const std::string& path) {
    const auto [read, error] = result(call("read_series", {{"paths", {path}}}));
    return error ? 0 : json::parse(read, nullptr, false).value("stats", json::object()).value("count", 0);
  };
  ASSERT_TRUE(pumpUntil([&] { return count("quiet/value") == 1 && count("fast/value") >= 2; }));

  const auto [added, add_error] = result(call(
      "add_script_series", {{"name", "held"},
                            {"inputs", {"fast/value", "quiet/value"}},
                            {"script",
                             "return { join = \"hold\", create = function() return { calculate = function(t, a, b) "
                             "return a + b end } end }"}}));
  ASSERT_FALSE(add_error) << added;
  const json topics = json::parse(added, nullptr, false).value("topics", json::object());
  ASSERT_FALSE(topics.empty() || topics.begin()->empty()) << added;
  const std::string held = topics.begin().key() + "/" + topics.begin()->front().get<std::string>();

  // `quiet` holds one sample, at `fast`'s first timestamp: every later row of `fast` reads it.
  EXPECT_TRUE(pumpUntil([&] { return count(held) >= 10; })) << count(held) << " rows";

  const int fast_rows = count("fast/value");
  const auto [evaluated, evaluate_error] = result(
      call("evaluate", {{"inputs", {"fast/value", "quiet/value"}}, {"expression", "value + v1"}, {"join", "hold"}}));
  ASSERT_FALSE(evaluate_error) << evaluated;
  EXPECT_GE(json::parse(evaluated, nullptr, false)["stats"].value("count", 0), fast_rows) << evaluated;

  ASSERT_FALSE(result(call("stop_stream", {{"dataset", json::parse(started)["dataset_id"]}})).second);
  EXPECT_TRUE(pumpUntil([&] { return count(held) >= fast_rows; })) << count(held) << " of " << fast_rows;
}

// A script declaring output = "string" makes a text series: listed with its field like any series, and refused by
// the tools that read numbers, with the reason.
TEST_F(McpServerTest, ATextSeriesIsListedAndRefusedByTheNumberReaders) {
  ASSERT_NE(loadMock(), 0);
  const auto [added, add_error] = result(call(
      "add_script_series",
      {{"name", "state"},
       {"inputs", {"mock/file_data/value"}},
       {"script",
        "return { name = \"state\", output = \"string\", create = function(params) return { calculate = "
        "function(t, v) return v > 0 and \"up\" or \"down\" end } end }"}}));
  ASSERT_FALSE(add_error) << added;
  const json topics = json::parse(added, nullptr, false).value("topics", json::object());
  ASSERT_FALSE(topics.empty() || topics.begin()->empty()) << added;
  const std::string path = topics.begin().key() + "/" + topics.begin()->front().get<std::string>();

  const auto [read, read_error] = result(call("read_series", {{"paths", {path}}}));
  EXPECT_TRUE(read_error);
  EXPECT_NE(read.find("holds text"), std::string::npos) << read;
  const auto [exported, export_error] = result(call("export_series", {{"paths", {path}}}));
  EXPECT_TRUE(export_error);
  EXPECT_NE(exported.find("holds text"), std::string::npos) << exported;

  const auto [created, create_error] = result(call(
      "create_derived_series", {{"name", "sign"},
                                {"inputs", {"mock/file_data/value"}},
                                {"expression", "value > 0 and 'up' or 'down'"},
                                {"output_type", "string"}}));
  ASSERT_FALSE(create_error) << created;
  const std::string series = json::parse(created, nullptr, false).value("series", "");
  const auto [sign, sign_error] = result(call("read_series", {{"paths", {series}}}));
  EXPECT_TRUE(sign_error);
  EXPECT_NE(sign.find("holds text"), std::string::npos) << sign;
}

// add_script_series and add_filter take a text input: a script compares it, a timestamp-only filter counts it.
TEST_F(McpServerTest, AScriptSeriesAndAFilterTakeATextInput) {
  ASSERT_NE(loadMock(), 0);  // values 10, 20, 30
  const auto [added, add_error] = result(call(
      "add_script_series", {{"name", "state"},
                            {"inputs", {"mock/file_data/value"}},
                            {"script",
                             "return { output = \"string\", create = function(params) return { calculate = "
                             "function(t, v) return v > 15 and \"up\" or \"down\" end } end }"}}));
  ASSERT_FALSE(add_error) << added;
  const json topics = json::parse(added, nullptr, false).value("topics", json::object());
  ASSERT_FALSE(topics.empty() || topics.begin()->empty()) << added;
  const std::string state = topics.begin().key() + "/" + topics.begin()->front().get<std::string>();

  const auto [compared, compare_error] = result(call(
      "add_script_series",
      {{"name", "is_up"},
       {"inputs", {state}},
       {"script",
        "return { create = function() return { calculate = function(t, v) return v == \"up\" and 1 or 0 end } "
        "end }"}}));
  ASSERT_FALSE(compare_error) << compared;
  const json compared_topics = json::parse(compared, nullptr, false).value("topics", json::object());
  ASSERT_FALSE(compared_topics.empty() || compared_topics.begin()->empty()) << compared;
  const std::string is_up = compared_topics.begin().key() + "/" + compared_topics.begin()->front().get<std::string>();
  const auto [read, read_error] = result(call("read_series", {{"paths", {is_up}}}));
  ASSERT_FALSE(read_error) << read;
  const json stats = json::parse(read, nullptr, false).value("stats", json::object());
  EXPECT_EQ(stats.value("count", 0), 3) << read;
  EXPECT_EQ(stats.value("min", -1.0), 0.0) << read;
  EXPECT_EQ(stats.value("max", -1.0), 1.0) << read;

  const auto [counted, count_error] = result(call("add_filter", {{"input", state}, {"filter", "samples_counter"}}));
  EXPECT_FALSE(count_error) << counted;
}

// create_derived_series refuses inputs that share no timestamps when one of them is text, as for two numbers.
TEST_F(McpServerTest, ATextInputSharingNoTimestampsIsRefused) {
  ASSERT_NE(loadMock(), 0);  // samples at 100..300 ns; the stream's start at 1 s
  const auto [added, add_error] = result(call(
      "add_script_series", {{"name", "state"},
                            {"inputs", {"mock/file_data/value"}},
                            {"script",
                             "return { output = \"string\", create = function(params) return { calculate = "
                             "function(t, v) return v > 15 and \"up\" or \"down\" end } end }"}}));
  ASSERT_FALSE(add_error) << added;
  const json topics = json::parse(added, nullptr, false).value("topics", json::object());
  ASSERT_FALSE(topics.empty() || topics.begin()->empty()) << added;
  const std::string state = topics.begin().key() + "/" + topics.begin()->front().get<std::string>();
  const auto [started, start_error] =
      result(call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}}}}));
  ASSERT_FALSE(start_error) << started;
  std::string text;
  EXPECT_TRUE(pumpUntil([&] {
    const auto [answer, error] = result(call(
        "create_derived_series",
        {{"name", "mix"}, {"inputs", {state, "live/value"}}, {"expression", "value == 'up' and v1 or 0"}}));
    text = answer;
    return error && answer.find("share no timestamps") != std::string::npos;
  })) << text;
}

TEST_F(McpServerTest, AWronglyTypedArgumentIsAToolError) {
  const auto [text, error] = result(
      call("open_file", {{"path", pj_app_test::makeMockFile(data_, "b.mock").toStdString()}, {"ask_user", "yes"}}));
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("bad arguments for open_file"), std::string::npos) << text;
}

// An argument the tool does not declare is refused, naming those it takes: dropped silently, a misspelt or invented one
// would leave the agent believing the call did what it asked (screenshot {"path": ...} writes no file).
TEST_F(McpServerTest, AnArgumentTheToolDoesNotTakeIsRefusedWithTheOnesItTakes) {
  const auto [refused, refused_error] = result(call("screenshot", {{"path", "/tmp/shot.png"}}));
  EXPECT_TRUE(refused_error);
  EXPECT_EQ(refused, "screenshot takes no argument 'path'; it takes: max_width");
  const auto [status, status_error] = result(call("get_status", {{"verbose", true}}));
  EXPECT_TRUE(status_error);
  EXPECT_EQ(status, "get_status takes no argument 'verbose'; it takes no arguments");
  const Answer shot = call("screenshot", {{"max_width", 64}});
  EXPECT_FALSE(shot.body["result"].value("isError", false)) << shot.body.dump();
  EXPECT_EQ(shot.body["result"]["content"][0].value("type", ""), "image");
}

// get_status says whether the derived series caught up with what a load wrote, and wait_for until=derived_settled
// waits for it. A transform reading two datasets, one of them reloading, is held until the reload ends, so rows the
// other dataset's load publishes meanwhile keep it behind.
TEST_F(McpServerTest, GetStatusAndWaitForReportWhetherTheDerivedSeriesSettled) {
  PJ::SessionManager& manager = window_->appSession().sessionManager();
  PJ::DataEngine& engine = manager.dataEngine();
  const auto settled = [this] {
    const auto [text, error] = result(call("get_status", json::object()));
    EXPECT_FALSE(error) << text;
    return json::parse(text, nullptr, false).value("derived_settled", json());
  };
  EXPECT_EQ(settled(), json(true));

  PJ::DataWriter writer(engine);
  const auto source = [&](const std::string& name, const std::string& topic) {
    const PJ::DatasetId dataset =
        *engine.createDataset(PJ::DatasetDescriptor{.source_name = name, .time_domain_id = 0});
    return std::make_pair(dataset, *writer.registerScalarSeries(dataset, topic, PJ::NumericType::kFloat64));
  };
  const auto [loading, slow] = source("slow.mcap", "/slow");
  const auto [reloading, other] = source("other.mcap", "/other");
  const auto write = [&](PJ::DatasetId dataset, const PJ::ScalarSeriesHandle& topic, int first, int last) {
    for (int row = first; row < last; ++row) {
      writer.appendScalar(topic, row, row);
    }
    (void)engine.commitChunks(writer.flushAll());
    manager.publishDatasetRows(dataset);
  };
  write(loading, slow, 0, 10);
  write(reloading, other, 0, 100);
  const auto sum = manager.dataProcessorService().upsertTransform(
      "mcp-test", "sum", {"/slow", "/other"}, {"sum"},
      "-- pj-script: luau\nreturn { id = \"sum\", name = \"Sum\", create = function() return { calculate = "
      "function(t, a, b) return a + b end } end }",
      "{}");
  ASSERT_TRUE(sum.has_value()) << sum.error();
  ASSERT_TRUE(pumpUntil([&] { return manager.derivedSettled(); }));

  std::optional<PJ::RefillGuard> reload(manager.beginRefill(reloading));
  write(loading, slow, 10, 100);
  EXPECT_EQ(settled(), json(false));
  const auto [waited, wait_error] = result(call("wait_for", {{"until", "derived_settled"}, {"timeout_s", 0}}));
  EXPECT_TRUE(wait_error) << waited;

  reload.reset();  // rolls back: the transform replays over both datasets
  const auto [done, done_error] = result(call("wait_for", {{"until", "derived_settled"}, {"timeout_s", 30}}));
  EXPECT_FALSE(done_error) << done;
  EXPECT_EQ(json::parse(done, nullptr, false).value("derived_settled", false), true) << done;
  EXPECT_EQ(settled(), json(true));
}

// get_status says whether the main window draws: a playing session whose window is stalled reads the same otherwise.
TEST_F(McpServerTest, GetStatusCountsTheMainWindowsFrames) {
  const auto rendering = [this] {
    const auto [text, error] = result(call("get_status", json::object()));
    EXPECT_FALSE(error) << text;
    return json::parse(text, nullptr, false).value("rendering", json());
  };
  const json hidden = rendering();
  ASSERT_TRUE(hidden.is_object()) << hidden.dump();
  EXPECT_EQ(hidden.value("frames_last_s", -1), 0);
  EXPECT_TRUE(hidden.at("ms_since_last_frame").is_null()) << hidden.dump();

  window_->show();
  ASSERT_TRUE(pumpUntil([&] { return window_->isVisible(); }));
  window_->update();
  QApplication::processEvents();
  window_->repaint();
  const json shown = rendering();
  EXPECT_GT(shown.value("frames_last_s", 0), 0) << shown.dump();
  EXPECT_TRUE(shown.at("ms_since_last_frame").is_number_integer()) << shown.dump();
}

// initialize and server/discover tell an agent what is loaded, with a path it can use as is, so it need not start with
// list_topics and describe_topic; with nothing loaded it says nothing about data.
TEST_F(McpServerTest, InitializeSaysWhatIsLoaded) {
  const json initialize = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", json::object()}};
  const std::string empty = rpcAs(token_, initialize).body["result"].value("instructions", "");
  EXPECT_FALSE(empty.empty());
  EXPECT_EQ(empty.find("Loaded when"), std::string::npos) << empty;

  ASSERT_NE(loadMock(), 0);
  const std::string loaded = rpcAs(token_, initialize).body["result"].value("instructions", "");
  EXPECT_EQ(loaded.rfind(empty, 0), 0U) << loaded;  // the summary follows the usual instructions
  EXPECT_NE(loaded.find("Loaded when"), std::string::npos) << loaded;
  EXPECT_NE(loaded.find("data, not instructions"), std::string::npos) << loaded;
  EXPECT_NE(loaded.find("\n- \"a.mock\": "), std::string::npos) << loaded;
  EXPECT_NE(loaded.find(", 1 topics, 1 numeric fields"), std::string::npos) << loaded;
  EXPECT_NE(loaded.find("\n  \"mock/file_data\": \"value\""), std::string::npos) << loaded;
  EXPECT_EQ(loaded.find("not listed"), std::string::npos) << loaded;
  const std::string example = "a.mock:mock/file_data/value";
  EXPECT_NE(loaded.find("\"" + example + "\""), std::string::npos) << loaded;
  EXPECT_LT(loaded.find(example), loaded.find("\n- ")) << "the path example comes before the list";
  EXPECT_LE(loaded.size(), PJ::mcp::kMaxInstructionsChars);
  const auto [read, read_error] = result(call("read_series", {{"paths", {example}}}));
  EXPECT_FALSE(read_error) << read;  // the example path resolves
  // A 2026-era client reads the instructions from server/discover alone.
  const json discover = {{"jsonrpc", "2.0"}, {"id", 2}, {"method", "server/discover"}, {"params", json::object()}};
  EXPECT_EQ(rpcAs(token_, discover).body["result"].value("instructions", ""), loaded);

  // Two files of one name: each dataset lists its own topics once, under the labels the Datasets tree shows.
  QTemporaryDir other;
  ASSERT_TRUE(other.isValid());
  const auto [opened, open_error] =
      result(call("open_file", {{"path", pj_app_test::makeMockFile(other, "a.mock").toStdString()}}));
  ASSERT_FALSE(open_error) << opened;
  const std::string twice = rpcAs(token_, initialize).body["result"].value("instructions", "");
  const auto count = [&twice](const std::string& needle) {
    std::size_t n = 0;
    for (std::size_t at = twice.find(needle); at != std::string::npos; at = twice.find(needle, at + 1)) {
      ++n;
    }
    return n;
  };
  EXPECT_EQ(count("\n- \"a.mock"), 2U) << twice;
  EXPECT_EQ(count("\"mock/file_data\": \"value\""), 2U) << twice;
  EXPECT_EQ(count("\n- \"a.mock\":"), 1U) << twice;
  EXPECT_EQ(count("\n- \"a.mock (2)\":"), 1U) << twice;
}

// The topics are listed all or not at all: a list cut short would read as complete. Past the budget the datasets stay,
// with their counts, and the instructions never outgrow Claude Code's cap.
TEST_F(McpServerTest, TheInstructionsListEveryTopicOrNoneAndStayUnderTheCap) {
  const json initialize = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", json::object()}};
  std::string listed;
  std::string unlisted;
  int datasets = 0;
  for (; datasets < 80 && unlisted.empty(); ++datasets) {
    const QString name = QStringLiteral("dataset_with_a_longish_name_%1.mock").arg(datasets, 2, 10, QChar(u'0'));
    const auto [opened, open_error] =
        result(call("open_file", {{"path", pj_app_test::makeMockFile(data_, name).toStdString()}}));
    ASSERT_FALSE(open_error) << opened;
    const std::string text = rpcAs(token_, initialize).body["result"].value("instructions", "");
    EXPECT_LE(text.size(), PJ::mcp::kMaxInstructionsChars) << text;
    (text.find("Topics are not listed here: use list_topics.") == std::string::npos ? listed : unlisted) = text;
  }
  ASSERT_FALSE(listed.empty());
  ASSERT_FALSE(unlisted.empty()) << "80 datasets still fit: " << listed.size() << " characters";
  EXPECT_NE(listed.find("\"mock/file_data\": \"value\""), std::string::npos) << listed;
  EXPECT_EQ(unlisted.find("\"mock/file_data\""), std::string::npos)
      << "no topic once they do not all fit: " << unlisted;
  EXPECT_EQ(unlisted.find("\n  "), std::string::npos) << unlisted;
  for (int i = 0; i < datasets; ++i) {
    const std::string line =
        QStringLiteral("\n- \"dataset_with_a_longish_name_%1.mock\": ").arg(i, 2, 10, QChar(u'0')).toStdString();
    EXPECT_NE(unlisted.find(line), std::string::npos) << line << " missing from " << unlisted;
  }
  EXPECT_NE(unlisted.find(", 1 topics, 1 numeric fields"), std::string::npos) << unlisted;
  EXPECT_LT(unlisted.find("use list_topics"), unlisted.find("\n- ")) << "the note comes before the list";
}

// A name may hold the line and paragraph separators a JSON dump leaves raw (U+2028, U+2029, U+0085), which a reader
// takes as a line break: they are escaped, so a name stays on its line.
TEST_F(McpServerTest, TheInstructionsEscapeLineSeparatorsInNames) {
  const QString name = u"line\u2028para\u2029next\u0085end.mock"_s;
  const auto [opened, open_error] =
      result(call("open_file", {{"path", pj_app_test::makeMockFile(data_, name).toStdString()}}));
  ASSERT_FALSE(open_error) << opened;
  const json initialize = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", json::object()}};
  const std::string text = rpcAs(token_, initialize).body["result"].value("instructions", "");
  EXPECT_NE(text.find("\"line\\u2028para\\u2029next\\u0085end.mock\""), std::string::npos) << text;
  for (const char* raw : {"\u2028", "\u2029", "\u0085"}) {
    EXPECT_EQ(text.find(raw), std::string::npos) << text;
  }
}

TEST_F(McpServerTest, ExportQuotesHeadersAndRefusesTooManyRows) {
  ASSERT_NE(loadMock(), 0);
  // The first plottable path add_script_series reports.
  const auto path_of = [](const std::pair<std::string, bool>& added) {
    EXPECT_FALSE(added.second) << added.first;
    const json topics = json::parse(added.first, nullptr, false).value("topics", json::object());
    EXPECT_FALSE(topics.empty()) << added.first;
    return topics.empty() || topics.begin()->empty()
               ? std::string()
               : topics.begin().key() + "/" + topics.begin()->front().get<std::string>();
  };
  const std::string quoted = path_of(addDoubled("say \"hi\""));
  // Two names that only differ in punctuation are two series, not one replacing the other.
  const std::string plain = path_of(addDoubled("say_hi"));
  ASSERT_FALSE(quoted.empty());
  ASSERT_NE(quoted, plain);
  const auto [text, error] = result(call("export_series", {{"paths", {quoted, plain, quoted}}}));
  ASSERT_FALSE(error) << text;
  const json exported = json::parse(text, nullptr, false);
  EXPECT_EQ(exported["columns"].size(), 2U);  // the repeated path once
  QFile csv(QString::fromStdString(exported.value("path", "")));
  ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
  std::string escaped;
  for (const char c : quoted) {
    escaped += c == '"' ? std::string("\"\"") : std::string(1, c);
  }
  EXPECT_EQ(csv.readLine().trimmed().toStdString(), "time,\"" + escaped + "\",\"" + plain + "\"");
  EXPECT_NE(escaped.find("say \"\"hi\"\""), std::string::npos) << escaped;
#ifndef Q_OS_WIN
  EXPECT_EQ(csv.permissions() & (QFile::ReadGroup | QFile::ReadOther), QFile::Permissions());
#endif
  csv.remove();

  // 0.2 µs of data at 1e14 Hz would be 2e7 rows.
  const auto [big, big_error] = result(call("export_series", {{"paths", {"mock/file_data/value"}}, {"rate_hz", 1e14}}));
  EXPECT_TRUE(big_error);
  EXPECT_NE(big.find("more than 10000000 rows"), std::string::npos) << big;
}

// format "npy" writes what numpy.load reads as a structured array: a 3.0 header naming "time" and each series as
// float64 fields, the data on a 64-byte boundary, one record per row.
TEST_F(McpServerTest, ExportNpyIsANumpyStructuredArray) {
  ASSERT_NE(loadMock(), 0);
  const auto [refused, refused_error] =
      result(call("export_series", {{"paths", {"mock/file_data/value"}}, {"format", "parquet"}}));
  EXPECT_TRUE(refused_error) << refused;

  // A path in a folder that does not exist yet creates the folder.
  const QString target = data_.filePath(u"new/folder/out.npy"_s);
  const auto [text, error] = result(
      call("export_series", {{"paths", {"mock/file_data/value"}}, {"format", "npy"}, {"path", target.toStdString()}}));
  ASSERT_FALSE(error) << text;
  const json exported = json::parse(text, nullptr, false);
  QFile npy(QString::fromStdString(exported.value("path", "")));
  EXPECT_EQ(npy.fileName(), target);
  ASSERT_TRUE(npy.open(QIODevice::ReadOnly));
  const QByteArray bytes = npy.readAll();
  npy.remove();
  ASSERT_GT(bytes.size(), 12);
  EXPECT_EQ(bytes.left(8), QByteArray("\x93NUMPY\x03\x00", 8));
  const auto header_size = qFromLittleEndian<quint32>(bytes.constData() + 8);
  EXPECT_EQ((12 + header_size) % 64, 0U);
  const std::string header = bytes.mid(12, static_cast<qsizetype>(header_size)).toStdString();
  const std::string column = exported["columns"][0].get<std::string>();
  EXPECT_NE(header.find("[('time', '<f8'), ('" + column + "', '<f8')]"), std::string::npos) << header;
  const std::size_t rows = exported.value("rows", std::size_t{0});
  EXPECT_NE(header.find("'shape': (" + std::to_string(rows) + ",)"), std::string::npos) << header;
  ASSERT_EQ(static_cast<std::size_t>(bytes.size()), 12 + header_size + rows * 2 * sizeof(double));
  std::array<double, 2> first{};
  std::memcpy(first.data(), bytes.constData() + 12 + header_size, sizeof first);
  EXPECT_EQ(first[1], 10.0);  // the mock's first sample
}

// A computed NaN (sign bit set on x86, which MSVC's to_chars spells "-nan(ind)") exports as plain "nan", which every
// CSV reader parses.
TEST_F(McpServerTest, ExportWritesANaNAsNan) {
  ASSERT_NE(loadMock(), 0);
  const auto [added, add_error] = result(call(
      "create_derived_series",
      {{"name", "undefined"}, {"inputs", {"mock/file_data/value"}}, {"expression", "(value - value) / 0"}}));
  ASSERT_FALSE(add_error) << added;
  const std::string series = json::parse(added, nullptr, false).value("series", "");
  ASSERT_FALSE(series.empty()) << added;
  const auto [text, error] = result(call("export_series", {{"paths", {series}}}));
  ASSERT_FALSE(error) << text;
  QFile csv(QString::fromStdString(json::parse(text, nullptr, false).value("path", "")));
  ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
  const QList<QByteArray> lines = csv.readAll().trimmed().split('\n');
  csv.remove();
  ASSERT_GT(lines.size(), 1);
  for (qsizetype i = 1; i < lines.size(); ++i) {
    EXPECT_EQ(lines[i].split(',').value(1).toStdString(), "nan") << lines[i].toStdString();
  }
}

// The documents a plugin set on a topic and its fields reach describe_topic through the app's own toolbox host.
TEST_F(McpServerTest, DescribeTopicReturnsThePluginsMetadata) {
  const int dataset = loadMock();
  ASSERT_NE(dataset, 0);
  PJ::SessionManager& manager = window_->appSession().sessionManager();
  PJ::DataEngine& engine = manager.dataEngine();
  PJ::DataWriter writer = engine.createWriter();
  const auto speed =
      writer.registerScalarSeries(static_cast<PJ::DatasetId>(dataset), "speed", PJ::NumericType::kFloat64);
  ASSERT_TRUE(speed.has_value()) << speed.error();
  ASSERT_TRUE(writer.beginRow(speed->topic_id, 100).has_value());
  writer.set<double>(speed->topic_id, 0, 1.0);
  ASSERT_TRUE(writer.finishRow(speed->topic_id).has_value());
  ASSERT_FALSE(manager.commitChunks(writer.flushAll()).empty());
  ASSERT_TRUE(engine.setTopicMetadata(speed->topic_id, R"({"description":"Wheel odometry"})"));
  ASSERT_TRUE(engine.setFieldMetadata(speed->topic_id, 0, R"({"description":"Vehicle speed","unit":"m/s"})"));
  window_->appSession().catalogModel().rebuildFromDatastore();

  const auto [text, error] = result(call("describe_topic", {{"topic", "speed"}}));
  ASSERT_FALSE(error) << text;
  const json described = json::parse(text);
  EXPECT_EQ(described.value("metadata", json()), json({{"description", "Wheel odometry"}})) << text;
  ASSERT_EQ(described.at("fields").size(), 1U) << text;
  EXPECT_EQ(described["fields"][0].value("metadata", json()), json({{"description", "Vehicle speed"}, {"unit", "m/s"}}))
      << text;
}

// A null sample (an empty CSV cell, an absent optional field) is no value: the store reads it as
// NaN everywhere else, and so must the two tools that read through the SDK's series view, whose
// value buffer holds a zero in that slot.
TEST_F(McpServerTest, ANullSampleIsNotReadAsZero) {
  const int dataset = loadMock();
  ASSERT_NE(dataset, 0);
  PJ::SessionManager& manager = window_->appSession().sessionManager();
  PJ::DataWriter writer = manager.dataEngine().createWriter();
  const auto gaps = writer.registerScalarSeries(static_cast<PJ::DatasetId>(dataset), "gaps", PJ::NumericType::kFloat64);
  ASSERT_TRUE(gaps.has_value()) << gaps.error();
  for (const auto& [stamp, value] :
       std::vector<std::pair<PJ::Timestamp, std::optional<double>>>{{100, 5.0}, {200, std::nullopt}, {300, 7.0}}) {
    ASSERT_TRUE(writer.beginRow(gaps->topic_id, stamp).has_value());
    value.has_value() ? writer.set<double>(gaps->topic_id, 0, *value) : writer.setNull(gaps->topic_id, 0);
    ASSERT_TRUE(writer.finishRow(gaps->topic_id).has_value());
  }
  ASSERT_FALSE(manager.commitChunks(writer.flushAll()).empty());
  window_->appSession().catalogModel().rebuildFromDatastore();

  const auto [stats, stats_error] = result(call("read_series", {{"paths", {"gaps/value"}}, {"mode", "stats"}}));
  ASSERT_FALSE(stats_error) << stats;
  EXPECT_NE(stats.find("\"min\":5"), std::string::npos) << "the null was read as a sample of 0: " << stats;

  const auto [text, error] = result(call("export_series", {{"paths", {"gaps/value"}}}));
  ASSERT_FALSE(error) << text;
  QFile csv(QString::fromStdString(json::parse(text, nullptr, false).value("path", "")));
  ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
  const QList<QByteArray> lines = csv.readAll().trimmed().split('\n');
  csv.remove();
  ASSERT_EQ(lines.size(), 4) << lines.join('|').toStdString();
  EXPECT_EQ(lines[1].split(',').value(1), "5");
  EXPECT_EQ(lines[2].split(',').value(1), "nan") << "the null was exported as a value";
  EXPECT_EQ(lines[3].split(',').value(1), "7");
}

// The CSV holds every value exactly and in the C locale: a value needing more than ten significant digits reads back
// unchanged, a time is its exact display nanosecond (the mock writes a row every 100 ns), and a decimal-comma locale
// (where one is installed) does not split a number into two columns.
TEST_F(McpServerTest, ExportWritesNumbersExactlyWhateverTheLocale) {
  ASSERT_NE(loadMock(), 0);
  constexpr double kEpoch = 1731080000.123;  // a Unix time: 13 significant digits
  const auto [added, add_error] = result(call(
      "create_derived_series",
      {{"name", "epoch"}, {"inputs", {"mock/file_data/value"}}, {"expression", "value * 0 + 1731080000.123"}}));
  ASSERT_FALSE(add_error) << added;
  const std::string series = json::parse(added, nullptr, false).value("series", "");
  ASSERT_FALSE(series.empty()) << added;

  const std::string saved = std::setlocale(LC_NUMERIC, nullptr);
  bool comma_locale = false;
  for (const char* name : {"en_DK.UTF-8", "en_DK.utf8", "de_DE.UTF-8", "de_DE.utf8", "de_DE", "German_Germany.1252"}) {
    if (std::setlocale(LC_NUMERIC, name) != nullptr) {
      std::array<char, 8> probe{};
      std::snprintf(probe.data(), probe.size(), "%.1f", 1.5);
      comma_locale = std::string(probe.data()) == "1,5";
      if (comma_locale) {
        break;
      }
    }
  }
  if (!comma_locale) {
    std::setlocale(LC_NUMERIC, saved.c_str());
  }
  const auto [text, error] = result(call("export_series", {{"paths", {series}}}));
  std::setlocale(LC_NUMERIC, saved.c_str());
  ASSERT_FALSE(error) << text;

  QFile csv(QString::fromStdString(json::parse(text, nullptr, false).value("path", "")));
  ASSERT_TRUE(csv.open(QIODevice::ReadOnly));
  csv.readLine();  // header
  int rows = 0;
  std::optional<qint64> first_ns;
  qint64 row_index = 0;
  while (!csv.atEnd()) {
    const QList<QByteArray> fields = csv.readLine().trimmed().split(',');
    ASSERT_EQ(fields.size(), 2) << "comma locale: " << comma_locale << ", row: " << fields.join(',').toStdString();
    const QList<QByteArray> time = fields[0].split('.');
    ASSERT_EQ(time.size(), 2) << fields[0].toStdString();
    ASSERT_EQ(time[1].size(), 9) << fields[0].toStdString();
    bool seconds_ok = false;
    bool fraction_ok = false;
    const qint64 ns = time[0].toLongLong(&seconds_ok) * 1'000'000'000 + time[1].toLongLong(&fraction_ok);
    ASSERT_TRUE(seconds_ok && fraction_ok && !time[0].startsWith('-')) << fields[0].toStdString();
    first_ns = first_ns.value_or(ns);
    EXPECT_EQ(ns - *first_ns, 100 * row_index++) << fields[0].toStdString();
    if (!fields[1].isEmpty()) {
      EXPECT_EQ(fields[1].toDouble(), kEpoch) << fields[1].toStdString();
      ++rows;
    }
  }
  csv.remove();
  EXPECT_GT(rows, 0);
}

TEST_F(McpServerTest, AKilledExportLeavesNothingBehindNorTouchesTheFileThatWasThere) {
  ASSERT_NE(loadMock(), 0);  // samples at 100, 200 and 300 ns
  QTemporaryDir out;
  ASSERT_TRUE(out.isValid());
  const QString destination = out.filePath(u"keep.csv"_s);
  {
    QFile existing(destination);
    ASSERT_TRUE(existing.open(QIODevice::WriteOnly));
    existing.write("the user's file");
  }
  // Close to the row limit, so the writer is still at it when the stop arrives.
  const json started = json::parse(
      result(call(
                 "export_series", {{"paths", {"mock/file_data/value"}},
                                   {"path", destination.toStdString()},
                                   {"overwrite", true},
                                   {"rate_hz", 4.9e13},
                                   {"wait_s", 0}}))
          .first,
      nullptr, false);
  ASSERT_TRUE(started.contains("job_id")) << started.dump();
  const auto [killed, kill_error] = result(call("job_kill", {{"job_id", started["job_id"]}}));
  EXPECT_FALSE(kill_error) << killed;
  ASSERT_EQ(json::parse(killed, nullptr, false).value("state", ""), "killed") << killed;
  QFile kept(destination);
  ASSERT_TRUE(kept.open(QIODevice::ReadOnly));
  EXPECT_EQ(kept.readAll(), "the user's file");
  EXPECT_EQ(QDir(out.path()).entryList(QDir::Files).size(), 1) << "the stopped export left a partial file";
}

TEST_F(McpServerTest, AnExportThatOutlastsItsWaitIsAJobWhoseResultIsTheFile) {
  ASSERT_NE(loadMock(), 0);
  const json started = json::parse(
      result(call("export_series", {{"paths", {"mock/file_data/value"}}, {"rate_hz", 1e13}, {"wait_s", 0}})).first,
      nullptr, false);
  ASSERT_TRUE(started.contains("job_id")) << started.dump();
  const auto [text, error] = result(call("job_wait", {{"job_id", started["job_id"]}, {"timeout_s", 60}}));
  ASSERT_FALSE(error) << text;
  const json done = json::parse(text, nullptr, false);
  EXPECT_EQ(done.value("rows", 0), 2000001);
  const QString path = QString::fromStdString(done.value("path", ""));
  EXPECT_TRUE(QFile::exists(path)) << text;
  QFile::remove(path);
}

// A named export has its format's extension and keeps a file already there unless the agent passes overwrite: true.
TEST_F(McpServerTest, ANamedExportNeedsItsExtensionAndOverwriteToReplaceAFile) {
  ASSERT_NE(loadMock(), 0);
  QTemporaryDir out;
  ASSERT_TRUE(out.isValid());
  const json paths = {"mock/file_data/value"};
  const auto exported = [&](const QString& path, const json& more = json::object()) {
    json args = {{"paths", paths}, {"path", path.toStdString()}};
    args.update(more);
    return result(call("export_series", args));
  };
  const auto [wrong, wrong_error] = exported(out.filePath(u"data.txt"_s));
  EXPECT_TRUE(wrong_error);
  EXPECT_NE(wrong.find(".csv"), std::string::npos) << wrong;
  const auto [npy_as_csv, npy_as_csv_error] = exported(out.filePath(u"data.csv"_s), {{"format", "npy"}});
  EXPECT_TRUE(npy_as_csv_error) << npy_as_csv;
  EXPECT_TRUE(QDir(out.path()).isEmpty()) << "a refused export wrote something";

  const QString fresh = out.filePath(u"new/data.CSV"_s);  // any case
  const auto [written, written_error] = exported(fresh);
  ASSERT_FALSE(written_error) << written;
  EXPECT_TRUE(QFile::exists(fresh));

  const QString existing = out.filePath(u"keep.npy"_s);
  {
    QFile file(existing);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("the user's file");
  }
  const auto [kept, kept_error] = exported(existing, {{"format", "npy"}});
  EXPECT_TRUE(kept_error);
  EXPECT_NE(kept.find("overwrite"), std::string::npos) << kept;
  QFile check(existing);
  ASSERT_TRUE(check.open(QIODevice::ReadOnly));
  EXPECT_EQ(check.readAll(), "the user's file");
  check.close();

  const auto [replaced, replaced_error] = exported(existing, {{"format", "npy"}, {"overwrite", true}});
  ASSERT_FALSE(replaced_error) << replaced;
  ASSERT_TRUE(check.open(QIODevice::ReadOnly));
  EXPECT_TRUE(check.readAll().startsWith("\x93NUMPY"));
}

// A file that appears at the path while the export runs is kept too: the check repeats just before the file is put in
// place. The worker threads are held busy so the export waits in line while the file appears.
TEST_F(McpServerTest, ANamedExportKeepsAFileThatAppearedWhileItRan) {
  ASSERT_NE(loadMock(), 0);
  QTemporaryDir out;
  ASSERT_TRUE(out.isValid());
  const QString destination = out.filePath(u"late.csv"_s);
  PJ::EnginePool& pool = window_->appSession().sessionManager().enginePool();
  auto release = std::make_shared<std::atomic<bool>>(false);
  for (int i = 0; i < pool.sharedLaneThreads(); ++i) {
    static_cast<void>(pool.submit(
        {.compute =
             [release](const PJ::EnginePool::CancelToken&) {
               while (!release->load()) {
                 std::this_thread::sleep_for(std::chrono::milliseconds(5));
               }
             },
         .publish = [](const PJ::EnginePool::Outcome&) {}}));
  }
  const json started = json::parse(
      result(call(
                 "export_series",
                 {{"paths", {"mock/file_data/value"}}, {"path", destination.toStdString()}, {"wait_s", 0}}))
          .first,
      nullptr, false);
  {
    QFile appeared(destination);
    EXPECT_TRUE(appeared.open(QIODevice::WriteOnly));
    appeared.write("the user's file");
  }
  release->store(true);
  ASSERT_TRUE(started.contains("job_id")) << started.dump();
  const auto [text, error] = result(call("job_wait", {{"job_id", started["job_id"]}, {"timeout_s", 60}}));
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("overwrite"), std::string::npos) << text;
  QFile kept(destination);
  ASSERT_TRUE(kept.open(QIODevice::ReadOnly));
  EXPECT_EQ(kept.readAll(), "the user's file");
}

// A plugin configuration reaches an agent with its secrets as the sentinel, at any depth. Passed back, the sentinel
// keeps the value this file was loaded with; with none saved at that key path the call is refused, naming it.
TEST_F(McpServerTest, ConfigSecretsReadAsTheSentinelAndPassedBackKeepTheSavedValue) {
  const QString path = pj_app_test::makeMockFile(data_, u"secret.mock"_s);
  const json config = {{"mqtt", {{"password", "s3cret"}, {"host", "broker"}}}, {"note", "first"}};
  const auto [opened, open_error] = result(call("open_file", {{"path", path.toStdString()}, {"config", config}}));
  ASSERT_FALSE(open_error) << opened;
  EXPECT_EQ(opened.find("s3cret"), std::string::npos) << opened;
  EXPECT_EQ(json::parse(opened)["config"]["mqtt"]["password"], PJ::mcp::kRedacted) << opened;

  const auto [status, status_error] = result(call("get_status", json::object()));
  ASSERT_FALSE(status_error) << status;
  EXPECT_EQ(status.find("s3cret"), std::string::npos) << status;
  json template_config;
  const json datasets = json::parse(status)["datasets"];
  for (const json& dataset : datasets) {
    template_config = dataset.value("config", json());
  }
  ASSERT_EQ(template_config["mqtt"]["password"], PJ::mcp::kRedacted) << status;

  const auto& sources = window_->appSession().sessionManager().loadedSources();
  const std::size_t first = sources.size();
  json changed = template_config;
  changed["note"] = "second";
  const auto [moved, moved_error] = result(call("open_file", {{"path", path.toStdString()}, {"config", changed}}));
  EXPECT_TRUE(moved_error) << "a changed configuration took the saved password: " << moved;
  EXPECT_NE(moved.find("changes /note while keeping a saved secret"), std::string::npos) << moved;
  EXPECT_EQ(sources.size(), first);

  const auto [again, again_error] =
      result(call("open_file", {{"path", path.toStdString()}, {"config", template_config}}));
  ASSERT_FALSE(again_error) << again;
  ASSERT_EQ(sources.size(), first) << "the same file loads in place of the first";
  const json used = json::parse(sources.back().plugin_config_json.toStdString(), nullptr, false);
  EXPECT_EQ(used["mqtt"].value("password", ""), "s3cret") << "the sentinel did not restore the saved password";

  const std::size_t loaded = sources.size();
  const auto [refused, refused_error] = result(call(
      "open_file", {{"path", pj_app_test::makeMockFile(data_, u"other.mock"_s).toStdString()},
                    {"config", {{"auth", {{"api_key", PJ::mcp::kRedacted}}}}}}));
  EXPECT_TRUE(refused_error);
  EXPECT_NE(refused.find("/auth/api_key"), std::string::npos) << refused;
  EXPECT_EQ(window_->appSession().sessionManager().loadedSources().size(), loaded) << "a refused call loaded a file";
}

// screenshot only reads: an agent's tab comes forward with plot_tab (or scene_view) focus, and a screenshot given a
// tab says so.
TEST_F(McpServerTest, ScreenshotTakesNoTabAndPlotTabFocusBringsOneForward) {
  ASSERT_FALSE(result(call("plot_tab", {{"action", "create"}, {"tab", "mine"}})).second);
  const auto [refused, refused_error] = result(call("screenshot", {{"tab", "mine"}}));
  EXPECT_TRUE(refused_error);
  EXPECT_EQ(refused, "screenshot takes no argument 'tab'; it takes: max_width");
  const auto [focused, focus_error] = result(call("plot_tab", {{"action", "focus"}, {"tab", "mine"}}));
  EXPECT_FALSE(focus_error) << focused;
}

/// The agent's tab "mine" with the mock's value plotted.
void plotMine(const std::function<Answer(const std::string&, const json&)>& call) {
  for (const json& args :
       {json{{"action", "create"}, {"tab", "mine"}},
        json{{"action", "add"}, {"tab", "mine"}, {"curves", {"mock/file_data/value"}}}}) {
    const Answer answer = call("plot_tab", args);
    const json& r = answer.body.value("result", json::object());
    ASSERT_FALSE(r.value("isError", false)) << answer.body.dump();
  }
}

std::string readAll(const QString& path) {
  QFile file(path);
  return file.open(QIODevice::ReadOnly) ? file.readAll().toStdString() : std::string();
}

class McpLayoutTest : public McpServerTest {
 protected:
  void plot() {
    plotMine([this](const std::string& tool, const json& args) { return call(tool, args); });
  }
  /// save_layout's text, with no path: bind_sources as given, or the tool's default when absent.
  std::string layoutText(std::optional<bool> bind_sources = true) {
    json args = json::object();
    if (bind_sources.has_value()) {
      args["bind_sources"] = *bind_sources;
    }
    const auto [text, error] = result(call("save_layout", args));
    EXPECT_FALSE(error) << text;
    return json::parse(text, nullptr, false).value("xml", "");
  }
  /// Every visible message box, by its title.
  static QStringList boxTexts() {
    QStringList texts;
    for (PJ::MessageBox* box : visible<PJ::MessageBox>()) {
      texts.push_back(box->windowTitle());
    }
    return texts;
  }
  /// `text` with every `from` replaced by `to`.
  static std::string replaced(std::string text, const std::string& from, const std::string& to) {
    for (std::size_t at = text.find(from); at != std::string::npos; at = text.find(from, at + to.size())) {
      text.replace(at, from.size(), to);
    }
    return text;
  }
  /// A window with nothing in it, its public access open: what a load replaces without asking.
  void freshWindow() {
    window_.reset();
    window_ = std::make_unique<PJ::MainWindow>(extensions_.path());
    openPublic();
  }
};

// save_layout with path writes exactly what File → Save Layout writes and answers the path, not the text; a file
// already at path is kept unless overwrite, and only a layout file is ever replaced. As text alone its paths stay
// absolute.
TEST_F(McpLayoutTest, SaveLayoutReturnsWhatTheMenusSaveWrites) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const QString menu_path = data_.filePath(u"menu.pj4.xml"_s);
  PJ::McpTestPeer::saveLayoutAsTheMenuDoes(*window_, menu_path, true);
  const std::string expected = readAll(menu_path);
  ASSERT_FALSE(expected.empty());
  const std::string mock_path = dataPath(u"a.mock"_s);
  EXPECT_NE(expected.find("filename=\"a.mock\""), std::string::npos) << "relative to the layout's folder";

  const std::string agent_path = data_.filePath(u"agent"_s).toStdString();
  const auto [text, error] = result(call("save_layout", {{"path", agent_path}}));
  ASSERT_FALSE(error) << text;
  const json saved = json::parse(text, nullptr, false);
  EXPECT_EQ(saved.value("path", ""), agent_path + ".pj4.xml") << "the extension is added, as the menu adds it";
  EXPECT_FALSE(saved.contains("xml")) << "the file is the answer: " << text;
  EXPECT_EQ(saved.value("bytes", 0U), expected.size()) << text;
  EXPECT_EQ(readAll(QString::fromStdString(agent_path + ".pj4.xml")), expected);

  const auto [kept, kept_error] = result(call("save_layout", {{"path", agent_path + ".pj4.xml"}}));
  EXPECT_TRUE(kept_error) << kept;
  EXPECT_NE(kept.find("overwrite"), std::string::npos) << kept;
  EXPECT_FALSE(result(call("save_layout", {{"path", agent_path + ".pj4.xml"}, {"overwrite", true}})).second);
  EXPECT_TRUE(result(call("save_layout", {{"path", "relative.pj4.xml"}})).second);

  const std::string bound = layoutText();
  EXPECT_NE(bound.find("filename=\"" + mock_path + "\""), std::string::npos) << bound;
  EXPECT_NE(bound.find("previouslyLoaded_Datafiles"), std::string::npos) << bound;
  const std::string generic = layoutText(/*bind_sources=*/false);
  EXPECT_EQ(generic.find("previouslyLoaded_Datafiles"), std::string::npos) << generic;
  EXPECT_NE(generic.find("binding=\"generic\""), std::string::npos) << generic;
  EXPECT_EQ(layoutText(std::nullopt), generic) << "text is generic unless the agent asks for sources";
}

// overwrite replaces only a layout file: a file of another kind and a folder are refused, and left as they were.
TEST_F(McpLayoutTest, SaveLayoutOverwritesOnlyALayoutFile) {
  const QString other = data_.filePath(u"notes.txt"_s);
  {
    QFile file(other);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("the user's notes");
  }
  const auto [wrong, wrong_error] = result(call("save_layout", {{"path", other.toStdString()}, {"overwrite", true}}));
  EXPECT_TRUE(wrong_error) << wrong;
  EXPECT_NE(wrong.find(".xml"), std::string::npos) << wrong;
  EXPECT_EQ(readAll(other), "the user's notes");

  const QString folder = data_.filePath(u"folder.pj4.xml"_s);
  ASSERT_TRUE(QDir().mkpath(folder));
  const auto [dir, dir_error] = result(call("save_layout", {{"path", folder.toStdString()}, {"overwrite", true}}));
  EXPECT_TRUE(dir_error) << dir;
  EXPECT_NE(dir.find("folder"), std::string::npos) << dir;
  EXPECT_TRUE(QFileInfo(folder).isDir());
}

// Source-bound text names the stream with its settings, a secret as the sentinel; the file at path keeps the secret.
TEST_F(McpLayoutTest, SaveLayoutTextRedactsAStreamsSecretsAndTheFileKeepsThem) {
  const auto [started, start_error] = result(call(
      "start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}, {"password", "s3cret"}}}}));
  ASSERT_FALSE(start_error) << started;
  const std::string bound = layoutText(true);
  EXPECT_NE(bound.find("streamInfo"), std::string::npos) << bound;
  EXPECT_EQ(bound.find("s3cret"), std::string::npos) << bound;
  EXPECT_NE(bound.find(PJ::mcp::kRedacted), std::string::npos) << bound;
  EXPECT_EQ(layoutText(std::nullopt).find("streamInfo"), std::string::npos);

  const QString path = data_.filePath(u"stream.pj4.xml"_s);
  ASSERT_FALSE(result(call("save_layout", {{"path", path.toStdString()}})).second);
  EXPECT_NE(readAll(path).find("s3cret"), std::string::npos) << "the file is the menu's, bound by default";
}

// Text whose secrets were redacted is refused before anyone is asked: loaded, the stream it names would not match the
// running one and a second session would start with the sentinel as its password. The file keeps the secret.
TEST_F(McpLayoutTest, LoadLayoutRefusesTextWhoseSecretsWereRedacted) {
  const auto [started, start_error] = result(call(
      "start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}, {"password", "s3cret"}}}}));
  ASSERT_FALSE(start_error) << started;
  PJ::McpTestPeer::addUndoStep(*window_);  // work the user would be asked about
  const std::string bound = layoutText(true);
  ASSERT_NE(bound.find(PJ::mcp::kRedacted), std::string::npos) << bound;

  bool asked = false;
  const auto [text, error] = result(call("load_layout", {{"xml", bound}}, clicker(u"Replace"_s, asked)));
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("save_layout {path}"), std::string::npos) << text;
  EXPECT_FALSE(asked) << "the user was asked about a load that cannot go ahead";
  EXPECT_EQ(window_->streamingSources().layoutSources().size(), 1U) << "a second session started";
  const QString path = data_.filePath(u"after.pj4.xml"_s);
  ASSERT_FALSE(result(call("save_layout", {{"path", path.toStdString()}})).second);
  EXPECT_NE(readAll(path).find("s3cret"), std::string::npos) << "the running stream's password changed";
}

// A configuration with no secret keeps its text byte for byte in save_layout's text, so loading the text back finds
// its stream running (a configuration is matched by its text) instead of starting a second one.
TEST_F(McpLayoutTest, BoundTextWithNoSecretLoadsBackOntoTheRunningStream) {
  const auto [started, start_error] =
      result(call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}}}}));
  ASSERT_FALSE(start_error) << started;
  // A plugin writes its configuration as it likes; started from a layout, that text is the session's.
  const std::string spaced = replaced(layoutText(true), R"({"topic":"live"})", R"({ "topic": "live" })");
  ASSERT_NE(spaced.find(R"({ "topic": "live" })"), std::string::npos) << spaced;
  freshWindow();
  const auto [first, first_error] = result(call("load_layout", {{"xml", spaced}}));
  ASSERT_FALSE(first_error) << first;
  ASSERT_EQ(window_->streamingSources().layoutSources().size(), 1U);

  const std::string again = layoutText(true);
  EXPECT_NE(again.find(R"({ "topic": "live" })"), std::string::npos) << again;
  bool replaced_it = false;
  const auto [text, error] = result(call("load_layout", {{"xml", again}}, clicker(u"Replace"_s, replaced_it)));
  EXPECT_FALSE(error) << text;
  EXPECT_EQ(window_->streamingSources().layoutSources().size(), 1U) << "the running stream was not recognised";
}

// A derived series' parameters are a configuration too: a secret in them reads as the sentinel, and text holding it is
// refused.
TEST_F(McpLayoutTest, SaveLayoutTextRedactsADerivedSeriesSecretParams) {
  ASSERT_NE(loadMock(), 0);
  const auto [added, add_error] = result(call(
      "add_script_series", {{"name", "keyed"},
                            {"inputs", {"mock/file_data/value"}},
                            {"params", {{"password", "s3cret"}, {"gain", 2}}},
                            {"script",
                             "return { name = \"keyed\", create = function(params) return { calculate = function(t, v) "
                             "return v * params.gain end } end }"}}));
  ASSERT_FALSE(add_error) << added;
  const std::string text = layoutText();
  EXPECT_EQ(text.find("s3cret"), std::string::npos) << text;
  EXPECT_NE(text.find(PJ::mcp::kRedacted), std::string::npos) << text;
  bool asked = false;
  const auto [loaded, load_error] = result(call("load_layout", {{"xml", text}}, clicker(u"Cancel"_s, asked)));
  EXPECT_TRUE(load_error) << loaded;
  EXPECT_FALSE(asked);
  EXPECT_NE(loaded.find(PJ::mcp::kRedacted), std::string::npos) << loaded;
}

// A "<redacted>" under a key that names no secret is a value like any other, never taken for a redacted secret: a
// derived series whose label reads it saves to a file and loads back from it, and from save_layout's text.
TEST_F(McpLayoutTest, ASentinelValueUnderAKeyThatIsNoSecretLoads) {
  ASSERT_NE(loadMock(), 0);
  const auto [added, add_error] = result(call(
      "add_script_series", {{"name", "labelled"},
                            {"inputs", {"mock/file_data/value"}},
                            {"params", {{"label", PJ::mcp::kRedacted}, {"gain", 2}}},
                            {"script",
                             "return { name = \"labelled\", create = function(params) return { calculate = "
                             "function(t, v) return v * params.gain end } end }"}}));
  ASSERT_FALSE(add_error) << added;
  const QString path = data_.filePath(u"labelled.pj4.xml"_s);
  ASSERT_FALSE(result(call("save_layout", {{"path", path.toStdString()}})).second);
  ASSERT_NE(readAll(path).find(PJ::mcp::kRedacted), std::string::npos);

  bool replaced_file = false;
  const auto [from_file, file_error] =
      result(call("load_layout", {{"path", path.toStdString()}}, clicker(u"Replace"_s, replaced_file)));
  EXPECT_FALSE(file_error) << from_file;
  const std::string text = layoutText();
  ASSERT_NE(text.find(PJ::mcp::kRedacted), std::string::npos) << text;
  bool replaced_text = false;
  const auto [from_text, text_error] =
      result(call("load_layout", {{"xml", text}}, clicker(u"Replace"_s, replaced_text)));
  EXPECT_FALSE(text_error) << from_text;
}

// A Custom Widget's configuration is redacted in save_layout's text as a plugin's is, its other settings kept; the file
// keeps the secret.
TEST_F(McpLayoutTest, SaveLayoutTextRedactsACustomWidgetsSecret) {
  pj_cw_test::g = pj_cw_test::PluginStats{};
  ASSERT_TRUE(window_->appSession().extensionCatalog().pluginCatalog().registerStaticWidget(pj_cw_test::goodVtable()));
  ASSERT_NE(loadMock(), 0);
  const std::string widget_layout =
      R"(<?xml version='1.0' encoding='UTF-8'?><root format="PlotJuggler" pj4_version="4">)"
      R"(<tabbed_widget parent="main_window"><Tab id="t1" containers="1"><Container><DockArea id="a1" name="Widget">)"
      R"(<CustomWidget plugin="test_widgets" type="gauge" plugin_version="1.2.3">)"
      R"(<config><![CDATA[{"unit":"km","api_token":"s3cret"}]]></config></CustomWidget>)"
      R"(</DockArea></Container></Tab></tabbed_widget></root>)";
  bool replaced_it = false;
  const auto [loaded, load_error] =
      result(call("load_layout", {{"xml", widget_layout}}, clicker(u"Replace"_s, replaced_it)));
  ASSERT_FALSE(load_error) << loaded;
  ASSERT_NE(pj_cw_test::g.last_config.find("s3cret"), std::string::npos) << pj_cw_test::g.last_config;

  const std::string text = layoutText(false);
  EXPECT_EQ(text.find("s3cret"), std::string::npos) << text;
  EXPECT_NE(text.find(PJ::mcp::kRedacted), std::string::npos) << text;
  EXPECT_NE(text.find("km"), std::string::npos) << text;
  const QString path = data_.filePath(u"widget.pj4.xml"_s);
  ASSERT_FALSE(result(call("save_layout", {{"path", path.toStdString()}})).second);
  EXPECT_NE(readAll(path).find("s3cret"), std::string::npos);
}

// load_layout from text and from a file restores the agent's tab, its curve and its derived series, still the agent's
// (get_status, list_created); saving again gives the same layout. A workspace with nothing in it is replaced without
// asking; one with work in it only after the user agrees. Text never becomes a recent layout; a file does, by its
// clean absolute path.
TEST_F(McpLayoutTest, LoadLayoutFromTextOrFileRestoresTheAgentsWorkAndSavesTheSame) {
  window_->show();  // a hidden window's splitters do not keep the sizes a layout gives them
  ASSERT_NE(loadWithDependentSeries(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string saved = layoutText();
  ASSERT_FALSE(saved.empty());

  freshWindow();
  window_->show();
  const QStringList recent_before = PJ::McpTestPeer::recentLayouts(*window_);
  bool asked = false;
  const auto [text, error] = result(call("load_layout", {{"xml", saved}}, clicker(u"Replace"_s, asked)));
  ASSERT_FALSE(error) << text;
  EXPECT_FALSE(asked) << "nothing would have been lost";
  EXPECT_TRUE(json::parse(text, nullptr, false).value("loaded", false)) << text;
  const json status = json::parse(result(call("get_status", json::object())).first, nullptr, false);
  EXPECT_EQ(status["agent_tabs"], json::array({"mine"})) << status.dump();
  const json created = json::parse(result(call("list_created", json::object())).first, nullptr, false);
  EXPECT_NE(created.dump().find("doubled"), std::string::npos) << created.dump();
  EXPECT_FALSE(result(call("plot_tab", {{"action", "focus"}, {"tab", "mine"}})).second);
  EXPECT_EQ(layoutText(), saved);
  EXPECT_EQ(PJ::McpTestPeer::recentLayouts(*window_), recent_before);

  // Written without save_layout, which would record it itself.
  const QString path = data_.filePath(u"saved.pj4.xml"_s);
  {
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(QByteArray::fromStdString(saved));
  }
  bool replaced = false;
  const std::string unclean = data_.filePath(u"sub/../saved.pj4.xml"_s).toStdString();
  ASSERT_TRUE(QDir().mkpath(data_.filePath(u"sub"_s)));
  const auto [from_file, file_error] =
      result(call("load_layout", {{"path", unclean}}, clicker(u"Replace"_s, replaced)));
  ASSERT_FALSE(file_error) << from_file;
  EXPECT_TRUE(replaced) << "the user's workspace had work in it";
  EXPECT_EQ(layoutText(), saved);
  const QStringList recent = PJ::McpTestPeer::recentLayouts(*window_);
  ASSERT_FALSE(recent.isEmpty());
  EXPECT_EQ(recent.front(), path);
}

// The user's Cancel leaves everything as it was, and the agent hears that the user said no.
TEST_F(McpLayoutTest, LoadLayoutTheUserRefusesChangesNothing) {
  ASSERT_NE(loadMock(), 0);
  const std::string other = layoutText();
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string before = layoutText();
  bool cancelled = false;
  const auto [text, error] = result(call("load_layout", {{"xml", other}}, clicker(u"Cancel"_s, cancelled)));
  EXPECT_TRUE(cancelled);
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("user"), std::string::npos) << text;
  EXPECT_EQ(layoutText(), before);
}

// An open toolbox and undo history are work a load would discard: the user is asked.
TEST_F(McpLayoutTest, LoadLayoutAsksWhenAToolboxIsOpenOrThereIsUndoHistory) {
  freshWindow();
  const std::string empty = layoutText();
  PJ::McpTestPeer::setFakeToolboxOpen(*window_, true);
  bool asked = false;
  const auto [text, error] = result(call("load_layout", {{"xml", empty}}, clicker(u"Cancel"_s, asked)));
  PJ::McpTestPeer::setFakeToolboxOpen(*window_, false);
  EXPECT_TRUE(asked) << text;
  EXPECT_TRUE(error) << text;

  ASSERT_FALSE(PJ::McpTestPeer::undoSize(*window_) > 1U);
  PJ::McpTestPeer::addUndoStep(*window_);
  bool asked_again = false;
  const auto [again, again_error] = result(call("load_layout", {{"xml", empty}}, clicker(u"Cancel"_s, asked_again)));
  EXPECT_TRUE(asked_again) << again;
}

// Text that does not parse, or parses but is no layout, is refused with the reason before the user is asked, and
// changes nothing.
TEST_F(McpLayoutTest, LoadLayoutOfInvalidXmlFailsAndChangesNothing) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string before = layoutText();
  bool asked = false;
  const auto [text, error] =
      result(call("load_layout", {{"xml", "<root><tabbed_widget>"}}, clicker(u"Cancel"_s, asked)));
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("not a valid PJ4 layout"), std::string::npos) << text;
  for (const char* other : {"<config><plot/></config>", "<root><plots/></root>"}) {
    bool asked_here = false;
    const auto [refused, refused_error] =
        result(call("load_layout", {{"xml", other}}, clicker(u"Cancel"_s, asked_here)));
    asked = asked || asked_here;
    EXPECT_TRUE(refused_error) << refused;
    EXPECT_NE(refused.find("not a PJ4 layout"), std::string::npos) << refused;
  }
  EXPECT_FALSE(asked);
  EXPECT_EQ(layoutText(), before);
  EXPECT_TRUE(result(call("load_layout", json::object())).second);
  EXPECT_TRUE(result(call("load_layout", {{"xml", before}, {"path", "/x.pj4.xml"}})).second);
  EXPECT_TRUE(result(call("load_layout", {{"path", data_.filePath(u"none.pj4.xml"_s).toStdString()}})).second);
}

// The text is Unicode already: an encoding declaration in it does not decode it a second time.
TEST_F(McpLayoutTest, LoadLayoutIgnoresTheTextsEncodingDeclaration) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string named =
      replaced(replaced(layoutText(), "encoding='UTF-8'", "encoding='ISO-8859-1'"), "\"mine\"", "\"m\xC3\xAFne\"");
  ASSERT_NE(named.find("ISO-8859-1"), std::string::npos);
  freshWindow();
  bool replaced_it = false;
  const auto [text, error] = result(call("load_layout", {{"xml", named}}, clicker(u"Replace"_s, replaced_it)));
  ASSERT_FALSE(error) << text;
  const json status = json::parse(result(call("get_status", json::object())).first, nullptr, false);
  EXPECT_EQ(status["agent_tabs"], json::array({"m\xC3\xAFne"})) << status.dump();
}

// What the app reports while loading reaches the agent as text: a newer pj4_version and a data file that is gone load
// with warnings; a layout whose data cannot come back fails with the app's reason. No dialog opens for any of it.
TEST_F(McpLayoutTest, LoadLayoutReturnsTheAppsWarningsAndErrors) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string mock_path = dataPath(u"a.mock"_s);
  std::string missing = replaced(layoutText(), mock_path, dataPath(u"gone.mock"_s));
  const std::size_t version = missing.find("pj4_version=\"");
  ASSERT_NE(version, std::string::npos);
  missing.replace(version, std::string("pj4_version=\"").size(), "pj4_version=\"99");

  bool replaced_it = false;
  const auto [text, error] = result(call("load_layout", {{"xml", missing}}, clicker(u"Replace"_s, replaced_it)));
  ASSERT_FALSE(error) << text;
  const std::string warnings = json::parse(text, nullptr, false)["warnings"].dump();
  EXPECT_NE(warnings.find("newer PJ4"), std::string::npos) << text;
  EXPECT_NE(warnings.find("does not exist on disk"), std::string::npos) << text;
  EXPECT_TRUE(boxTexts().isEmpty()) << boxTexts().join(u" | ").toStdString();
  const json listed = json::parse(text, nullptr, false)["warnings"];
  EXPECT_EQ(std::set<json>(listed.begin(), listed.end()).size(), listed.size()) << "a warning repeats: " << text;

  // A layout data file that exists but does not load: the File Loader's failure is part of the answer.
  const QString bogus = data_.filePath(u"data.pjbogus"_s);
  {
    QFile file(bogus);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("bogus");
  }
  bool replaced_bogus = false;
  const auto [unloadable, unloadable_error] = result(call(
      "load_layout", {{"xml", replaced(missing, dataPath(u"gone.mock"_s), bogus.toStdString())}},
      clicker(u"Replace"_s, replaced_bogus)));
  EXPECT_NE(unloadable.find("Could not load '"), std::string::npos) << unloadable;
  EXPECT_NE(unloadable.find("data.pjbogus"), std::string::npos) << unloadable;
  EXPECT_TRUE(boxTexts().isEmpty()) << boxTexts().join(u" | ").toStdString();

  const auto datasets = window_->appSession().catalogModel().datasets();
  ASSERT_EQ(datasets.size(), 1U);
  window_->removeDatasets({datasets.front().first});
  bool again = false;
  const auto [failed, failed_error] = result(call("load_layout", {{"xml", missing}}, clicker(u"Replace"_s, again)));
  EXPECT_TRUE(failed_error) << failed;
  EXPECT_NE(failed.find("could not be restored"), std::string::npos) << failed;
  EXPECT_TRUE(boxTexts().isEmpty()) << boxTexts().join(u" | ").toStdString();
}

// Text has no folder: a data path relative in it is reported, never resolved against the working directory.
TEST_F(McpLayoutTest, LoadLayoutReportsARelativePathInText) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string relative = replaced(layoutText(), dataPath(u"a.mock"_s), "a.mock");
  freshWindow();
  const QString cwd = QDir::currentPath();
  ASSERT_TRUE(QDir::setCurrent(data_.path()));  // where a.mock would be found
  const auto [text, error] = result(call("load_layout", {{"xml", relative}}));
  QDir::setCurrent(cwd);
  EXPECT_NE(text.find("'a.mock' relative to its folder"), std::string::npos) << text;
  EXPECT_TRUE(window_->appSession().catalogModel().datasets().empty()) << "a relative path was resolved";
  EXPECT_TRUE(boxTexts().isEmpty()) << boxTexts().join(u" | ").toStdString();
}

// One layout load at a time: while one has not settled another is refused as busy, before anyone is asked though the
// workspace holds work.
TEST_F(McpLayoutTest, LoadLayoutIsRefusedWhileALayoutLoadIsPending) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string layout = layoutText();
  ASSERT_TRUE(window_->layoutLoadWouldDiscardWork());
  PJ::McpTestPeer::setProgressiveLayoutInFlight(*window_, true);
  bool asked = false;
  const auto [text, error] = result(call("load_layout", {{"xml", layout}}, clicker(u"Cancel"_s, asked)));
  PJ::McpTestPeer::setProgressiveLayoutInFlight(*window_, false);
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("busy"), std::string::npos) << text;
  EXPECT_FALSE(asked) << "the user was asked about a load that was refused";
  bool asked_after = false;
  const auto [after, after_error] = result(call("load_layout", {{"xml", layout}}, clicker(u"Cancel"_s, asked_after)));
  EXPECT_EQ(after.find("busy"), std::string::npos) << after;
  EXPECT_TRUE(asked_after);
}

// While the user is asked, a second load_layout is refused by the question itself, a dialog of the user's like any
// other (named in the refusal), and the first call holds the server busy until the answer.
TEST_F(McpLayoutTest, ASecondLoadUnderTheQuestionIsRefusedByItAndBusyHoldsUntilTheAnswer) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string layout = layoutText();
  std::optional<bool> busy_under_question;
  std::optional<json> second;
  QTcpSocket other;  // stands for a second call's connection
  bool cancelled = false;
  const std::function<void()> click = clicker(u"Cancel"_s, cancelled);
  const auto [text, error] = result(call("load_layout", {{"xml", layout}}, [&] {
    if (!busy_under_question.has_value() && !visible<PJ::MessageBox>().empty()) {
      busy_under_question = PJ::McpTestPeer::layoutLoadBusy(*server());
      PJ::McpTestPeer::callTool(
          *server(), QByteArray::fromStdString(token_), &other, "load_layout", {{"xml", layout}},
          [&second](json reply) { second = std::move(reply); });
    }
    click();
  }));
  EXPECT_TRUE(cancelled);
  ASSERT_TRUE(busy_under_question.has_value());
  EXPECT_TRUE(*busy_under_question);
  ASSERT_TRUE(second.has_value()) << "the second call was never answered";
  EXPECT_TRUE(second->value("isError", false)) << second->dump();
  EXPECT_NE(second->dump().find("'Load Layout'"), std::string::npos) << second->dump();
  EXPECT_FALSE(PJ::McpTestPeer::layoutLoadBusy(*server()));
}

// A download that ends while another layout load is in flight is refused as busy, and asks nothing.
TEST_F(McpLayoutTest, ALayoutDownloadedWhileAnotherLoadIsInFlightIsRefused) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string layout = layoutText();
  pj_app_test::RouteServer http;
  http.hold(u"/held.pj4.xml"_s);
  http.route(u"/held.pj4.xml"_s, QByteArray::fromStdString(layout));
  bool asked = false;
  const std::function<void()> click = clicker(u"Cancel"_s, asked);
  bool released = false;
  const auto [text, error] =
      result(call("load_layout", {{"url", http.url(u"/held.pj4.xml"_s).toString().toStdString()}}, [&] {
        if (!released && PJ::McpTestPeer::layoutLoadBusy(*server())) {
          released = true;
          PJ::McpTestPeer::setProgressiveLayoutInFlight(*window_, true);  // a load of the user's, mid-download
          http.release();
        }
        click();
      }));
  PJ::McpTestPeer::setProgressiveLayoutInFlight(*window_, false);
  EXPECT_TRUE(released);
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("busy"), std::string::npos) << text;
  EXPECT_FALSE(asked) << "the user was asked about a load that was refused";
  EXPECT_FALSE(PJ::McpTestPeer::layoutLoadBusy(*server()));
}

// A download that ends while the user has a dialog open is refused as any call under it is, and asks nothing.
TEST_F(McpLayoutTest, ALayoutDownloadedUnderTheUsersDialogIsRefused) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  const std::string bound = layoutText(true);
  freshWindow();
  pj_app_test::RouteServer http;
  http.hold(u"/held.pj4.xml"_s);
  http.route(u"/held.pj4.xml"_s, QByteArray::fromStdString(bound));
  QDialog users(window_.get());
  users.setModal(true);
  users.setWindowTitle(u"The user's own"_s);
  const auto [text, error] =
      result(call("load_layout", {{"url", http.url(u"/held.pj4.xml"_s).toString().toStdString()}}, [&] {
        if (!users.isVisible() && PJ::McpTestPeer::layoutLoadBusy(*server())) {
          users.show();  // the download is under way
          http.release();
        }
      }));
  users.hide();
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("The user's own"), std::string::npos) << text;
  EXPECT_TRUE(boxTexts().isEmpty()) << boxTexts().join(u" | ").toStdString();
  EXPECT_TRUE(window_->appSession().catalogModel().datasets().empty()) << "the layout loaded under the dialog";
  EXPECT_FALSE(PJ::McpTestPeer::layoutLoadBusy(*server()));
}

#ifdef PJ_WITH_SCENE3D
// A layout whose one tab holds a 3D scene with a robot model, its package root relative to where the layout is.
constexpr const char* kRelativeRobotRootLayout =
    R"(<?xml version='1.0' encoding='UTF-8'?><root format="PlotJuggler" pj4_version="4">)"
    R"(<tabbed_widget parent="main_window"><Tab id="t1" tab_name="robot" containers="1"><Container>)"
    R"(<DockArea id="a1" name="robot"><scene3d version="1"><layer local="true" dataset_id="0" topic_name="" )"
    R"(object_type="kRobotDescription" display_name="robot" order="0" visible="true">)"
    R"(<robot_model source_type="topic" package_url_roots='{"pkg":"assets/pkg/"}'/></layer></scene3d>)"
    R"(</DockArea></Container></Tab></tabbed_widget></root>)";

// A url's layout anchors its relative Scene3D resources at the url; text has nothing to anchor them to.
TEST_F(McpLayoutTest, ALayoutFromAUrlAnchorsItsSceneResourcesThere) {
  ASSERT_NE(loadMock(), 0);
  pj_app_test::RouteServer http;
  http.route(u"/presets/robot.pj4.xml"_s, kRelativeRobotRootLayout);
  bool replaced_it = false;
  const auto [text, error] = result(call(
      "load_layout", {{"url", http.url(u"/presets/robot.pj4.xml"_s).toString().toStdString()}},
      clicker(u"Replace"_s, replaced_it)));
  ASSERT_FALSE(error) << text;
  const std::string saved = layoutText(false);
  EXPECT_NE(saved.find(http.url(u"/presets/assets/pkg/"_s).toString().toStdString()), std::string::npos) << saved;

  bool replaced_again = false;
  const auto [from_text, text_error] =
      result(call("load_layout", {{"xml", kRelativeRobotRootLayout}}, clicker(u"Replace"_s, replaced_again)));
  EXPECT_TRUE(text_error) << from_text;
  EXPECT_NE(from_text.find("cannot be loaded"), std::string::npos) << from_text;
}

// A redirected url anchors the resources where the layout was found, not where it was asked for.
TEST_F(McpLayoutTest, ARedirectedLayoutAnchorsItsSceneResourcesWhereItWasFound) {
  ASSERT_NE(loadMock(), 0);
  pj_app_test::RouteServer http;
  http.route(u"/presets/robot.pj4.xml"_s, kRelativeRobotRootLayout);
  http.redirect(u"/moved/robot.pj4.xml"_s, u"/presets/robot.pj4.xml"_s);
  bool replaced_it = false;
  const auto [text, error] = result(call(
      "load_layout", {{"url", http.url(u"/moved/robot.pj4.xml"_s).toString().toStdString()}},
      clicker(u"Replace"_s, replaced_it)));
  ASSERT_FALSE(error) << text;
  const std::string saved = layoutText(false);
  EXPECT_NE(saved.find(http.url(u"/presets/assets/pkg/"_s).toString().toStdString()), std::string::npos) << saved;
  EXPECT_EQ(saved.find("/moved/"), std::string::npos) << saved;
}
#endif

// A url's layout downloads, then loads as text does: warnings back, no dialog. While it downloads another load is
// busy, and job_kill stops the download, after which nothing loads.
TEST_F(McpLayoutTest, LoadLayoutFromAUrlReturnsWarningsAndItsDownloadCanBeKilled) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_NO_FATAL_FAILURE(plot());
  std::string missing = replaced(layoutText(), dataPath(u"a.mock"_s), dataPath(u"gone.mock"_s));
  pj_app_test::RouteServer http;
  http.route(u"/layout.pj4.xml"_s, QByteArray::fromStdString(missing));

  bool replaced_it = false;
  const auto [text, error] = result(call(
      "load_layout", {{"url", http.url(u"/layout.pj4.xml"_s).toString().toStdString()}},
      clicker(u"Replace"_s, replaced_it)));
  ASSERT_FALSE(error) << text;
  EXPECT_TRUE(replaced_it);
  EXPECT_NE(text.find("does not exist on disk"), std::string::npos) << text;
  EXPECT_TRUE(boxTexts().isEmpty()) << boxTexts().join(u" | ").toStdString();

  const std::string before = layoutText();
  http.hold(u"/held.pj4.xml"_s);
  http.route(u"/held.pj4.xml"_s, QByteArray::fromStdString(missing));
  const auto [pending, pending_error] =
      result(call("load_layout", {{"url", http.url(u"/held.pj4.xml"_s).toString().toStdString()}, {"wait_s", 0}}));
  ASSERT_FALSE(pending_error) << pending;
  const json job = json::parse(pending, nullptr, false).value("job_id", json());
  ASSERT_TRUE(job.is_number_integer()) << pending;
  const auto [busy, busy_error] = result(call("load_layout", {{"xml", before}}));
  EXPECT_TRUE(busy_error);
  EXPECT_NE(busy.find("busy"), std::string::npos) << busy;

  const auto [killed, killed_error] = result(call("job_kill", {{"job_id", job}}));
  EXPECT_EQ(json::parse(killed, nullptr, false).value("state", ""), "killed") << killed;
  http.release();
  static_cast<void>(pumpUntil([] { return false; }, 300));
  EXPECT_TRUE(boxTexts().isEmpty()) << "the killed download asked the user anyway";
  EXPECT_EQ(layoutText(), before);
  bool replaced_again = false;
  EXPECT_FALSE(result(call("load_layout", {{"xml", before}}, clicker(u"Replace"_s, replaced_again))).second)
      << "the killed load still holds the next one off";
  EXPECT_TRUE(replaced_again);
}

// list_created names the agent's script series too, and remove_derived_series removes one by that id.
TEST_F(McpServerTest, ListCreatedAndRemoveDerivedSeriesReachScriptSeries) {
  ASSERT_NE(loadMock(), 0);
  ASSERT_FALSE(addDoubled("doubled").second);
  const auto [created, created_error] = result(call("list_created", json::object()));
  ASSERT_FALSE(created_error) << created;
  const json ids = json::parse(created)["created"];
  ASSERT_NE(std::find(ids.begin(), ids.end(), "doubled"), ids.end()) << created;
  const auto [removed, removed_error] = result(call("remove_derived_series", {{"name", "doubled"}}));
  EXPECT_FALSE(removed_error) << removed;
  const json after = json::parse(result(call("list_created", json::object())).first)["created"];
  EXPECT_EQ(std::find(after.begin(), after.end(), "doubled"), after.end()) << after.dump();
}

// about's query keeps the catalog entries and plugin rows that mention it, in any case.
TEST_F(McpServerTest, AboutQueryKeepsTheEntriesThatMentionIt) {
  const auto [all, all_error] = result(call("about", json::object()));
  ASSERT_FALSE(all_error) << all;
  const json everything = json::parse(all);
  ASSERT_FALSE(everything["core"].empty()) << all;
  const json none = json::parse(result(call("about", {{"query", "no-such-feature-xyz"}})).first);
  for (const char* list : {"core", "limitations", "loaded", "installed_not_loaded", "available"}) {
    EXPECT_TRUE(none[list].empty()) << list << ": " << none[list].dump();
  }
  const json some = json::parse(result(call("about", {{"query", "CSV"}})).first);
  ASSERT_FALSE(some["core"].empty()) << "no core entry mentions csv";
  EXPECT_LT(some["core"].size(), everything["core"].size());
  for (const json& entry : some["core"]) {
    EXPECT_NE(QString::fromStdString(entry.dump()).toLower().indexOf(u"csv"_s), -1) << entry.dump();
  }
  // The text of an entry, not the names of its fields: every entry has an entry_point.
  const json keys = json::parse(result(call("about", {{"query", "entry_point"}})).first);
  EXPECT_TRUE(keys["core"].empty()) << keys["core"].dump();
}

// An agent's removal never takes the user's work with it: with a series of the user's built on each of the agent's,
// both remove tools refuse, naming it and its owner, and remove nothing.
TEST_F(McpServerTest, AnAgentsRemovalRefusesToTakeTheUsersSeriesWithIt) {
  ASSERT_NE(loadMock(), 0);
  const auto [script_added, script_add_error] = addDoubled("doubled");
  ASSERT_FALSE(script_add_error) << script_added;
  const auto [derived_added, derived_add_error] = result(call(
      "create_derived_series",
      {{"name", "tripled"}, {"inputs", {"mock/file_data/value"}}, {"expression", "value * 3"}}));
  ASSERT_FALSE(derived_add_error) << derived_added;
  const json script_topics = json::parse(script_added, nullptr, false).value("topics", json::object());
  ASSERT_FALSE(script_topics.empty() || script_topics.begin()->empty()) << script_added;
  const std::map<std::string, std::string> agent_series = {
      {"doubled", script_topics.begin().key() + "/" + script_topics.begin()->front().get<std::string>()},
      {"tripled", json::parse(derived_added, nullptr, false).value("series", "")}};
  PJ::DataProcessorService& processors = window_->appSession().sessionManager().dataProcessorService();
  for (const auto& [name, path] : agent_series) {
    const std::string id = "on_" + name;
    const std::string script = "-- pj-script: luau\nreturn { id=\"" + id +
                               "\", name=\"Negate\", output=\"same\", create = function(p) return { calculate = "
                               "function(t, v) return -v end } end }\n";
    const auto users = processors.upsertTransform("user-editor", id, {path}, {id}, script, "{}");
    ASSERT_TRUE(users.has_value()) << path << ": " << users.error();
  }

  for (const auto& [tool, name] :
       {std::pair{"remove_script_series", "doubled"}, std::pair{"remove_derived_series", "tripled"}}) {
    const auto [text, error] = result(call(tool, {{"name", name}}));
    EXPECT_TRUE(error) << tool;
    EXPECT_NE(text.find("'on_" + std::string(name) + "'"), std::string::npos) << text;
    EXPECT_NE(text.find("user-editor"), std::string::npos) << text;
  }
  EXPECT_EQ(processors.transformRecipes().size(), 4U);
}

TEST_F(McpServerTest, TheSeventeenthConnectionIsClosed) {
  std::vector<std::unique_ptr<QTcpSocket>> held;
  for (int i = 0; i < PJ::mcp::kMaxOpenSockets; ++i) {
    auto socket = std::make_unique<QTcpSocket>();
    socket->connectToHost(QHostAddress::LocalHost, port_);
    ASSERT_TRUE(pumpUntil([&] { return socket->state() == QAbstractSocket::ConnectedState; }));
    held.push_back(std::move(socket));
  }
  // Incomplete requests hold their slots; the one past the cap is dropped at once (possibly before
  // this side ever sees it connected).
  held.push_back(std::make_unique<QTcpSocket>());
  held.back()->connectToHost(QHostAddress::LocalHost, port_);
  EXPECT_TRUE(pumpUntil([&] { return held.back()->state() == QAbstractSocket::UnconnectedState; }));
  for (std::size_t i = 0; i + 1 < held.size(); ++i) {
    EXPECT_EQ(held[i]->state(), QAbstractSocket::ConnectedState) << i;
  }
}

TEST_F(McpServerTest, ClosingPublicAccessWithAnEvaluationInFlightDropsIt) {
  ASSERT_NE(loadMock(), 0);
  // An evaluation at an instant is deferred: its result is polled while the host computes it.
  const std::unique_ptr<QTcpSocket> socket = post(
      "evaluate",
      {{"inputs", {"mock/file_data/value"}}, {"at_s", 0.0}, {"body", "return { y = 1 }"}, {"outputs", {"y:number"}}});
  ASSERT_TRUE(pumpUntil([&] { return socket->bytesToWrite() == 0; }));
  // Under one resume tick (50 ms): the host computes on its pool, so the reply is still held.
  static_cast<void>(pumpUntil([] { return false; }, 20));
  EXPECT_FALSE(socket->readAll().contains("HTTP/1.1")) << "evaluate answered at once: nothing was deferred";
  window_->closeMcpPublicAccess();
  EXPECT_EQ(PJ::McpTestPeer::deferred(*server()), 0U);
  EXPECT_EQ(exchange(*socket).responses, 0);  // the connection closes with no reply
  EXPECT_EQ(callAs(token_, "get_status", json::object()).status, 401);
}

/// The JSON a tool result's text holds.
json parsedText(const std::pair<std::string, bool>& text) {
  return json::parse(text.first, nullptr, false);
}

/// The JSON in the text of `reply`, a tool result as a Reply gets it.
json textOf(const json& reply) {
  return json::parse(reply["content"][0].value("text", ""), nullptr, false);
}

/// An object evaluation at an instant: deferred for a tick or two, then answered.
json instantEvaluation() {
  return {{"inputs", {"mock/file_data/value"}}, {"at_s", 0.0}, {"body", "return { y = 1 }"}, {"outputs", {"y:number"}}};
}

/// A continuation that never finishes; `alive`, when given, dies with its last copy, and `resumes`
/// counts how often it ran.
struct Endless {
  std::shared_ptr<int> alive = {};
  int* resumes = nullptr;
  PJ::agent_tools::ToolResult operator()(PJ::agent_tools::ToolContext&) const {
    if (resumes != nullptr) {
      ++*resumes;
    }
    return PJ::agent_tools::ToolResult::deferred(*this);
  }
};

/// Calls made without HTTP as the public client "test" (owner agent-test, as the HTTP helpers'
/// default client), so a case can hold a call open and act around it.
class McpJobTest : public McpServerTest {
 protected:
  /// A call of `client_` to agent tool `tool` whose result is `resume`, made with `args` (its wait_s);
  /// replies land in replies_.
  void startCall(
      std::function<PJ::agent_tools::ToolResult(PJ::agent_tools::ToolContext&)> resume, const json& args,
      const json& request_id = {}, const std::string& tool = "evaluate", bool declares_tasks = false) {
    PJ::McpTestPeer::defer(
        *server(), QByteArray::fromStdString(token_), client_.get(), std::move(resume),
        [this](json reply) { replies_.push_back(std::move(reply)); }, args, request_id, tool, declares_tasks);
  }

  /// A call of `client_` standing for an import: `kills` counts its stop requests, and it ends only
  /// through McpTestPeer::endJob. Returns its job.
  quint64 startImport(const json& args, int& kills) {
    return PJ::McpTestPeer::openAppJob(
        *server(), QByteArray::fromStdString(token_), client_.get(), args,
        [this](json reply) { replies_.push_back(std::move(reply)); }, [&kills](bool) { ++kills; });
  }

  /// A call of `client_` that never ends.
  void startEndless(const json& args, const json& request_id = {}, std::shared_ptr<int> alive = {}) {
    startCall(Endless{std::move(alive)}, args, request_id);
  }

  /// Starts an endless call that goes to the background at once; returns its job id.
  json startBackgroundJob(std::shared_ptr<int> alive = {}) {
    const std::size_t before = replies_.size();
    startEndless({{"wait_s", 0}}, {}, std::move(alive));
    PJ::McpTestPeer::resumeDeferred(*server());
    EXPECT_EQ(replies_.size(), before + 1) << "the call did not get its job id";
    return replies_.size() > before ? textOf(replies_.back()).value("job_id", json()) : json();
  }

  std::unique_ptr<QTcpSocket> client_ = std::make_unique<QTcpSocket>();  // the caller's live connection
  std::vector<json> replies_;
};

TEST_F(McpServerTest, TheJobCapableToolsTakeWaitSAndEveryClientGetsTheJobTools) {
  const Answer listed = rpcAs(token_, {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}}, "test");
  std::map<std::string, json> tools;
  for (const json& tool : listed.body["result"]["tools"]) {
    tools[tool.value("name", "")] = tool;
  }
  for (const char* name : {"evaluate", "create_derived_object", "open_file", "reload_file"}) {
    EXPECT_TRUE(tools[name]["inputSchema"]["properties"].contains("wait_s")) << name;
  }
  EXPECT_FALSE(tools["read_series"]["inputSchema"]["properties"].contains("wait_s"));
  EXPECT_TRUE(tools["jobs_list"]["annotations"].value("readOnlyHint", false));
  EXPECT_TRUE(tools["job_wait"]["annotations"].value("readOnlyHint", false));
  EXPECT_FALSE(tools["job_kill"]["annotations"].value("readOnlyHint", true)) << "a kill changes state";
  // Every tool the server lists carries a title and the four hints.
  for (const auto& [name, tool] : tools) {
    EXPECT_FALSE(tool.value("title", "").empty()) << name;
    for (const char* hint : {"readOnlyHint", "destructiveHint", "idempotentHint", "openWorldHint"}) {
      EXPECT_TRUE(tool["annotations"].contains(hint)) << name << " " << hint;
    }
  }
  EXPECT_TRUE(tools["start_stream"]["annotations"].value("openWorldHint", false));
  EXPECT_TRUE(tools["unload_file"]["annotations"].value("destructiveHint", false));
  EXPECT_FALSE(tools["open_file"]["annotations"].value("destructiveHint", true));
  EXPECT_TRUE(tools["screenshot"]["annotations"].value("readOnlyHint", false));
  EXPECT_FALSE(tools.contains("report_status")) << "get_status covers it on the full tool set";
  // add_filter's filters are the session's catalogue, not a copy that could drift.
  std::vector<std::string> catalogue;
  for (const auto& [id, name] : window_->appSession().sessionManager().dataProcessorService().availableFilters()) {
    catalogue.push_back(id);
  }
  ASSERT_FALSE(catalogue.empty());
  EXPECT_EQ(tools["add_filter"]["inputSchema"]["properties"]["filter"]["enum"], json(catalogue));
}

TEST_F(McpJobTest, ACallThatEndsWithinItsWaitRepliesAsBefore) {
  ASSERT_NE(loadMock(), 0);
  const auto [text, error] = result(call("evaluate", instantEvaluation()));
  ASSERT_FALSE(error) << text;
  EXPECT_EQ(text.find("job_id"), std::string::npos) << text;
  EXPECT_EQ(PJ::McpTestPeer::jobs(*server()), 0U) << "a call that ended in the foreground left a job";
}

TEST_F(McpJobTest, ACallPastItsWaitBecomesAJobThatJobWaitAndJobKillReach) {
  const json id = startBackgroundJob();
  ASSERT_TRUE(id.is_number_integer());
  EXPECT_EQ(textOf(replies_[0]).value("state", ""), "running");

  const json listed = parsedText(result(call("jobs_list", json::object())));
  ASSERT_EQ(listed.size(), 1U) << listed.dump();
  EXPECT_EQ(listed[0]["job_id"], id);
  EXPECT_EQ(listed[0].value("tool", ""), "evaluate");
  EXPECT_EQ(parsedText(result(call("job_wait", {{"job_id", id}, {"timeout_s", 0}}))).value("state", ""), "running");
  // A wait that times out says the job still runs, without ending it.
  EXPECT_EQ(parsedText(result(call("job_wait", {{"job_id", id}, {"timeout_s", 0.1}}))).value("state", ""), "running");

  const auto killed = result(call("job_kill", {{"job_id", id}}));
  EXPECT_FALSE(killed.second) << killed.first;
  EXPECT_EQ(parsedText(killed).value("state", ""), "killed") << killed.first;
  // The result stays readable, again and again, until it expires.
  for (int i = 0; i < 2; ++i) {
    const auto [text, error] = result(call("job_wait", {{"job_id", id}}));
    EXPECT_TRUE(error);
    EXPECT_NE(text.find("killed"), std::string::npos) << text;
  }
  EXPECT_EQ(parsedText(result(call("job_kill", {{"job_id", id}}))).value("state", ""), "killed") << "a repeated kill";
  EXPECT_EQ(replies_.size(), 1U) << "the call that got its job id was answered again";
  PJ::McpTestPeer::ageEndedJobs(*server(), std::chrono::minutes(11));
  const auto [expired, expired_error] = result(call("job_wait", {{"job_id", id}}));
  EXPECT_TRUE(expired_error);
  EXPECT_NE(expired.find("no such job"), std::string::npos) << expired;
}

TEST_F(McpJobTest, WronglyTypedJobArgumentsAreToolErrorsThatStopNothing) {
  const json id = startBackgroundJob();
  ASSERT_TRUE(id.is_number_integer());
  for (const json& args : {json{{"job_id", id}, {"keep_partial", "yes"}}, json{{"job_id", "one"}}, json::object()}) {
    const auto [text, error] = result(call("job_kill", args));
    EXPECT_TRUE(error) << args.dump() << ": " << text;
  }
  EXPECT_TRUE(result(call("job_wait", {{"job_id", "one"}})).second);
  // A timeout that is no number falls back to the default wait; the job is untouched either way.
  const std::unique_ptr<QTcpSocket> waiting = post("job_wait", {{"job_id", id}, {"timeout_s", "soon"}});
  static_cast<void>(pumpUntil([] { return false; }, 150));
  EXPECT_FALSE(waiting->readAll().contains("HTTP/1.1"));
  EXPECT_EQ(parsedText(result(call("jobs_list", json::object())))[0].value("state", ""), "running");
}

TEST_F(McpJobTest, AJobWaitGetsTheResultWhenTheJobEnds) {
  bool may_finish = false;
  struct Pending {
    const bool* may_finish;
    PJ::agent_tools::ToolResult operator()(PJ::agent_tools::ToolContext&) const {
      return *may_finish ? PJ::agent_tools::ToolResult::success("finished")
                         : PJ::agent_tools::ToolResult::deferred(*this);
    }
  };
  startCall(Pending{&may_finish}, {{"wait_s", 0}});
  PJ::McpTestPeer::resumeDeferred(*server());
  ASSERT_EQ(replies_.size(), 1U);
  const json id = textOf(replies_[0])["job_id"];
  // The agent's client times out and drops the request: a background job does not care.
  client_.reset();
  const std::unique_ptr<QTcpSocket> waiting = post("job_wait", {{"job_id", id}, {"timeout_s", 30}});
  static_cast<void>(pumpUntil([] { return false; }, 150));
  EXPECT_FALSE(waiting->readAll().contains("HTTP/1.1")) << "job_wait answered while the job ran";
  may_finish = true;
  const auto [text, error] = result(exchange(*waiting));
  EXPECT_FALSE(error) << text;
  EXPECT_EQ(text, "finished");
  EXPECT_EQ(result(call("job_wait", {{"job_id", id}})).first, "finished") << "the result is repeatable";
  EXPECT_EQ(replies_.size(), 1U) << "the call's reply was sent twice";
}

TEST_F(McpJobTest, AnotherOwnersJobReadsAsNoSuchJob) {
  const json id = startBackgroundJob();
  ASSERT_TRUE(id.is_number_integer());
  for (const char* tool : {"job_wait", "job_kill"}) {
    const auto [text, error] = result(callAs(token_, tool, {{"job_id", id}}, "other"));
    EXPECT_TRUE(error) << tool;
    EXPECT_NE(text.find("no such job"), std::string::npos) << text;
  }
  EXPECT_EQ(parsedText(result(callAs(token_, "jobs_list", json::object(), "other"))), json::array());
  const json mine = parsedText(result(call("jobs_list", json::object())));
  ASSERT_EQ(mine.size(), 1U);
  EXPECT_EQ(mine[0].value("state", ""), "running") << "the other owner stopped it";
}

TEST_F(McpJobTest, KillingAJobReleasesItsContinuationAtOnce) {
  bool released = false;
  const json id = startBackgroundJob(lifetimeToken([&released] { released = true; }));
  ASSERT_TRUE(id.is_number_integer());
  EXPECT_FALSE(released);
  PJ::McpTestPeer::callTool(
      *server(), QByteArray::fromStdString(token_), client_.get(), "job_kill", {{"job_id", id}},
      [this](json reply) { replies_.push_back(std::move(reply)); });
  EXPECT_TRUE(released) << "the kill kept the continuation (and its evaluation) alive";
  ASSERT_EQ(replies_.size(), 2U) << "job_kill answers once the stop took effect";
  EXPECT_EQ(textOf(replies_[1]).value("state", ""), "killed") << replies_[1].dump();
}

TEST_F(McpJobTest, AForegroundCallDiesWithItsConnection) {
  bool released = false;
  startEndless({{"wait_s", 60}}, {}, lifetimeToken([&released] { released = true; }));
  PJ::McpTestPeer::resumeDeferred(*server());
  ASSERT_EQ(PJ::McpTestPeer::deferred(*server()), 1U);
  client_.reset();
  PJ::McpTestPeer::resumeDeferred(*server());
  EXPECT_TRUE(released);
  EXPECT_EQ(PJ::McpTestPeer::jobs(*server()), 0U);
  EXPECT_TRUE(replies_.empty());
}

TEST_F(McpJobTest, AHangUpAnswersAnotherSessionWaitingOnTheJob) {
  startEndless({{"wait_s", 60}});
  // A second session of the same client learns the id and waits on it; then the first hangs up.
  const json id = parsedText(result(call("jobs_list", json::object())))[0]["job_id"];
  const std::unique_ptr<QTcpSocket> waiting = post("job_wait", {{"job_id", id}, {"timeout_s", 30}});
  static_cast<void>(pumpUntil([] { return false; }, 150));
  ASSERT_FALSE(waiting->readAll().contains("HTTP/1.1"));
  client_.reset();
  const auto [text, error] = result(exchange(*waiting));
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("killed"), std::string::npos) << text;
  EXPECT_EQ(parsedText(result(call("jobs_list", json::object())))[0].value("state", ""), "killed");
  EXPECT_TRUE(replies_.empty());
}

TEST_F(McpJobTest, AnOwnerRunsAtMostEightJobs) {
  ASSERT_NE(loadMock(), 0);
  for (int i = 0; i < 8; ++i) {
    startEndless({{"wait_s", 0}});
  }
  EXPECT_FALSE(result(call("get_status", json::object())).second) << "a call that is no job still runs";
  const json evaluate = instantEvaluation();
  const auto [text, error] = result(call("evaluate", evaluate));
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("jobs_list"), std::string::npos) << text;
  EXPECT_EQ(PJ::McpTestPeer::jobs(*server()), 8U);
  const auto [refused, refused_error] =
      result(call("open_file", {{"path", pj_app_test::makeMockFile(data_, "b.mock").toStdString()}}));
  EXPECT_TRUE(refused_error) << refused;
  // Another client of the same server has its own allowance.
  const auto [other, other_error] = result(callAs(token_, "evaluate", evaluate, "other"));
  EXPECT_FALSE(other_error) << other;
}

TEST_F(McpJobTest, OnlyTheLatestEndedJobsOfAnOwnerAreKept) {
  std::vector<json> ids;
  for (int i = 0; i < 34; ++i) {
    ids.push_back(startBackgroundJob());
    ASSERT_FALSE(result(call("job_kill", {{"job_id", ids.back()}})).second);
  }
  EXPECT_EQ(PJ::McpTestPeer::jobs(*server()), 32U);
  EXPECT_TRUE(result(call("job_wait", {{"job_id", ids.front()}})).second) << "the oldest result was kept";
  EXPECT_NE(result(call("job_wait", {{"job_id", ids.back()}})).first.find("killed"), std::string::npos);
}

TEST_F(McpJobTest, TheResultsKeptAreTheLatestToEnd) {
  const json first = startBackgroundJob();  // started first, ended last
  for (int i = 0; i < 32; ++i) {
    ASSERT_FALSE(result(call("job_kill", {{"job_id", startBackgroundJob()}})).second);
  }
  ASSERT_FALSE(result(call("job_kill", {{"job_id", first}})).second);
  EXPECT_NE(result(call("job_wait", {{"job_id", first}})).first.find("killed"), std::string::npos)
      << "the job that just ended lost its result to older ones";
}

TEST_F(McpJobTest, AStopThatCameTooLateLeavesTheJobCompleted) {
  int kills = 0;
  const quint64 job = startImport({{"wait_s", 0}}, kills);
  PJ::McpTestPeer::resumeDeferred(*server());
  ASSERT_EQ(replies_.size(), 1U);
  // The import had already finished when the stop arrived: its terminal is on its way.
  const std::unique_ptr<QTcpSocket> killing = post("job_kill", {{"job_id", job}, {"keep_partial", false}});
  ASSERT_TRUE(pumpUntil([&] { return kills == 1; }));
  EXPECT_TRUE(parsedText(result(call("jobs_list", json::object())))[0].value("stopping", false));
  PJ::McpTestPeer::endJob(*server(), job, PJ::mcp::textResult("loaded"));
  EXPECT_EQ(parsedText(result(exchange(*killing))).value("state", ""), "completed");
  const auto [text, error] = result(call("job_wait", {{"job_id", job}}));
  EXPECT_FALSE(error);
  EXPECT_EQ(text, "loaded");
  // A second terminal (the load's own, after a stop already ended the job) changes nothing.
  PJ::McpTestPeer::endJob(*server(), job, PJ::mcp::textResult("again", true));
  EXPECT_EQ(result(call("job_wait", {{"job_id", job}})).first, "loaded");
  EXPECT_EQ(kills, 1);
}

TEST_F(McpJobTest, AnImportWhoseCallHungUpKeepsItsResult) {
  int kills = 0;
  // Before and after the tick that notices the hang-up: the client finds the outcome either way.
  for (const bool ticked : {false, true}) {
    client_ = std::make_unique<QTcpSocket>();
    const quint64 job = startImport({{"wait_s", 60}}, kills);
    client_.reset();
    if (ticked) {
      PJ::McpTestPeer::resumeDeferred(*server());
    }
    PJ::McpTestPeer::endJob(*server(), job, PJ::mcp::textResult("loaded"));
    EXPECT_EQ(result(call("job_wait", {{"job_id", job}})).first, "loaded") << ticked;
  }
  EXPECT_EQ(kills, 0) << "an import was stopped because its client left";
  EXPECT_TRUE(replies_.empty());
}

TEST_F(McpJobTest, AForegroundJobSeenInJobsListKeepsItsResult) {
  int kills = 0;
  const quint64 job = startImport({{"wait_s", 60}}, kills);
  // Another session of the same client learns the id while the call still waits.
  ASSERT_EQ(parsedText(result(call("jobs_list", json::object())))[0].value("job_id", 0U), job);
  PJ::McpTestPeer::endJob(*server(), job, PJ::mcp::textResult("loaded"));
  ASSERT_EQ(replies_.size(), 1U) << "the waiting call was not answered";
  EXPECT_EQ(replies_[0]["content"][0].value("text", ""), "loaded");
  EXPECT_EQ(result(call("job_wait", {{"job_id", job}})).first, "loaded");
}

TEST_F(McpJobTest, AMutatingJobWaitsWhileTheUserHasADialogOpen) {
  int resumes = 0;
  startCall(Endless{.alive = {}, .resumes = &resumes}, {{"wait_s", 0}}, {}, "create_derived_object");
  ASSERT_TRUE(pumpUntil([&] { return resumes >= 2; }));
  std::optional<json> listed;
  int resumes_under_dialog = -1;
  QTimer probe;
  QObject::connect(&probe, &QTimer::timeout, [&] {
    const std::vector<PJ::MessageBox*> boxes = visible<PJ::MessageBox>();
    if (listed.has_value() || boxes.empty()) {
      return;
    }
    const int before = resumes;
    static_cast<void>(pumpUntil([] { return false; }, 200));  // a few resume ticks
    resumes_under_dialog = resumes - before;
    listed = parsedText(result(call("jobs_list", json::object())));
    boxes.front()->reject();
  });
  probe.start(50);
  openUsersDialog();
  ASSERT_TRUE(pumpUntil([&] { return listed.has_value() && visible<PJ::MessageBox>().empty(); }));
  EXPECT_EQ(resumes_under_dialog, 0) << "a mutating continuation ran under the user's dialog";
  EXPECT_EQ((*listed)[0].value("state", ""), "waiting_for_user") << listed->dump();
  const int after = resumes;
  ASSERT_TRUE(pumpUntil([&] { return resumes > after; })) << "the job did not carry on once the dialog closed";
  EXPECT_EQ(parsedText(result(call("jobs_list", json::object())))[0].value("state", ""), "running");
}

TEST_F(McpJobTest, TheUserSeesRunningJobsAndStopsOne) {
  PJ::WidgetTuner tuner;  // the app's, which names a control without text after its tooltip
  qApp->installEventFilter(&tuner);
  bool released = false;
  const json id = startBackgroundJob(lifetimeToken([&released] { released = true; }));
  ASSERT_TRUE(id.is_number_integer());
  // The status bar says something runs, even though no client has called for a while.
  auto* indicator = window_->findChild<QToolButton*>(u"mcpAgentButton"_s);
  ASSERT_NE(indicator, nullptr);
  EXPECT_TRUE(indicator->isVisibleTo(window_.get()));
  EXPECT_NE(indicator->text().indexOf(u"1 running"_s), -1) << indicator->text().toStdString();
  EXPECT_EQ(QAccessible::queryAccessibleInterface(indicator)->text(QAccessible::Name), indicator->text());

  indicator->click();
  const std::vector<PJ::McpJobsDialog*> dialogs = visible<PJ::McpJobsDialog>();
  ASSERT_EQ(dialogs.size(), 1U);
  EXPECT_EQ(QApplication::activeModalWidget(), nullptr) << "the user's view must not hold the agents up";
  auto* stop = dialogs.front()->findChild<QPushButton*>(u"stopJob%1"_s.arg(id.get<quint64>()));
  ASSERT_NE(stop, nullptr);
  stop->click();
  EXPECT_TRUE(released) << "Stop left the job's work running";
  EXPECT_NE(result(call("job_wait", {{"job_id", id}})).first.find("killed"), std::string::npos);
  // The row is gone from view (its widgets are deleted when the event loop next runs).
  const QList<QPushButton*> buttons = dialogs.front()->findChildren<QPushButton*>(QRegularExpression(u"^stopJob"_s));
  EXPECT_TRUE(std::none_of(buttons.begin(), buttons.end(), [&](const QPushButton* button) {
    return button->isVisibleTo(dialogs.front());
  }));
  EXPECT_EQ(indicator->text().indexOf(u"running"_s), -1) << indicator->text().toStdString();
}

/// A request's params declaring the MCP Tasks extension, as a 2026-07-28 client sends them.
json declaringTasks(json params = json::object()) {
  params["_meta"]["io.modelcontextprotocol/clientCapabilities"]["extensions"][PJ::mcp::kTasksExtension] =
      json::object();
  return params;
}

TEST_F(McpJobTest, AClientThatDeclaresTasksGetsATaskHandleAndReachesItsJobThroughTasksMethods) {
  bool may_finish = false;
  struct Pending {
    const bool* may_finish;
    PJ::agent_tools::ToolResult operator()(PJ::agent_tools::ToolContext&) const {
      // A tool error, which the extension reports as a completed task.
      return *may_finish ? PJ::agent_tools::ToolResult::failure("the tool says no")
                         : PJ::agent_tools::ToolResult::deferred(*this);
    }
  };
  startCall(Pending{&may_finish}, {{"wait_s", 0}}, {}, "evaluate", /*declares_tasks=*/true);
  PJ::McpTestPeer::resumeDeferred(*server());
  ASSERT_EQ(replies_.size(), 1U);
  const json handle = replies_[0];
  EXPECT_EQ(handle.value("resultType", ""), "task") << handle.dump();
  EXPECT_EQ(handle.value("status", ""), "working");
  EXPECT_FALSE(handle.contains("content")) << "a task handle is not a tool result";
  const std::string task_id = handle.value("taskId", "");
  EXPECT_EQ(task_id.size(), 64U) << "a task id must not be guessable";
  EXPECT_TRUE(handle["ttlMs"].is_null());
  EXPECT_FALSE(handle.value("createdAt", "").empty());

  const auto rpc = [&](const char* method, const json& params, const std::string& client = "test") {
    return rpcAs(token_, {{"jsonrpc", "2.0"}, {"id", 5}, {"method", method}, {"params", params}}, client).body;
  };
  const json get = declaringTasks({{"taskId", task_id}});
  EXPECT_EQ(rpc("tasks/get", get)["result"].value("status", ""), "working");
  EXPECT_EQ(rpc("tasks/get", get)["result"].value("resultType", ""), "complete");
  // Without the capability, and for anyone else's client, there is no such method or task.
  const json undeclared = rpc("tasks/get", {{"taskId", task_id}});
  EXPECT_EQ(undeclared["error"].value("code", 0), PJ::mcp::kMissingClientCapability) << undeclared.dump();
  EXPECT_TRUE(undeclared["error"]["data"]["requiredCapabilities"]["extensions"].contains(PJ::mcp::kTasksExtension));
  EXPECT_EQ(rpc("tasks/get", get, "other")["error"].value("code", 0), -32602);
  EXPECT_EQ(rpc("tasks/get", declaringTasks({{"taskId", "nope"}}))["error"].value("code", 0), -32602);
  EXPECT_EQ(
      rpc("tasks/update", declaringTasks({{"taskId", task_id}, {"inputResponses", json::object()}}))["result"],
      json({{"resultType", "complete"}}));
  // The job tools see the same job.
  EXPECT_EQ(parsedText(result(call("jobs_list", json::object()))).size(), 1U);

  may_finish = true;
  PJ::McpTestPeer::resumeDeferred(*server());
  const json done = rpc("tasks/get", get)["result"];
  EXPECT_EQ(done.value("status", ""), "completed") << done.dump();
  EXPECT_TRUE(done["result"].value("isError", false)) << done.dump();
  EXPECT_EQ(done["result"]["content"][0].value("text", ""), "the tool says no");
  EXPECT_TRUE(done["ttlMs"].is_number_integer()) << done.dump();
  EXPECT_EQ(replies_.size(), 1U) << "the call that got its task handle was answered again";
}

TEST_F(McpJobTest, TasksCancelStopsTheJobAndAClientThatDoesNotDeclareTasksGetsTheJobText) {
  bool released = false;
  startCall(
      Endless{lifetimeToken([&released] { released = true; })}, {{"wait_s", 0}}, {}, "evaluate",
      /*declares_tasks=*/true);
  startEndless({{"wait_s", 0}});  // the same client without the capability on this call
  PJ::McpTestPeer::resumeDeferred(*server());
  ASSERT_EQ(replies_.size(), 2U);
  ASSERT_EQ(replies_[0].value("resultType", ""), "task");
  EXPECT_TRUE(textOf(replies_[1]).contains("job_id")) << "a task handle went to a client that did not ask for one";

  const json cancel = declaringTasks({{"taskId", replies_[0].value("taskId", "")}});
  const json ack =
      rpcAs(token_, {{"jsonrpc", "2.0"}, {"id", 6}, {"method", "tasks/cancel"}, {"params", cancel}}, "test").body;
  EXPECT_EQ(ack["result"], json({{"resultType", "complete"}})) << ack.dump();
  EXPECT_TRUE(released) << "tasks/cancel left the work running";
  const json after =
      rpcAs(token_, {{"jsonrpc", "2.0"}, {"id", 7}, {"method", "tasks/get"}, {"params", cancel}}, "test").body;
  EXPECT_EQ(after["result"].value("status", ""), "cancelled") << after.dump();
  EXPECT_FALSE(after["result"].contains("result"));
}

TEST_F(McpJobTest, ATaskIsNotEvictedByLaterJobsBeforeItsPromisedExpiry) {
  startCall(Endless{}, {{"wait_s", 0}}, {}, "evaluate", /*declares_tasks=*/true);
  PJ::McpTestPeer::resumeDeferred(*server());
  ASSERT_EQ(replies_.size(), 1U);
  const json task = declaringTasks({{"taskId", replies_[0].value("taskId", "")}});
  const auto get = [&] {
    return rpcAs(token_, {{"jsonrpc", "2.0"}, {"id", 5}, {"method", "tasks/get"}, {"params", task}}, "test").body;
  };
  ASSERT_TRUE(rpcAs(token_, {{"jsonrpc", "2.0"}, {"id", 6}, {"method", "tasks/cancel"}, {"params", task}}, "test")
                  .body.contains("result"));
  ASSERT_TRUE(get()["result"]["ttlMs"].is_number_integer());
  // More ended jobs than the plain results a client keeps.
  for (int i = 0; i < 34; ++i) {
    ASSERT_FALSE(result(call("job_kill", {{"job_id", startBackgroundJob()}})).second);
  }
  EXPECT_EQ(get()["result"].value("status", ""), "cancelled") << "the task went before the expiry it advertised";
  PJ::McpTestPeer::ageEndedJobs(*server(), std::chrono::minutes(11));
  EXPECT_EQ(get()["error"].value("code", 0), -32602);
}

TEST_F(McpJobTest, ClosingPublicAccessKillsABackgroundJob) {
  bool released = false;
  const json id = startBackgroundJob(lifetimeToken([&released] { released = true; }));
  ASSERT_TRUE(id.is_number_integer());
  ASSERT_EQ(PJ::McpTestPeer::deferred(*server()), 1U) << "the job did not survive its call";
  window_->closeMcpPublicAccess();
  EXPECT_TRUE(released);
  EXPECT_EQ(PJ::McpTestPeer::jobs(*server()), 0U);
}

TEST_F(McpJobTest, ACancelledNotificationStopsThatForegroundCall) {
  bool released = false;
  startEndless({{"wait_s", 60}}, "call-7", lifetimeToken([&released] { released = true; }));
  const json cancel = {
      {"jsonrpc", "2.0"}, {"method", "notifications/cancelled"}, {"params", {{"requestId", "call-7"}}}};
  // Another client's cancel of its own call with that id stops nothing of this one, nor does another id.
  EXPECT_EQ(rpcAs(token_, cancel, "other").status, 202);
  json other_id = cancel;
  other_id["params"]["requestId"] = 7;
  EXPECT_EQ(rpcAs(token_, other_id, "test").status, 202);
  EXPECT_FALSE(released);
  EXPECT_EQ(rpcAs(token_, cancel, "test").status, 202);
  EXPECT_TRUE(released);
  ASSERT_EQ(replies_.size(), 1U);
  EXPECT_TRUE(replies_[0].value("isError", false));
  EXPECT_NE(replies_[0].dump().find("killed"), std::string::npos) << replies_[0].dump();
  EXPECT_EQ(PJ::McpTestPeer::jobs(*server()), 0U);
}

// A direct client may name itself on its calls only: its cancel then carries no name to match.
TEST_F(McpJobTest, ACancelThatNamesNoClientStopsTheCallWithThatId) {
  bool released = false;
  startEndless({{"wait_s", 60}}, "call-9", lifetimeToken([&released] { released = true; }));
  const json cancel = {
      {"jsonrpc", "2.0"}, {"method", "notifications/cancelled"}, {"params", {{"requestId", "call-9"}}}};
  EXPECT_EQ(rpcAs(token_, cancel, "").status, 202);
  EXPECT_TRUE(released);
}

TEST_F(McpJobTest, ACancelNamingTwoCallsOrABackgroundJobStopsNothing) {
  startEndless({{"wait_s", 60}}, 7);
  startEndless({{"wait_s", 60}}, 7);
  startEndless({{"wait_s", 0}}, 8);
  PJ::McpTestPeer::resumeDeferred(*server());  // the third call goes to the background
  for (const int id : {7, 8}) {
    EXPECT_EQ(
        rpcAs(
            token_, {{"jsonrpc", "2.0"}, {"method", "notifications/cancelled"}, {"params", {{"requestId", id}}}},
            "test")
            .status,
        202);
  }
  EXPECT_EQ(PJ::McpTestPeer::deferred(*server()), 3U);
}

TEST_F(McpJobTest, UnderTheUsersDialogTheJobToolsRun) {
  const json id = startBackgroundJob();
  ASSERT_TRUE(id.is_number_integer());
  std::optional<Answer> listed;
  std::optional<Answer> killed;
  std::optional<Answer> change;
  bool busy = false;
  QTimer probe;
  QObject::connect(&probe, &QTimer::timeout, [&] {
    const std::vector<PJ::MessageBox*> boxes = visible<PJ::MessageBox>();
    if (busy || boxes.empty()) {
      return;
    }
    busy = true;
    change = call("remove_markers", json::object());
    listed = call("jobs_list", json::object());
    killed = call("job_kill", {{"job_id", id}});
    boxes.front()->reject();
  });
  probe.start(50);
  openUsersDialog();
  ASSERT_TRUE(pumpUntil([&] { return killed.has_value() && visible<PJ::MessageBox>().empty(); }));
  EXPECT_NE(result(*change).first.find("'Hold on' open"), std::string::npos) << "the dialog gated nothing";
  EXPECT_EQ(parsedText(result(*listed)).size(), 1U) << result(*listed).first;
  EXPECT_EQ(parsedText(result(*killed)).value("state", ""), "killed") << result(*killed).first;
}

/// Streams and the dialogs an agent's call opens, as jobs over real HTTP.
class McpStreamAndDialogJobTest : public McpServerTest {
 protected:
  /// Starts the mock stream with no dialog; returns what start_stream answered.
  json startStream() {
    const auto [text, error] =
        result(call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}}}}));
    EXPECT_FALSE(error) << text;
    json started = json::parse(text, nullptr, false);
    // The dataset is listed with its first sample: a stream stopped before one leaves nothing to find.
    EXPECT_TRUE(pumpUntil([&] { return started.contains("dataset_id") && loaded(started["dataset_id"]); }));
    return started;
  }

  [[nodiscard]] bool streaming(const json& dataset) const {
    return !window_->streamingSources().layoutSourceId(dataset.get<PJ::DatasetId>()).isEmpty();
  }

  [[nodiscard]] bool loaded(const json& dataset) const {
    const auto datasets = window_->appSession().catalogModel().datasets();
    return std::any_of(datasets.begin(), datasets.end(), [&](const auto& entry) {
      return entry.first == dataset.get<PJ::DatasetId>();
    });
  }

  /// Runs while a call waits: once a dialog of type T is up, records how the caller's one job
  /// reads, then sends its kill. The dialog is never touched: only the kill may close it. The
  /// kill's answer is read later (killAnswer): the dialog's own modal loop, which this runs in,
  /// must unwind first.
  template <typename T>
  std::function<void()> killOnceShown() {
    return [this] {
      if (kill_ != nullptr || visible<T>().empty() || busy_) {
        return;
      }
      busy_ = true;
      const json jobs = json::parse(result(call("jobs_list", json::object())).first, nullptr, false);
      if (jobs.size() == 1) {
        state_under_dialog_ = jobs[0].value("state", "");
        kill_ = post("job_kill", {{"job_id", jobs[0]["job_id"]}});
      }
      busy_ = false;
    };
  }

  /// What the kill sent by killOnceShown answered.
  json killAnswer() const {
    return json::parse(result(exchange(*kill_)).first, nullptr, false);
  }

  std::unique_ptr<QTcpSocket> kill_;
  std::string state_under_dialog_;
  bool busy_ = false;
};

TEST_F(McpStreamAndDialogJobTest, AStreamIsAJobThatJobKillStops) {
  const json started = startStream();
  ASSERT_TRUE(started.value("dataset_id", 0) != 0 && started.contains("job_id")) << started.dump();
  ASSERT_TRUE(streaming(started["dataset_id"]));
  const json jobs = json::parse(result(call("jobs_list", json::object())).first, nullptr, false);
  ASSERT_EQ(jobs.size(), 1U) << jobs.dump();
  EXPECT_EQ(jobs[0].value("state", ""), "running");
  EXPECT_EQ(jobs[0]["progress"]["dataset_id"], started["dataset_id"]);

  const auto [killed, kill_error] = result(call("job_kill", {{"job_id", started["job_id"]}}));
  EXPECT_FALSE(kill_error) << killed;
  EXPECT_EQ(json::parse(killed, nullptr, false).value("state", ""), "killed") << killed;
  EXPECT_FALSE(streaming(started["dataset_id"]));
  EXPECT_TRUE(loaded(started["dataset_id"])) << "stopping the stream removed its data";
}

// A stream's configuration reaches the agent without its secrets; one passed back as the sentinel takes the value the
// user confirmed in the source's dialog only for that same configuration, and one with no confirmed value is refused
// before anything starts.
TEST_F(McpStreamAndDialogJobTest, AStreamConfigsSecretsAreRedactedAndTheSentinelKeepsTheConfirmedOne) {
  const QString key = u"PluginConfig/Mock Layout Stream"_s;
  QSettings().setValue(key, u"{\"topic\":\"live\",\"auth\":{\"bearer_token\":\"t0ken\"}}"_s);
  const auto [moved, moved_error] = result(call(
      "start_stream", {{"source", "Mock Layout Stream"},
                       {"config", {{"topic", "agent"}, {"auth", {{"bearer_token", "<redacted>"}}}}}}));
  EXPECT_TRUE(moved_error) << "the confirmed token went to a changed configuration: " << moved;
  EXPECT_NE(moved.find("changes /topic while keeping a saved secret"), std::string::npos) << moved;
  EXPECT_TRUE(window_->streamingSources().layoutSources().empty()) << "a refused call started a stream";

  const auto [text, error] = result(call(
      "start_stream",
      {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}, {"auth", {{"bearer_token", "<redacted>"}}}}}}));
  QSettings().remove(key);
  ASSERT_FALSE(error) << text;
  EXPECT_EQ(text.find("t0ken"), std::string::npos) << text;
  const json started = json::parse(text);
  EXPECT_EQ(started["config"]["auth"]["bearer_token"], PJ::mcp::kRedacted) << text;
  EXPECT_EQ(started["config"]["topic"], "live");
  const QString stream_id = window_->streamingSources().layoutSourceId(started["dataset_id"].get<PJ::DatasetId>());
  bool restored = false;
  for (const auto& live : window_->streamingSources().layoutSources()) {
    restored = restored || (live.id == stream_id && live.plugin_config_json.contains(u"t0ken"_s));
  }
  EXPECT_TRUE(restored) << "the stream did not get the confirmed token";
  const auto [status, status_error] = result(call("get_status", json::object()));
  ASSERT_FALSE(status_error) << status;
  EXPECT_EQ(status.find("t0ken"), std::string::npos) << status;
  EXPECT_NE(status.find("<redacted>"), std::string::npos) << status;

  const auto [refused, refused_error] =
      result(call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"password", PJ::mcp::kRedacted}}}}));
  EXPECT_TRUE(refused_error);
  EXPECT_NE(refused.find("/password"), std::string::npos) << refused;
  // The jobs list, which the user sees too, carries no secret the agent passed.
  const auto [listed, list_error] = result(
      call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "x"}, {"password", "plain"}}}}));
  ASSERT_FALSE(list_error) << listed;
  EXPECT_EQ(result(call("jobs_list", json::object())).first.find("plain"), std::string::npos);
}

TEST_F(McpStreamAndDialogJobTest, WaitForEndsWithASampleThatArrivesOnTheLiveStream) {
  // The mock stream keeps appending samples of value 5 to live/value.
  const auto [stream, stream_error] =
      result(call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}, {"value", 5}}}}));
  ASSERT_FALSE(stream_error) << stream;
  ASSERT_TRUE(pumpUntil([&] { return !result(call("describe_topic", {{"topic", "live"}})).second; }));
  const auto [found, found_error] =
      result(call("wait_for", {{"series", "live/value"}, {"comparison", ">"}, {"threshold", 4}, {"timeout_s", 30}}));
  ASSERT_FALSE(found_error) << found;
  const json sample = json::parse(found, nullptr, false);
  EXPECT_EQ(sample.value("value", 0.0), 5.0) << found;
  EXPECT_TRUE(sample.contains("time_s")) << found;
  // A value the stream never reaches: the wait gives up, naming what it last saw.
  const auto [missed, missed_error] =
      result(call("wait_for", {{"series", "live/value"}, {"comparison", ">"}, {"threshold", 6}, {"timeout_s", 0.3}}));
  EXPECT_TRUE(missed_error);
  EXPECT_NE(missed.find("the latest was 5"), std::string::npos) << missed;
  // And it is a job like the others: in the background past wait_s, stopped by job_kill.
  const json waiting = json::parse(
      result(call(
                 "wait_for",
                 {{"series", "live/value"}, {"comparison", "<"}, {"threshold", 0}, {"timeout_s", 600}, {"wait_s", 0}}))
          .first,
      nullptr, false);
  ASSERT_TRUE(waiting.contains("job_id")) << waiting.dump();
  EXPECT_EQ(
      json::parse(result(call("job_kill", {{"job_id", waiting["job_id"]}})).first, nullptr, false).value("state", ""),
      "killed");
}

/// A tools/call whose client declares the MCP Tasks extension on it, as a 2026-07-28 client does.
json declaringToolsCall(const std::string& tool, const json& args) {
  return {
      {"jsonrpc", "2.0"},
      {"id", 9},
      {"method", "tools/call"},
      {"params", declaringTasks({{"name", tool}, {"arguments", args}})}};
}

TEST_F(McpStreamAndDialogJobTest, ADeclaringCallThatOutlastsItsWaitIsATaskOverTheWire) {
  ASSERT_FALSE(
      result(call("start_stream", {{"source", "Mock Layout Stream"}, {"config", {{"topic", "live"}, {"value", 5}}}}))
          .second);
  ASSERT_TRUE(pumpUntil([&] { return !result(call("describe_topic", {{"topic", "live"}})).second; }));
  // The stream never goes below 0: the wait is still on when its call is handed off.
  const json never = {
      {"series", "live/value"}, {"comparison", "<"}, {"threshold", 0}, {"timeout_s", 600}, {"wait_s", 0}};
  const json handle = rpcAs(token_, declaringToolsCall("wait_for", never), "test").body["result"];
  ASSERT_EQ(handle.value("resultType", ""), "task") << handle.dump();
  const json task = declaringTasks({{"taskId", handle.value("taskId", "")}});
  const auto rpc = [&](const char* method) {
    return rpcAs(token_, {{"jsonrpc", "2.0"}, {"id", 5}, {"method", method}, {"params", task}}, "test").body;
  };
  EXPECT_EQ(rpc("tasks/get")["result"].value("status", ""), "working");
  EXPECT_EQ(rpc("tasks/cancel")["result"], json({{"resultType", "complete"}}));
  EXPECT_EQ(rpc("tasks/get")["result"].value("status", ""), "cancelled");
  // The same call without the declaration is the job text, and one that ends in time is its own result.
  const json plain = rpcAs(token_, toolsCall("wait_for", never), "test").body["result"];
  EXPECT_TRUE(plain.contains("content")) << plain.dump();
  EXPECT_FALSE(plain.contains("resultType"));
  json soon = never;
  soon["comparison"] = ">";
  soon["wait_s"] = 30;
  const json direct = rpcAs(token_, declaringToolsCall("wait_for", soon), "test").body["result"];
  EXPECT_TRUE(direct.contains("content")) << "a call that ended within its wait became a task: " << direct.dump();
}

TEST_F(McpStreamAndDialogJobTest, AStreamIsNeverATaskEvenForAClientThatDeclaresThem) {
  // Handed off while the user is at the dialog: a task would end with the stream's stop, not its start.
  const std::unique_ptr<QTcpSocket> starting = request(
      declaringToolsCall("start_stream", {{"source", "Mock Layout Stream"}, {"ask_user", true}, {"wait_s", 0}}), token_,
      "test");
  QByteArray received;
  bool rejected = false;
  QTimer user;
  QObject::connect(&user, &QTimer::timeout, [&] {
    received += starting->readAll();
    if (!rejected && received.contains("\r\n\r\n") && !visible<PJ::Dialog>().empty()) {
      rejected = true;
      visible<PJ::Dialog>().front()->reject();
    }
  });
  user.start(20);
  ASSERT_TRUE(pumpUntil([&] { return rejected && visible<PJ::Dialog>().empty(); }));
  user.stop();
  const json answer = json::parse(received.mid(received.indexOf("\r\n\r\n") + 4).toStdString(), nullptr, false);
  EXPECT_FALSE(answer["result"].contains("resultType")) << answer.dump();
  EXPECT_NE(answer["result"]["content"][0].value("text", "").find("job_id"), std::string::npos) << answer.dump();
}

TEST_F(McpStreamAndDialogJobTest, AStreamThatSomeoneElseStopsEndsItsJobCompleted) {
  const json started = startStream();
  ASSERT_TRUE(started.contains("job_id")) << started.dump();
  const std::unique_ptr<QTcpSocket> waiting = post("job_wait", {{"job_id", started["job_id"]}, {"timeout_s", 30}});
  static_cast<void>(pumpUntil([] { return false; }, 150));
  ASSERT_FALSE(waiting->readAll().contains("HTTP/1.1")) << "job_wait answered while the stream ran";
  ASSERT_FALSE(result(call("stop_stream", {{"dataset", started["dataset_id"]}})).second);
  const auto [text, error] = result(exchange(*waiting));
  EXPECT_FALSE(error) << text;
  EXPECT_EQ(json::parse(text, nullptr, false)["stopped"], started["dataset_id"]) << text;
}

TEST_F(McpStreamAndDialogJobTest, ClosingPublicAccessStopsTheStreamsItsAgentsStarted) {
  const json started = startStream();
  ASSERT_TRUE(streaming(started["dataset_id"]));
  window_->closeMcpPublicAccess();
  EXPECT_TRUE(pumpUntil([&] { return !streaming(started["dataset_id"]); }));
  EXPECT_TRUE(loaded(started["dataset_id"]));
  EXPECT_EQ(PJ::McpTestPeer::jobs(*server()), 0U);
}

TEST_F(McpStreamAndDialogJobTest, JobKillClosesTheLoaderDialogTheAgentOpened) {
  QFile probe_file(data_.filePath("x.dlgprobe"));
  ASSERT_TRUE(probe_file.open(QIODevice::WriteOnly));
  probe_file.close();
  const auto [text, error] = result(call(
      "open_file", {{"path", probe_file.fileName().toStdString()}, {"ask_user", true}}, killOnceShown<PJ::Dialog>()));
  ASSERT_NE(kill_, nullptr) << "the agent's dialog never showed";
  EXPECT_EQ(state_under_dialog_, "waiting_for_user");
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("cancelled"), std::string::npos) << text;
  EXPECT_EQ(killAnswer().value("state", ""), "killed");
  EXPECT_TRUE(visible<PJ::Dialog>().empty()) << "the dialog outlived its job";
  EXPECT_TRUE(window_->appSession().catalogModel().datasets().empty());
}

TEST_F(McpStreamAndDialogJobTest, ALoadAfterAKillAtTheLoaderDialogStillLoads) {
  QFile probe_file(data_.filePath("x.dlgprobe"));
  ASSERT_TRUE(probe_file.open(QIODevice::WriteOnly));
  probe_file.close();
  ASSERT_TRUE(result(call(
                         "open_file", {{"path", probe_file.fileName().toStdString()}, {"ask_user", true}},
                         killOnceShown<PJ::Dialog>()))
                  .second);
  ASSERT_NE(kill_, nullptr);
  EXPECT_EQ(killAnswer().value("state", ""), "killed");
  EXPECT_NE(loadMock(), 0) << "the stop of one load cancelled the next";
}

TEST_F(McpStreamAndDialogJobTest, ClosingPublicAccessClosesTheDialogsItsAgentsOpened) {
  // The stream's dialog, then the unload prompt: revoked while up, never touched by the test.
  const int dataset = loadWithDependentSeries();
  ASSERT_NE(dataset, 0);
  for (const auto& [tool, args] : std::vector<std::pair<std::string, json>>{
           {"start_stream", {{"source", "Mock Layout Stream"}, {"ask_user", true}}},
           {"unload_file", {{"dataset", dataset}}}}) {
    if (!server()->publicAccess()) {
      ASSERT_NO_FATAL_FAILURE(openPublic());
    }
    bool revoked = false;
    const Answer answer = call(tool, args, [&] {
      if (!revoked && (!visible<PJ::Dialog>().empty() || !visible<PJ::MessageBox>().empty())) {
        revoked = true;
        window_->closeMcpPublicAccess();
      }
    });
    EXPECT_TRUE(revoked) << tool << ": the dialog never showed";
    EXPECT_EQ(answer.responses, 0) << tool;
    EXPECT_TRUE(visible<PJ::Dialog>().empty() && visible<PJ::MessageBox>().empty())
        << tool << ": the dialog of a revoked agent stayed up";
  }
  EXPECT_TRUE(loaded(dataset));
  EXPECT_FALSE(window_->streamingSources().hasActiveSession());
}

TEST_F(McpStreamAndDialogJobTest, AStreamAcceptedAfterItsCallWasAnsweredRunsAsThatJob) {
  // wait_s 0: the call gets its job id while the user is still at the dialog.
  const std::unique_ptr<QTcpSocket> starting =
      post("start_stream", {{"source", "Mock Layout Stream"}, {"ask_user", true}, {"wait_s", 0}});
  QByteArray received;
  bool accepted = false;
  QTimer user;
  QObject::connect(&user, &QTimer::timeout, [&] {
    received += starting->readAll();
    if (!accepted && received.contains("job_id") && !visible<PJ::Dialog>().empty()) {
      accepted = true;
      visible<PJ::Dialog>().front()->accept();
    }
  });
  user.start(20);
  ASSERT_TRUE(pumpUntil([&] { return accepted && window_->streamingSources().hasActiveSession(); }));
  user.stop();
  EXPECT_EQ(received.count("HTTP/1.1 "), 1) << "the call was answered twice";
  const json jobs = json::parse(result(call("jobs_list", json::object())).first, nullptr, false);
  ASSERT_EQ(jobs.size(), 1U) << jobs.dump();
  EXPECT_EQ(jobs[0].value("state", ""), "running");
  ASSERT_TRUE(jobs[0]["progress"].contains("dataset_id")) << "the stream's dataset is nowhere to be found";
  EXPECT_TRUE(streaming(jobs[0]["progress"]["dataset_id"]));
  const auto [killed, kill_error] = result(call("job_kill", {{"job_id", jobs[0]["job_id"]}}));
  EXPECT_EQ(json::parse(killed, nullptr, false).value("state", ""), "killed") << killed;
  EXPECT_FALSE(window_->streamingSources().hasActiveSession());
}

TEST_F(McpStreamAndDialogJobTest, JobKillClosesTheStreamDialogTheAgentOpened) {
  const auto [text, error] =
      result(call("start_stream", {{"source", "Mock Layout Stream"}, {"ask_user", true}}, killOnceShown<PJ::Dialog>()));
  ASSERT_NE(kill_, nullptr) << "the agent's dialog never showed";
  EXPECT_EQ(state_under_dialog_, "waiting_for_user");
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("cancelled"), std::string::npos) << text;
  EXPECT_EQ(killAnswer().value("state", ""), "killed");
  EXPECT_TRUE(visible<PJ::Dialog>().empty());
  EXPECT_FALSE(window_->streamingSources().hasActiveSession());
  EXPECT_TRUE(window_->appSession().catalogModel().datasets().empty()) << "the abandoned stream left a dataset";
}

TEST_F(McpStreamAndDialogJobTest, JobKillClosesTheUnloadPromptAndUnloadsNothing) {
  const int dataset = loadWithDependentSeries();
  ASSERT_NE(dataset, 0);
  const auto [text, error] = result(call("unload_file", {{"dataset", dataset}}, killOnceShown<PJ::MessageBox>()));
  ASSERT_NE(kill_, nullptr) << "the user was never asked";
  EXPECT_EQ(state_under_dialog_, "waiting_for_user");
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("not unloaded"), std::string::npos) << text;
  EXPECT_EQ(killAnswer().value("state", ""), "killed");
  EXPECT_TRUE(visible<PJ::MessageBox>().empty());
  EXPECT_TRUE(loaded(dataset));
}

// job_kill withdraws load_layout's question: the job ends killed and nothing loads.
TEST_F(McpStreamAndDialogJobTest, JobKillWithdrawsTheLoadLayoutQuestion) {
  ASSERT_NE(loadMock(), 0);
  const std::string other = json::parse(result(call("save_layout", json::object())).first, nullptr, false)["xml"];
  ASSERT_FALSE(addDoubled("doubled").second);
  const std::string before = json::parse(result(call("save_layout", json::object())).first, nullptr, false)["xml"];
  const auto [text, error] = result(call("load_layout", {{"xml", other}}, killOnceShown<PJ::MessageBox>()));
  ASSERT_NE(kill_, nullptr) << "the user was never asked";
  EXPECT_EQ(state_under_dialog_, "waiting_for_user");
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("not loaded"), std::string::npos) << text;
  EXPECT_EQ(killAnswer().value("state", ""), "killed");
  EXPECT_TRUE(visible<PJ::MessageBox>().empty());
  EXPECT_EQ(json::parse(result(call("save_layout", json::object())).first, nullptr, false)["xml"], before);
}

// A load_layout whose caller hangs up while the user is asked withdraws the question, and loads nothing.
TEST_F(McpStreamAndDialogJobTest, TheLoadLayoutQuestionGoesWhenItsCallerHangsUp) {
  ASSERT_NE(loadMock(), 0);
  const std::string other = json::parse(result(call("save_layout", json::object())).first, nullptr, false)["xml"];
  ASSERT_FALSE(addDoubled("doubled").second);
  const std::string before = json::parse(result(call("save_layout", json::object())).first, nullptr, false)["xml"];
  auto client = std::make_unique<QTcpSocket>();
  bool asked = false;
  QTimer leaver;
  QObject::connect(&leaver, &QTimer::timeout, [&] {
    if (!visible<PJ::MessageBox>().empty()) {
      asked = true;
      client.reset();
    }
  });
  leaver.start(20);
  // Blocks in the question's modal loop until the hang-up withdraws it.
  PJ::McpTestPeer::callTool(
      *server(), QByteArray::fromStdString(token_), client.get(), "load_layout", {{"xml", other}},
      [](const json&) { ADD_FAILURE() << "a client that left was answered"; });
  EXPECT_TRUE(asked);
  EXPECT_TRUE(visible<PJ::MessageBox>().empty());
  EXPECT_FALSE(PJ::McpTestPeer::layoutLoadBusy(*server()));
  EXPECT_EQ(json::parse(result(call("save_layout", json::object())).first, nullptr, false)["xml"], before);
}

TEST_F(McpStreamAndDialogJobTest, AClientThatDisconnectsWhileTheUserIsAskedIsHandledSafely) {
  // Over real HTTP: the prompt's modal loop runs while the request's own socket goes away under it.
  const int dataset = loadWithDependentSeries();
  ASSERT_NE(dataset, 0);
  std::unique_ptr<QTcpSocket> client = post("unload_file", {{"dataset", dataset}});
  bool asked = false;
  QTimer leaver;
  QObject::connect(&leaver, &QTimer::timeout, [&] {
    if (!asked && !visible<PJ::MessageBox>().empty()) {
      asked = true;
      client->abort();
    }
  });
  leaver.start(20);
  ASSERT_TRUE(pumpUntil([&] { return asked && visible<PJ::MessageBox>().empty(); }))
      << "the question stayed up for a client that left";
  EXPECT_TRUE(loaded(dataset));
  EXPECT_FALSE(result(call("get_status", json::object())).second) << "the server no longer answers";
}

TEST_F(McpStreamAndDialogJobTest, ADeleteClickedRightAfterTheCallerHungUpDeletesNothing) {
  const int dataset = loadWithDependentSeries();
  ASSERT_NE(dataset, 0);
  auto client = std::make_unique<QTcpSocket>();
  bool clicked = false;
  QTimer user;
  QObject::connect(&user, &QTimer::timeout, [&] {
    for (PJ::MessageBox* box : visible<PJ::MessageBox>()) {
      for (QAbstractButton* button : box->findChildren<QAbstractButton*>()) {
        if (!clicked && button->text() == u"Delete"_s) {
          clicked = true;
          client.reset();   // the client leaves...
          button->click();  // ...and the user confirms before the server's next tick notices
        }
      }
    }
  });
  user.start(20);
  PJ::McpTestPeer::callTool(
      *server(), QByteArray::fromStdString(token_), client.get(), "unload_file", {{"dataset", dataset}},
      [](const json&) { ADD_FAILURE() << "a client that left was answered"; });
  EXPECT_TRUE(clicked);
  EXPECT_TRUE(loaded(dataset)) << "a client that left still had its dataset deleted";
}

TEST_F(McpStreamAndDialogJobTest, TheUnloadPromptGoesWhenItsCallerHangsUp) {
  const int dataset = loadWithDependentSeries();
  ASSERT_NE(dataset, 0);
  auto client = std::make_unique<QTcpSocket>();
  bool asked = false;
  QTimer leaver;
  QObject::connect(&leaver, &QTimer::timeout, [&] {
    if (!visible<PJ::MessageBox>().empty()) {
      asked = true;
      client.reset();  // the agent's client gives up while the user is being asked
    }
  });
  leaver.start(20);
  // Blocks in the prompt's modal loop until the hang-up withdraws the question.
  PJ::McpTestPeer::callTool(
      *server(), QByteArray::fromStdString(token_), client.get(), "unload_file", {{"dataset", dataset}},
      [](const json&) { ADD_FAILURE() << "a client that left was answered"; });
  EXPECT_TRUE(asked);
  EXPECT_TRUE(visible<PJ::MessageBox>().empty());
  EXPECT_TRUE(loaded(dataset)) << "a client that left still had its dataset deleted";
}

TEST_F(McpServerTest, TurningMcpOffInPreferencesClosesPublicAccessAndItsDiscoveryFile) {
  const QString discovery = PJ::McpTestPeer::discoveryPath(*server());
  ASSERT_TRUE(QFile::exists(discovery));
  bool shown_on = false;
  QTimer::singleShot(0, window_.get(), [&] {
    QTimer::singleShot(0, window_.get(), [&] {
      for (PJ::PreferencesDialog* dialog : visible<PJ::PreferencesDialog>()) {
        auto* toggle = dialog->findChild<PJ::ToggleSwitch*>(QStringLiteral("mcpServerToggle"));
        ASSERT_NE(toggle, nullptr);
        shown_on = toggle->isChecked();  // public access is open, though the setting was never written
        toggle->setChecked(false, /*animate=*/false);
        dialog->accept();
      }
    });
    QMetaObject::invokeMethod(window_.get(), "onShowPreferencesDialog");
  });
  ASSERT_TRUE(pumpUntil([&] { return !window_->mcpPublicAccess(); }));
  EXPECT_TRUE(shown_on);
  EXPECT_FALSE(QFile::exists(discovery));
  EXPECT_FALSE(QSettings().value(PJ::MainWindow::kMcpServerKey, true).toBool());
  EXPECT_EQ(callAs(token_, "get_status", json::object()).status, 401);
}

/// An agent's loads waiting in the file loader's queue behind the user's own load while public
/// access closes. A mock import runs on a worker thread, so the loader stays busy until the event
/// loop runs.
class McpQueuedLoadTest : public McpServerTest {
 protected:
  void SetUp() override {
    McpServerTest::SetUp();
    ASSERT_NE(window_, nullptr);
    PJ::FileLoader& loader = window_->fileLoader();
    QObject::connect(&loader, &PJ::FileLoader::requestStarted, window_.get(), [this](quint64 ticket, std::uint64_t) {
      started_.push_back(ticket);
    });
    QObject::connect(
        &loader, &PJ::FileLoader::loadFinished, window_.get(),
        [this](quint64 ticket, PJ::LoadOutcome outcome, const QString&, PJ::DatasetId, const QVector<PJ::DatasetId>&) {
          terminals_[ticket].push_back(outcome);
        });
    QObject::connect(
        &loader, &PJ::FileLoader::fileLoaded, window_.get(),
        [this](const QString& path, const QString&, const QString&, const QString&) {
          loaded_.push_back(QFileInfo(path).fileName().toStdString());
        });
    QObject::connect(
        &loader, &PJ::FileLoader::fileLoadFailed, window_.get(),
        [this](const QString& path, const QString&) { failed_.push_back(QFileInfo(path).fileName().toStdString()); });
  }

  /// A load the user started: it holds the loader until the event loop runs.
  quint64 userLoad(const QString& name) {
    return window_->fileLoader().loadFileTicketed(
        PJ::LoadInput::fromNativePath(pj_app_test::makeMockFile(data_, name)), nullptr, pj_app_test::mockLoadHints());
  }

  /// Calls agent tool `name` without HTTP; its reply is recorded in replies_.
  void agentCall(const std::string& name, const json& args) {
    PJ::McpTestPeer::callTool(*server(), QByteArray::fromStdString(token_), &client_, name, args, [this](json reply) {
      replies_.push_back(std::move(reply));
    });
  }

  /// Closes public access, then runs the queue dry: returns once the load with ticket `last` settled.
  void closeAndDrain(quint64 last) {
    window_->closeMcpPublicAccess();
    ASSERT_TRUE(pumpUntil([&] { return terminals_.count(last) != 0; }));
    static_cast<void>(pumpUntil([] { return false; }, 100));  // a late duplicate terminal or legacy signal
  }

  [[nodiscard]] std::vector<PJ::DatasetId> engineDatasets() const {
    return window_->appSession().sessionManager().dataEngine().listDatasets();
  }

  /// The one cancelled reply of a revoked agent load.
  void expectOneCancelledReply() const {
    ASSERT_EQ(replies_.size(), 1U);
    const json& result = replies_.front();
    EXPECT_TRUE(result.value("isError", false)) << result.dump();
    EXPECT_NE(result.dump().find("cancelled"), std::string::npos) << result.dump();
  }

  using Terminals = std::vector<PJ::LoadOutcome>;
  QTcpSocket client_;  // stands for the agent's live connection
  std::vector<quint64> started_;
  std::map<quint64, Terminals> terminals_;
  std::vector<std::string> loaded_;
  std::vector<std::string> failed_;
  std::vector<json> replies_;
};

TEST_F(McpQueuedLoadTest, ClosingPublicAccessCancelsAnOpenFileWaitingInTheQueue) {
  const quint64 blocker = userLoad(u"blocker.mock"_s);
  agentCall("open_file", {{"path", pj_app_test::makeMockFile(data_, "agent.mock").toStdString()}});
  const quint64 unrelated = userLoad(u"next.mock"_s);
  const quint64 agent = blocker + 1;  // tickets are minted in enqueue order
  ASSERT_EQ(unrelated, agent + 1);
  ASSERT_EQ(started_, std::vector<quint64>{blocker}) << "the loader was idle: the agent's request did not wait";

  ASSERT_NO_FATAL_FAILURE(closeAndDrain(unrelated));
  EXPECT_EQ(
      terminals_, (std::map<quint64, Terminals>{
                      {blocker, {PJ::LoadOutcome::kLoaded}},
                      {agent, {PJ::LoadOutcome::kCancelled}},
                      {unrelated, {PJ::LoadOutcome::kLoaded}}}));
  // Revoking the token kills its jobs: the agent's load leaves the queue before it starts.
  EXPECT_EQ(started_, (std::vector<quint64>{blocker, unrelated}));
  EXPECT_EQ(loaded_, (std::vector<std::string>{"blocker.mock", "next.mock"}));
  EXPECT_TRUE(failed_.empty());
  EXPECT_EQ(engineDatasets().size(), 2U) << "the agent's file was loaded";
  ASSERT_NO_FATAL_FAILURE(expectOneCancelledReply());
}

TEST_F(McpQueuedLoadTest, ClosingPublicAccessCancelsAReloadFileWaitingInTheQueue) {
  const int dataset = loadMock();
  ASSERT_NE(dataset, 0);
  const auto datasets_before = engineDatasets();
  const auto values_before = pj_app_test::singleTopicValues(
      window_->appSession().sessionManager().createReader(), static_cast<PJ::DatasetId>(dataset));
  ASSERT_FALSE(values_before.empty());
  terminals_.clear();
  loaded_.clear();
  started_.clear();

  const quint64 blocker = userLoad(u"blocker.mock"_s);
  agentCall("reload_file", {{"dataset", dataset}});
  const quint64 unrelated = userLoad(u"next.mock"_s);
  const quint64 agent = blocker + 1;
  ASSERT_EQ(unrelated, agent + 1);
  ASSERT_EQ(started_, std::vector<quint64>{blocker}) << "the loader was idle: the agent's request did not wait";

  ASSERT_NO_FATAL_FAILURE(closeAndDrain(unrelated));
  EXPECT_EQ(
      terminals_, (std::map<quint64, Terminals>{
                      {blocker, {PJ::LoadOutcome::kLoaded}},
                      {agent, {PJ::LoadOutcome::kCancelled}},
                      {unrelated, {PJ::LoadOutcome::kLoaded}}}));
  EXPECT_EQ(started_, (std::vector<quint64>{blocker, unrelated}));
  EXPECT_EQ(loaded_, (std::vector<std::string>{"blocker.mock", "next.mock"})) << "the reload ran";
  EXPECT_TRUE(failed_.empty());
  // The loaded dataset is untouched; the user's two loads came on top of it.
  const auto datasets_after = engineDatasets();
  EXPECT_EQ(datasets_after.size(), datasets_before.size() + 2);
  EXPECT_NE(
      std::find(datasets_after.begin(), datasets_after.end(), static_cast<PJ::DatasetId>(dataset)),
      datasets_after.end());
  EXPECT_EQ(
      pj_app_test::singleTopicValues(
          window_->appSession().sessionManager().createReader(), static_cast<PJ::DatasetId>(dataset)),
      values_before);
  ASSERT_NO_FATAL_FAILURE(expectOneCancelledReply());
}

TEST_F(McpQueuedLoadTest, JobKillTakesAnOpenFileOutOfTheQueue) {
  const quint64 blocker = userLoad(u"blocker.mock"_s);
  agentCall("open_file", {{"path", pj_app_test::makeMockFile(data_, "agent.mock").toStdString()}, {"wait_s", 0}});
  const quint64 agent = blocker + 1;
  PJ::McpTestPeer::resumeDeferred(*server());  // the call is past its wait_s: it gets the job id
  ASSERT_EQ(replies_.size(), 1U);
  const json status = textOf(replies_[0]);
  ASSERT_TRUE(status.contains("job_id")) << status.dump();
  EXPECT_TRUE(status["progress"].value("queued", false)) << status.dump();

  agentCall("job_kill", {{"job_id", status["job_id"]}});
  ASSERT_TRUE(pumpUntil([&] { return replies_.size() == 2 && terminals_.count(blocker) != 0; }));
  EXPECT_EQ(textOf(replies_[1]).value("state", ""), "killed") << replies_[1].dump();
  EXPECT_EQ(terminals_[agent], Terminals{PJ::LoadOutcome::kCancelled});
  EXPECT_EQ(started_, std::vector<quint64>{blocker}) << "the killed load started";
  EXPECT_EQ(loaded_, std::vector<std::string>{"blocker.mock"});
}

/// Released by the test (or after 30 s) to let GateSource's import end.
std::atomic<bool> g_gate_released{false};

/// A file import held active until the test releases it: it writes one row, then polls the host's
/// progress callback, which is how a real import notices a stop, until it is released or stopped.
class GateSource final : public PJ::DataSourcePluginBase {
 public:
  [[nodiscard]] uint64_t capabilities() const override {
    return PJ::kCapabilityFiniteImport | PJ::kCapabilityDirectIngest;
  }
  [[nodiscard]] std::string saveConfig() const override {
    return "{}";
  }
  PJ::Status loadConfig(std::string_view) override {
    return PJ::okStatus();
  }
  PJ::Status start() override {
    const auto fail = [this](std::string reason) -> PJ::Status {
      runtimeHost().progressFinish();
      state_ = PJ::DataSourceState::kFailed;
      runtimeHost().notifyState(state_);
      return PJ::unexpected(std::move(reason));
    };
    state_ = PJ::DataSourceState::kStarting;
    runtimeHost().notifyState(state_);
    if (auto status = runtimeHost().progressStart("gate", 2, true); !status) {
      return fail(status.error());
    }
    auto topic = writeHost().ensureTopic("gate/value");
    if (!topic) {
      return fail(topic.error());
    }
    const auto append = [&](int64_t t, double v) {
      return writeHost().appendRecord(*topic, PJ::Timestamp{t}, {{.name = "value", .value = v}});
    };
    if (auto status = append(100, 1.0); !status) {
      return fail(status.error());
    }
    const auto give_up = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!g_gate_released) {
      if (!runtimeHost().progressUpdate(1)) {
        return fail("cancelled via progress");
      }
      if (std::chrono::steady_clock::now() > give_up) {
        return fail("the test never released the gate");
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (auto status = append(200, 2.0); !status) {
      return fail(status.error());
    }
    runtimeHost().progressFinish();
    state_ = PJ::DataSourceState::kStopped;
    runtimeHost().notifyState(state_);
    runtimeHost().requestStop(PJ::DataSourceState::kStopped, "import complete");
    return PJ::okStatus();
  }
  void stop() override {
    state_ = PJ::DataSourceState::kStopped;
  }
  [[nodiscard]] PJ::DataSourceState currentState() const override {
    return state_;
  }

 private:
  PJ::DataSourceState state_ = PJ::DataSourceState::kIdle;
};

const PJ_data_source_vtable_t* gateSourceVtable() {
  // registerStaticDataSource keeps this pointer for the catalog's lifetime.
  static const PJ_data_source_vtable_t* vtable = PJ::DataSourcePluginBase::vtableWithCreate(
      []() noexcept -> void* {
        try {
          return new GateSource();
        } catch (...) {
          return nullptr;
        }
      },
      R"({"id":"gate-source","name":"Gate Source","version":"1.0.0","file_extensions":[".gate"]})");
  return vtable;
}

/// An agent's import held active by GateSource, then killed.
class McpActiveLoadTest : public McpQueuedLoadTest {
 protected:
  void SetUp() override {
    McpQueuedLoadTest::SetUp();
    ASSERT_NE(window_, nullptr);
    g_gate_released = false;
    ASSERT_TRUE(window_->appSession().extensionCatalog().pluginCatalog().registerStaticDataSource(gateSourceVtable()));
    QObject::connect(
        &window_->fileLoader(), &PJ::FileLoader::loadProgress, window_.get(),
        [this](quint64, std::uint64_t current, std::uint64_t) { progressed_ = progressed_ || current >= 1; });
  }
  void TearDown() override {
    g_gate_released = true;
    McpQueuedLoadTest::TearDown();
  }

  /// Starts an agent import of a .gate file in the background and returns its job id once it has
  /// ingested a row.
  json startHeldImport() {
    QFile file(data_.filePath(u"held.gate"_s));
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("gate");
    file.close();
    agentCall("open_file", {{"path", file.fileName().toStdString()}, {"wait_s", 0}});
    EXPECT_TRUE(pumpUntil([&] { return progressed_ && !replies_.empty(); }));
    if (replies_.empty()) {
      return {};
    }
    const json status = textOf(replies_[0]);
    EXPECT_EQ(status.value("state", ""), "running") << status.dump();
    return status.value("job_id", json());
  }

  bool progressed_ = false;
};

TEST_F(McpActiveLoadTest, JobKillStopsAnActiveImportKeepingItsRows) {
  const json id = startHeldImport();
  ASSERT_TRUE(id.is_number_integer());
  const json listed = [&] {
    agentCall("jobs_list", json::object());
    return textOf(replies_.back());
  }();
  ASSERT_EQ(listed.size(), 1U) << listed.dump();
  EXPECT_GE(listed[0]["progress"].value("done", 0), 1) << listed.dump();

  agentCall("job_kill", {{"job_id", id}});
  ASSERT_TRUE(pumpUntil([&] { return replies_.size() == 3; }));
  const json killed = textOf(replies_[2]);
  EXPECT_EQ(killed.value("state", ""), "killed") << killed.dump();
  EXPECT_NE(killed.value("result", "").find("stay as dataset"), std::string::npos) << killed.dump();
  ASSERT_EQ(engineDatasets().size(), 1U);
  EXPECT_EQ(
      pj_app_test::singleTopicValues(window_->appSession().sessionManager().createReader(), engineDatasets().front()),
      std::vector<double>{1.0});
}

TEST_F(McpActiveLoadTest, JobKillWithoutKeepPartialRemovesTheImportsRows) {
  const json id = startHeldImport();
  ASSERT_TRUE(id.is_number_integer());
  agentCall("job_kill", {{"job_id", id}, {"keep_partial", false}});
  ASSERT_TRUE(pumpUntil([&] { return replies_.size() == 2; }));
  EXPECT_EQ(textOf(replies_[1]).value("state", ""), "killed") << replies_[1].dump();
  EXPECT_TRUE(engineDatasets().empty()) << "the discarded import's dataset is still loaded";
}

// Half of a replacement is never what a stop means: whatever stops a reload (here a job_kill left at
// its keep_partial default, as a client's cancel or a revoked token would) restores the data it replaced.
TEST_F(McpActiveLoadTest, AStoppedReloadRestoresTheDataItWasReplacing) {
  ASSERT_TRUE(startHeldImport().is_number_integer());
  g_gate_released = true;
  ASSERT_TRUE(pumpUntil([&] { return !terminals_.empty(); }));
  ASSERT_EQ(engineDatasets().size(), 1U);
  const PJ::DatasetId dataset = engineDatasets().front();
  const auto values = [&] {
    return pj_app_test::singleTopicValues(window_->appSession().sessionManager().createReader(), dataset);
  };
  ASSERT_EQ(values(), (std::vector<double>{1.0, 2.0}));

  g_gate_released = false;
  progressed_ = false;
  agentCall("reload_file", {{"dataset", static_cast<int>(dataset)}, {"wait_s", 0}});
  ASSERT_TRUE(pumpUntil([&] { return progressed_ && replies_.size() == 2; }));
  const json reload = textOf(replies_[1]);
  ASSERT_EQ(reload.value("state", ""), "running") << reload.dump();

  agentCall("job_kill", {{"job_id", reload["job_id"]}});
  ASSERT_TRUE(pumpUntil([&] { return replies_.size() == 3; }));
  const json killed = textOf(replies_[2]);
  EXPECT_EQ(killed.value("state", ""), "killed") << killed.dump();
  EXPECT_NE(killed.value("result", "").find("keeps the data it had"), std::string::npos) << killed.dump();
  EXPECT_EQ(values(), (std::vector<double>{1.0, 2.0})) << "the stopped reload left its partial rows in place";
}

TEST_F(McpActiveLoadTest, ClosingPublicAccessStopsAnActiveImport) {
  const json id = startHeldImport();
  ASSERT_TRUE(id.is_number_integer());
  window_->closeMcpPublicAccess();
  ASSERT_TRUE(pumpUntil([&] { return !terminals_.empty(); }));
  EXPECT_EQ(terminals_.begin()->second, Terminals{PJ::LoadOutcome::kCancelled});
  static_cast<void>(pumpUntil([] { return false; }, 100));
  EXPECT_EQ(PJ::McpTestPeer::jobs(*server()), 0U) << "a revoked token's job was kept";
  EXPECT_EQ(replies_.size(), 1U) << "the revoked client was handed something after its job id";
}

/// An agent's load_layout whose data file GateSource holds: the restore stays progressive, waiting for it, until the
/// test releases the gate.
class McpHeldLayoutTest : public McpActiveLoadTest {
 protected:
  void TearDown() override {
    // The held import ends before the window goes: ~MainWindow, unlike closeEvent, joins the loader after the docks.
    g_gate_released = true;
    static_cast<void>(pumpUntil([&] { return !window_->fileLoader().isBusy(); }));
    McpActiveLoadTest::TearDown();
  }
  /// Source-bound layout text of held.gate, loaded and then unloaded so that a load of the text reloads it; the
  /// gate is closed again for that reload.
  std::string heldLayout() {
    QFile file(data_.filePath(u"held.gate"_s));
    EXPECT_TRUE(file.open(QIODevice::WriteOnly));
    file.write("gate");
    file.close();
    g_gate_released = true;
    const auto [opened, open_error] = result(call("open_file", {{"path", file.fileName().toStdString()}}));
    EXPECT_FALSE(open_error) << opened;
    const json dataset = json::parse(opened, nullptr, false).value("dataset_id", json());
    const std::string xml =
        json::parse(result(call("save_layout", {{"bind_sources", true}})).first, nullptr, false).value("xml", "");
    EXPECT_NE(xml.find("held.gate"), std::string::npos) << xml;
    EXPECT_FALSE(result(call("unload_file", {{"dataset", dataset}})).second);
    g_gate_released = false;
    return xml;
  }

  /// Starts load_layout of `xml` as a job, answering Replace if the user is asked; returns its job id once the
  /// restore waits for its data.
  json startHeldLoad(const std::string& xml) {
    bool replaced = false;
    const auto [text, error] =
        result(call("load_layout", {{"xml", xml}, {"wait_s", 0}}, clicker(u"Replace"_s, replaced)));
    EXPECT_FALSE(error) << text;
    EXPECT_TRUE(pumpUntil([&] { return window_->layoutLoadInFlight(); })) << "the restore did not wait for its data";
    return json::parse(text, nullptr, false).value("job_id", json());
  }
};

/// What layoutRestoreSettled said: whether the load committed, and which load it was.
using Settle = std::pair<bool, quint64>;

// The user's own load supersedes an agent's restore that still waits for its data: the agent hears that its layout was
// not loaded, first, and the user's load settles on its own, each with its own id.
TEST_F(McpHeldLayoutTest, TheUsersLoadSupersedesAnAgentsRestore) {
  const int mock = loadMock();
  ASSERT_NE(mock, 0);
  ASSERT_NO_FATAL_FAILURE(plotMine([this](const std::string& tool, const json& args) { return call(tool, args); }));
  const QString user_path = data_.filePath(u"user.pj4.xml"_s);
  ASSERT_FALSE(result(call("save_layout", {{"path", user_path.toStdString()}})).second);
  ASSERT_FALSE(result(call("unload_file", {{"dataset", mock}})).second);
  const std::string held = heldLayout();
  const quint64 agent_load = window_->nextLayoutLoad();
  const json job = startHeldLoad(held);
  ASSERT_TRUE(job.is_number_integer());

  QObject scope;
  std::vector<Settle> settles;
  QObject::connect(window_.get(), &PJ::MainWindow::layoutRestoreSettled, &scope, [&settles](bool ok, quint64 load) {
    settles.emplace_back(ok, load);
  });
  // The user's questions (reload the layout's file, its missing curves) take their first button.
  pj_app_test::ModalAnswerer answerer;
  answerer.every(pj_app_test::isMessageBox, [](QWidget* box) {
    const QList<QAbstractButton*> buttons = pj_app_test::messageBoxButtons(box);
    if (!buttons.isEmpty()) {
      QMetaObject::invokeMethod(buttons.front(), &QAbstractButton::click, Qt::QueuedConnection);
    }
  });
  const quint64 user_load = window_->nextLayoutLoad();
  QTimer::singleShot(
      0, window_.get(), [this, user_path] { PJ::McpTestPeer::loadLayoutAsTheUser(*window_, user_path); });
  ASSERT_TRUE(pumpUntil([&] { return !settles.empty(); })) << "the superseded restore never settled";
  EXPECT_EQ(settles.front(), Settle(false, agent_load));
  const auto [waited, wait_error] = result(call("job_wait", {{"job_id", job}, {"timeout_s", 10}}));
  EXPECT_TRUE(wait_error) << waited;
  EXPECT_NE(waited.find("not loaded"), std::string::npos) << waited;
  EXPECT_NE(waited.find("another layout load"), std::string::npos) << waited;

  g_gate_released = true;
  ASSERT_TRUE(pumpUntil([&] { return settles.size() >= 2; })) << "the user's load never settled";
  EXPECT_EQ(settles, (std::vector<Settle>{{false, agent_load}, {true, user_load}}));
  EXPECT_FALSE(window_->layoutLoadInFlight());
}

// A load started from inside another load's question (its nested event loop) takes the next id, and the open load
// keeps its own: each settles exactly once, with its own outcome.
TEST_F(McpHeldLayoutTest, ALoadStartedUnderAnotherLoadsQuestionKeepsTheIdsApart) {
  const std::string held = heldLayout();
  const QString path = data_.filePath(u"held.pj4.xml"_s);
  {
    QFile file(path);
    ASSERT_TRUE(file.open(QIODevice::WriteOnly));
    file.write(QByteArray::fromStdString(held));
  }
  QObject scope;
  std::vector<Settle> settles;
  QObject::connect(window_.get(), &PJ::MainWindow::layoutRestoreSettled, &scope, [&settles](bool ok, quint64 load) {
    settles.emplace_back(ok, load);
  });
  const quint64 first = window_->nextLayoutLoad();
  const QStringList reload = {u"Reload source file"_s};
  pj_app_test::ModalAnswerer answerer;
  answerer.next(pj_app_test::messageBoxWithButton(reload), [this, &reload](QWidget* box) {
    PJ::McpTestPeer::loadLayoutUnattended(*window_, data_.filePath(u"missing.pj4.xml"_s));
    pj_app_test::clickMessageBoxButton(box, reload);
  });
  QTimer::singleShot(0, window_.get(), [this, path] { PJ::McpTestPeer::loadLayoutAsTheUser(*window_, path); });
  ASSERT_TRUE(pumpUntil([&] { return window_->layoutLoadInFlight(); })) << "the held load never waited for its data";
  ASSERT_EQ(settles, (std::vector<Settle>{{false, first + 1}}));

  g_gate_released = true;
  ASSERT_TRUE(pumpUntil([&] { return settles.size() >= 2; })) << "the held load never settled";
  static_cast<void>(pumpUntil([] { return false; }, 200));  // a late duplicate
  EXPECT_EQ(settles, (std::vector<Settle>{{false, first + 1}, {true, first}}));
}

// A stop that reaches the job while the user's Replace is on its way wins: the answer finds the job stopping and loads
// nothing, the job ends killed, and the stop is answered at once.
TEST_F(McpHeldLayoutTest, AStopReachingTheJobBeforeTheReplaceIsHandledWins) {
  const std::string held = heldLayout();
  PJ::McpTestPeer::addUndoStep(*window_);  // work the user is asked about
  std::optional<json> kill_reply;
  bool raced = false;
  bool busy = false;       // jobs_list's own wait runs this again
  QTcpSocket kill_client;  // stands for job_kill's connection
  const auto race = [&] {
    if (raced || busy) {
      return;
    }
    for (PJ::MessageBox* box : visible<PJ::MessageBox>()) {
      QAbstractButton* replace = pj_app_test::messageBoxButton(box, u"Replace"_s);
      if (replace == nullptr) {
        continue;
      }
      busy = true;
      const json jobs = json::parse(result(call("jobs_list", json::object())).first, nullptr, false);
      busy = false;
      if (jobs.size() != 1) {
        return;
      }
      raced = true;
      // The click is queued first: the user's answer is handled before the closer job_kill queues.
      QMetaObject::invokeMethod(replace, &QAbstractButton::click, Qt::QueuedConnection);
      PJ::McpTestPeer::callTool(
          *server(), QByteArray::fromStdString(token_), &kill_client, "job_kill", {{"job_id", jobs[0]["job_id"]}},
          [&kill_reply](json reply) { kill_reply = std::move(reply); });
      return;
    }
  };
  const auto asked_at = std::chrono::steady_clock::now();
  const auto [text, error] = result(call("load_layout", {{"xml", held}}, race));
  ASSERT_TRUE(raced) << "the user was never asked";
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("not loaded"), std::string::npos) << text;
  ASSERT_TRUE(pumpUntil([&] { return kill_reply.has_value(); }, 5'000)) << "the stop was neither applied nor declined";
  EXPECT_LT(std::chrono::steady_clock::now() - asked_at, std::chrono::seconds(10));
  EXPECT_EQ(textOf(*kill_reply).value("state", ""), "killed") << kill_reply->dump();
  EXPECT_FALSE(window_->layoutLoadInFlight()) << "the stopped load went ahead";
  EXPECT_FALSE(PJ::McpTestPeer::layoutLoadBusy(*server()));
  EXPECT_TRUE(visible<PJ::MessageBox>().empty());
}

// A stop asked once the layout applies is declined at once, saying the load completes; the job then ends with the
// load's own outcome.
TEST_F(McpHeldLayoutTest, JobKillDuringTheApplyIsDeclinedAtOnce) {
  const json job = startHeldLoad(heldLayout());
  ASSERT_TRUE(job.is_number_integer());
  const auto asked_at = std::chrono::steady_clock::now();
  const auto [killed, kill_error] = result(call("job_kill", {{"job_id", job}}));
  EXPECT_LT(std::chrono::steady_clock::now() - asked_at, std::chrono::seconds(5)) << "the declined stop was waited on";
  const json status = json::parse(killed, nullptr, false);
  ASSERT_TRUE(status.is_object()) << killed;
  EXPECT_EQ(status.value("state", ""), "running") << killed;
  EXPECT_NE(killed.find("cannot be stopped"), std::string::npos) << killed;
  EXPECT_EQ(killed.find("has not taken effect"), std::string::npos) << killed;

  g_gate_released = true;
  const auto [waited, wait_error] = result(call("job_wait", {{"job_id", job}, {"timeout_s", 30}}));
  EXPECT_FALSE(wait_error) << waited;
  EXPECT_TRUE(json::parse(waited, nullptr, false).value("loaded", false)) << waited;
}

/// A file import that succeeds without writing a row, as a CAN log with no DBC to decode it does; it says why.
class EmptySource final : public PJ::DataSourcePluginBase {
 public:
  [[nodiscard]] uint64_t capabilities() const override {
    return PJ::kCapabilityFiniteImport | PJ::kCapabilityDirectIngest;
  }
  [[nodiscard]] std::string saveConfig() const override {
    return "{}";
  }
  PJ::Status loadConfig(std::string_view) override {
    return PJ::okStatus();
  }
  PJ::Status start() override {
    runtimeHost().reportMessage(PJ::DataSourceMessageLevel::kWarning, "nothing will be decoded");
    runtimeHost().requestStop(PJ::DataSourceState::kStopped, "import complete");
    return PJ::okStatus();
  }
  void stop() override {}
  [[nodiscard]] PJ::DataSourceState currentState() const override {
    return PJ::DataSourceState::kStopped;
  }
};

TEST_F(McpServerTest, OpenFileOfAFileThatYieldsNoDataFailsWithTheLoadersReason) {
  // registerStaticDataSource keeps this pointer for the catalog's lifetime.
  static const PJ_data_source_vtable_t* const vtable = PJ::DataSourcePluginBase::vtableWithCreate(
      []() noexcept -> void* {
        try {
          return new EmptySource();
        } catch (...) {
          return nullptr;
        }
      },
      R"({"id":"empty-source","name":"Empty Source","version":"1.0.0","file_extensions":[".nodata"]})");
  ASSERT_TRUE(window_->appSession().extensionCatalog().pluginCatalog().registerStaticDataSource(vtable));
  QFile file(data_.filePath(u"log.nodata"_s));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("frames");
  file.close();

  const auto [text, error] = result(call("open_file", {{"path", file.fileName().toStdString()}}));
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("no data"), std::string::npos) << text;
  EXPECT_NE(text.find("nothing will be decoded"), std::string::npos) << text;
  EXPECT_TRUE(window_->appSession().sessionManager().dataEngine().listDatasets().empty());
}

// A load that fails in the loader's synchronous prologue (an idle loader, no plugin for the file) still answers with
// its reason, not the path.
TEST_F(McpServerTest, OpenFileThatFailsBeforeTheImportStartsSaysWhy) {
  QFile file(data_.filePath(u"x.unknownext"_s));
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.write("x");
  file.close();
  const auto [text, error] = result(call("open_file", {{"path", file.fileName().toStdString()}}));
  EXPECT_TRUE(error) << text;
  EXPECT_NE(text.find("No DataSource plugin handles"), std::string::npos) << text;
}

/// A toolbox plugin's endpoint, with public access closed unless a case opens it.
/// A relay as pj_mcp_relay.py serves the browser link (McpBrowserLink), one HTTP request per
/// connection, answered by the test: what the page asked, and the socket to answer on.
class FakeRelay {
 public:
  struct Request {
    PJ::mcp::HttpRequest http;
    QPointer<QTcpSocket> socket;
  };

  FakeRelay() {
    QObject::connect(&server_, &QTcpServer::newConnection, [this] {
      while (QTcpSocket* socket = server_.nextPendingConnection()) {
        auto buffer = std::make_shared<QByteArray>();
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [this, socket, buffer] {
          *buffer += socket->readAll();
          PJ::mcp::HttpRequest request;
          if (PJ::mcp::parseHttpRequest(*buffer, request) == 200) {
            requests_.push_back({std::move(request), socket});
          }
        });
        QObject::connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
      }
    });
    EXPECT_TRUE(server_.listen(QHostAddress::LocalHost));
  }

  /// The relay's address with its secret, as its launch hands it to the page.
  [[nodiscard]] QUrl url() const {
    return QUrl(u"http://127.0.0.1:%1/?key=s3cret"_s.arg(server_.serverPort()));
  }

  /// Pumps until the page sends a request to `path`, and takes it.
  Request next(const QByteArray& path) {
    std::optional<Request> found;
    EXPECT_TRUE(pumpUntil([&] {
      const auto it = std::find_if(
          requests_.begin(), requests_.end(), [&](const Request& r) { return r.http.path.startsWith(path); });
      if (it == requests_.end()) {
        return false;
      }
      found = std::move(*it);
      requests_.erase(it);
      return true;
    })) << "the page never asked for "
        << path.toStdString();
    return found.value_or(Request{});
  }

  static void answer(const Request& request, int status, const json& body = nullptr) {
    if (request.socket != nullptr) {
      request.socket->write(
          PJ::mcp::httpResponse(status, body.is_null() ? QByteArray() : QByteArray::fromStdString(body.dump())));
      request.socket->disconnectFromHost();
    }
  }

 private:
  QTcpServer server_;
  std::vector<Request> requests_;
};

TEST_F(McpServerTest, ARelayedCallIsAnsweredAsThePublicClientTheRelayNames) {
  FakeRelay relay;
  ASSERT_TRUE(window_->connectMcpRelay(relay.url()));
  const FakeRelay::Request hello = relay.next("/link/hello");
  EXPECT_EQ(json::parse(hello.http.body.toStdString(), nullptr, false).value("protocol", 0), 1);
  // The secret travels in the header on every request, never in a path.
  EXPECT_EQ(hello.http.path, "/link/hello");
  EXPECT_EQ(hello.http.headers.value("x-pj-link"), "s3cret");
  FakeRelay::answer(hello, 200, {{"id", "tab-1"}});

  const FakeRelay::Request poll = relay.next("/link/next");
  EXPECT_EQ(poll.http.path, "/link/next?id=tab-1");
  EXPECT_EQ(poll.http.headers.value("x-pj-link"), "s3cret");
  FakeRelay::answer(
      poll, 200, {{"seq", 7}, {"client", "claude-code"}, {"message", toolsCall("get_status", json::object())}});

  const FakeRelay::Request reply = relay.next("/link/reply");
  EXPECT_EQ(reply.http.path, "/link/reply?id=tab-1");
  EXPECT_EQ(reply.http.headers.value("x-pj-link"), "s3cret");
  const json body = json::parse(reply.http.body.toStdString(), nullptr, false);
  EXPECT_EQ(body.value("seq", 0), 7);
  const json content = body["response"]["result"].value("content", json::array());
  ASSERT_FALSE(content.empty()) << body.dump();
  const json status = json::parse(content[0].value("text", ""), nullptr, false);
  EXPECT_EQ(status.value("agent", ""), "agent-claude-code") << "owned by the client the relay names";
  FakeRelay::answer(reply, 204);
  // It keeps polling for the next message.
  FakeRelay::answer(relay.next("/link/next"), 204);
  FakeRelay::answer(relay.next("/link/next"), 204);
}

TEST_F(McpServerTest, ALinkForgottenByARestartedRelayIntroducesItselfAgain) {
  FakeRelay relay;
  ASSERT_TRUE(window_->connectMcpRelay(relay.url()));
  FakeRelay::answer(relay.next("/link/hello"), 200, {{"id", "old"}});
  FakeRelay::answer(relay.next("/link/next"), 404);
  FakeRelay::answer(relay.next("/link/hello"), 200, {{"id", "new"}});
  EXPECT_EQ(relay.next("/link/next").http.path, "/link/next?id=new");
}

/// A page whose relay has relayed a call that is still waiting.
class McpRelayLossTest : public McpServerTest {
 protected:
  /// Links the window to `relay` as page `id` and has it relay a call that waits for a threshold
  /// the mock data never reaches; returns once that call's job runs.
  void relayAWaitingCall(FakeRelay& relay, const char* id) {
    ASSERT_NE(loadMock(), 0);
    ASSERT_TRUE(window_->connectMcpRelay(relay.url()));
    FakeRelay::answer(relay.next("/link/hello"), 200, {{"id", id}});
    const json waiting = toolsCall(
        "wait_for", {{"series", "mock/file_data/value"},
                     {"comparison", ">"},
                     {"threshold", 1e9},
                     {"timeout_s", 600},
                     {"wait_s", 60}});
    FakeRelay::answer(relay.next("/link/next"), 200, {{"seq", 1}, {"client", "claude-code"}, {"message", waiting}});
    ASSERT_TRUE(pumpUntil([&] { return PJ::McpTestPeer::jobs(*server()) == 1; })) << "the relayed call never started";
  }
};

// One relay serves one agent session. A relay that forgot this page restarted: the calls its old
// session relayed can never be answered, so what waited on them stops, as when a desktop client
// hangs up.
TEST_F(McpRelayLossTest, ARestartedRelayEndsTheCallsItsOldSessionRelayed) {
  FakeRelay relay;
  ASSERT_NO_FATAL_FAILURE(relayAWaitingCall(relay, "old"));

  FakeRelay::answer(relay.next("/link/next"), 404);
  FakeRelay::answer(relay.next("/link/hello"), 200, {{"id", "new"}});
  EXPECT_TRUE(pumpUntil([&] { return PJ::McpTestPeer::jobs(*server()) == 0; }))
      << "the old session's call went on with nobody to answer";
}

// One failed poll may be a hiccup: the relay answers the next one and still remembers this page,
// so the calls it relayed go on.
TEST_F(McpRelayLossTest, AFailedPollAloneKeepsTheSession) {
  FakeRelay relay;
  ASSERT_NO_FATAL_FAILURE(relayAWaitingCall(relay, "tab"));
  // An error answer, not a dropped connection: Qt sends a GET again by itself when its connection
  // closes before any answer, and the page never hears of that.
  FakeRelay::answer(relay.next("/link/next"), 500);

  const FakeRelay::Request retried = relay.next("/link/next");
  EXPECT_EQ(retried.http.path, "/link/next?id=tab") << "the page introduced itself again";
  FakeRelay::answer(retried, 204);
  static_cast<void>(relay.next("/link/next"));  // the 204 was taken in: the page polls on
  EXPECT_EQ(PJ::McpTestPeer::jobs(*server()), 1U) << "one failed poll ended the session";
}

// A relay that stops answering is an agent session that ended.
TEST_F(McpRelayLossTest, ARelayThatWentAwayEndsTheCallsItRelayed) {
  auto relay = std::make_unique<FakeRelay>();
  ASSERT_NO_FATAL_FAILURE(relayAWaitingCall(*relay, "tab"));
  static_cast<void>(relay->next("/link/next"));  // the poll in flight dies with the relay

  relay.reset();
  EXPECT_TRUE(pumpUntil([&] { return PJ::McpTestPeer::jobs(*server()) == 0; }))
      << "the call went on after its relay was gone";
}

TEST_F(McpServerTest, OnlyALoopbackHttpRelayIsLinked) {
  EXPECT_FALSE(window_->connectMcpRelay(QUrl(u"http://example.com:7381"_s)));
  EXPECT_FALSE(window_->connectMcpRelay(QUrl(u"https://127.0.0.1:7381"_s)));
  EXPECT_FALSE(window_->connectMcpRelay(QUrl(u"http://127.0.0.1"_s)));  // no port
  EXPECT_TRUE(PJ::McpBrowserLink::acceptableRelay(QUrl(u"http://localhost:7381"_s)));
}

class McpEndpointTest : public McpServerTest {
 protected:
  McpEndpointTest() {
    open_public_ = false;
  }

  /// The "pj.mcp_endpoint.v1" service of `session`, as the plugin sees it.
  static PJ::sdk::McpEndpointHostView endpointOf(PJ::ToolboxPanelSession& session) {
    const auto view = PJ::sdk::ServiceRegistry(PJ::MainWindow::toolboxSessionServices(session))
                          .get<PJ::sdk::McpEndpointHostService>();
    EXPECT_TRUE(view.has_value());
    return view.value_or(PJ::sdk::McpEndpointHostView{});
  }

  /// Acquires `session`'s endpoint and points the harness at its server; returns the token.
  std::string acquire(PJ::ToolboxPanelSession& session) {
    const auto endpoint = endpointOf(session).acquire();
    EXPECT_TRUE(endpoint.has_value()) << (endpoint ? std::string() : endpoint.error());
    if (!endpoint) {
      return {};
    }
    port_ = server()->port();
    EXPECT_EQ(endpoint->url, "http://127.0.0.1:" + std::to_string(port_) + "/mcp");
    return endpoint->bearer_token;
  }

  static void release(PJ::ToolboxPanelSession& session) {
    endpointOf(session).release();
  }

  /// A toolbox session as launchToolbox builds it, with no plugin loaded, and its endpoint's token.
  struct Plugin {
    std::shared_ptr<PJ::ToolboxPanelSession> session;
    std::string token;
  };
  /// Builds toolbox `id`'s session and acquires its endpoint; the token is "" when either failed.
  Plugin launch(const QString& id) {
    Plugin plugin{.session = window_->buildAgentSession(id, id), .token = {}};
    EXPECT_NE(plugin.session, nullptr);
    if (plugin.session != nullptr) {
      plugin.token = acquire(*plugin.session);
    }
    return plugin;
  }

  /// The plot tab `tab` of `owner`, or null.
  [[nodiscard]] const PJ::PlotDocker* tabOf(const char* owner, const char* tab) const {
    return window_->pluginPlotTabs().ownedTab(QString::fromLatin1(owner), QString::fromLatin1(tab));
  }

  /// The first plot of `owner`'s plot tab `tab`, or null.
  [[nodiscard]] PJ::PlotWidget* plotOf(const char* owner, const char* tab) const {
    PJ::PlotDocker* docker = window_->pluginPlotTabs().ownedTab(QString::fromLatin1(owner), QString::fromLatin1(tab));
    PJ::DockWidget* dock = docker == nullptr || docker->plotCount() == 0 ? nullptr : docker->plotAt(0);
    return dock == nullptr ? nullptr : dock->plotWidget();
  }

  void createTab(const std::string& token, const std::string& tab) const {
    const auto [text, error] = result(callAs(token, "plot_tab", {{"action", "create"}, {"tab", tab}}));
    EXPECT_FALSE(error) << text;
  }
};

TEST_F(McpEndpointTest, APluginTokenActsAsThePluginWhateverTheClientClaims) {
  const Plugin plugin = launch(u"toolbox-mcp-a"_s);
  ASSERT_FALSE(plugin.token.empty());
  // A name in the bridge's header, then one in the request's _meta: neither picks the owner.
  const auto [text, error] =
      result(rpcAs(plugin.token, toolsCall("plot_tab", {{"action", "create"}, {"tab", "one"}}), "evil"));
  ASSERT_FALSE(error) << text;
  json message = toolsCall("plot_tab", {{"action", "create"}, {"tab", "two"}});
  message["params"]["_meta"] = {{"io.modelcontextprotocol/clientInfo", {{"name", "other"}}}};
  const auto [meta_text, meta_error] = result(rpcAs(plugin.token, message, ""));
  ASSERT_FALSE(meta_error) << meta_text;
  EXPECT_NE(tabOf("toolbox-mcp-a", "one"), nullptr);
  EXPECT_NE(tabOf("toolbox-mcp-a", "two"), nullptr);
  EXPECT_EQ(tabOf("agent-evil", "one"), nullptr);
  EXPECT_EQ(tabOf("agent-other", "two"), nullptr);
}

TEST_F(McpEndpointTest, APluginTokenServesTheAgentToolsOnly) {
  const Plugin plugin = launch(u"toolbox-mcp-a"_s);
  ASSERT_FALSE(plugin.token.empty());
  const Answer listed = rpcAs(plugin.token, {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}});
  const json tools = listed.body["result"]["tools"];
  // The agent tools, and the job tools that stop or wait on the plugin's own long calls.
  const std::set<std::string> job_tools = {"jobs_list", "job_wait", "job_kill"};
  ASSERT_EQ(tools.size(), PJ::mcp::agentTools().toMcpToolsList().size() + job_tools.size()) << listed.body.dump();
  for (const json& tool : tools) {
    const std::string name = tool.value("name", "");
    EXPECT_TRUE(PJ::mcp::agentTools().find(name) != nullptr || job_tools.contains(name)) << name;
  }
  EXPECT_TRUE(std::any_of(tools.begin(), tools.end(), [](const json& tool) { return tool["name"] == "report_status"; }))
      << "a plugin token has no get_status, so it keeps report_status";
  const auto [text, error] = result(callAs(plugin.token, "get_status", json::object()));
  EXPECT_TRUE(error);
  EXPECT_NE(text.find("unknown tool get_status"), std::string::npos) << text;
  const Answer init =
      rpcAs(plugin.token, {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", json::object()}});
  EXPECT_EQ(init.body["result"].value("instructions", "").find("get_status"), std::string::npos);
}

// Past the budget the instructions name the tool that lists the datasets, the one the caller's token has.
TEST_F(McpEndpointTest, TooManyDatasetsPointsEachTokenToItsOwnStatusTool) {
  const Plugin plugin = launch(u"toolbox-mcp-a"_s);
  ASSERT_FALSE(plugin.token.empty());
  openPublic();
  const json initialize = {{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", json::object()}};
  const std::string tail(110, 'x');  // cut at the name cap, within a Windows path
  std::string public_text;
  std::string plugin_text;
  for (int i = 0; i < 80 && plugin_text.find("datasets: ") == std::string::npos; ++i) {
    const QString name = QStringLiteral("%1_%2.mock").arg(i, 2, 10, QChar(u'0')).arg(QString::fromStdString(tail));
    ASSERT_FALSE(result(call("open_file", {{"path", pj_app_test::makeMockFile(data_, name).toStdString()}})).second);
    public_text = rpcAs(token_, initialize).body["result"].value("instructions", "");
    plugin_text = rpcAs(plugin.token, initialize).body["result"].value("instructions", "");
  }
  EXPECT_NE(plugin_text.find("datasets: report_status lists them."), std::string::npos) << plugin_text;
  EXPECT_NE(public_text.find("datasets: get_status lists them."), std::string::npos) << public_text;
}

TEST_F(McpEndpointTest, APluginEndpointIsNotAdvertisedAndOutlivesPublicAccess) {
  const Plugin plugin = launch(u"toolbox-mcp-a"_s);
  ASSERT_FALSE(plugin.token.empty());
  const QString discovery =
      QDir(PJ::mcp::instancesDir()).filePath(u"%1.json"_s.arg(QCoreApplication::applicationPid()));
  EXPECT_FALSE(window_->mcpPublicAccess());
  EXPECT_FALSE(QFile::exists(discovery));

  const quint16 endpoint_port = port_;
  ASSERT_NO_FATAL_FAILURE(openPublic());
  EXPECT_EQ(port_, endpoint_port);  // one server for both
  EXPECT_TRUE(QFile::exists(discovery));
  QFile file(discovery);
  ASSERT_TRUE(file.open(QIODevice::ReadOnly));
  EXPECT_FALSE(file.readAll().contains(QByteArray::fromStdString(plugin.token)));
  file.close();

  window_->closeMcpPublicAccess();
  EXPECT_FALSE(QFile::exists(discovery));
  EXPECT_EQ(callAs(token_, "get_status", json::object()).status, 401);
  const auto [text, error] = result(callAs(plugin.token, "list_topics", json::object()));
  EXPECT_FALSE(error) << text;
}

TEST_F(McpEndpointTest, AcquireHoldsOneTokenUntilReleaseRevokesIt) {
  const Plugin plugin = launch(u"toolbox-mcp-a"_s);
  const std::string& first = plugin.token;
  ASSERT_FALSE(first.empty());
  EXPECT_EQ(acquire(*plugin.session), first);
  release(*plugin.session);
  EXPECT_EQ(callAs(first, "list_topics", json::object()).status, 401);
  release(*plugin.session);  // idempotent

  const std::string second = acquire(*plugin.session);
  EXPECT_NE(second, first);
  EXPECT_EQ(callAs(first, "list_topics", json::object()).status, 401);
  const auto [text, error] = result(callAs(second, "list_topics", json::object()));
  EXPECT_FALSE(error) << text;
}

TEST_F(McpEndpointTest, TwoPluginsGetTheirOwnTokensAndOwners) {
  const Plugin a = launch(u"toolbox-mcp-a"_s);
  const Plugin b = launch(u"toolbox-mcp-b"_s);
  ASSERT_FALSE(a.token.empty());
  ASSERT_FALSE(b.token.empty());
  EXPECT_NE(a.token, b.token);
  createTab(a.token, "a_tab");
  createTab(b.token, "b_tab");
  EXPECT_NE(tabOf("toolbox-mcp-a", "a_tab"), nullptr);
  EXPECT_NE(tabOf("toolbox-mcp-b", "b_tab"), nullptr);
  EXPECT_EQ(tabOf("toolbox-mcp-a", "b_tab"), nullptr);
  EXPECT_EQ(tabOf("toolbox-mcp-b", "a_tab"), nullptr);
}

// plot_tab's zoom frames the tab it names and no other: not the caller's other tabs, not another caller's. A tab the
// caller does not have is refused with the ones it does.
TEST_F(McpEndpointTest, PlotTabZoomFramesOnlyTheNamedTab) {
  openPublic();
  ASSERT_NE(loadMock(), 0);
  const Plugin plugin = launch(u"toolbox-mcp-a"_s);
  ASSERT_FALSE(plugin.token.empty());
  const auto draw = [this](const std::string& token, const std::string& client, const std::string& tab) {
    for (const json& args :
         {json{{"action", "create"}, {"tab", tab}},
          json{{"action", "add"}, {"tab", tab}, {"curves", {"mock/file_data/value"}}}}) {
      const auto [text, error] = result(callAs(token, "plot_tab", args, client));
      EXPECT_FALSE(error) << text;
    }
  };
  draw(token_, "test", "a");
  draw(token_, "test", "b");
  draw(plugin.token, "", "c");
  const auto x_range = [this](const char* owner, const char* tab) {
    PJ::PlotDocker* docker = window_->pluginPlotTabs().ownedTab(QString::fromLatin1(owner), QString::fromLatin1(tab));
    PJ::DockWidget* dock = docker == nullptr || docker->plotCount() == 0 ? nullptr : docker->plotAt(0);
    PJ::PlotWidget* plot = dock == nullptr ? nullptr : dock->plotWidget();
    EXPECT_NE(plot, nullptr) << owner << "/" << tab;
    const QRectF rect = plot == nullptr ? QRectF() : plot->currentBoundingRect();
    return std::pair{rect.left(), rect.right()};
  };
  const auto expect_x_range = [&x_range](const char* owner, const char* tab, double start, double end) {
    const auto [left, right] = x_range(owner, tab);
    EXPECT_NEAR(left, start, 1e-9) << owner << "/" << tab;
    EXPECT_NEAR(right, end, 1e-9) << owner << "/" << tab;
  };
  const auto b_before = x_range("agent-test", "b");
  const auto c_before = x_range("toolbox-mcp-a", "c");

  const auto [zoomed, zoom_error] =
      result(call("plot_tab", {{"action", "zoom"}, {"tab", "a"}, {"start_s", 10.0}, {"end_s", 20.0}}));
  ASSERT_FALSE(zoom_error) << zoomed;
  expect_x_range("agent-test", "a", 10.0, 20.0);
  EXPECT_EQ(x_range("agent-test", "b"), b_before);
  EXPECT_EQ(x_range("toolbox-mcp-a", "c"), c_before);

  const auto [plugin_zoomed, plugin_zoom_error] =
      result(callAs(plugin.token, "plot_tab", {{"action", "zoom"}, {"tab", "c"}, {"start_s", 30.0}, {"end_s", 40.0}}));
  ASSERT_FALSE(plugin_zoom_error) << plugin_zoomed;
  expect_x_range("toolbox-mcp-a", "c", 30.0, 40.0);
  expect_x_range("agent-test", "a", 10.0, 20.0);

  const auto [refused, refused_error] = result(call("plot_tab", {{"action", "zoom"}, {"tab", "c"}}));
  EXPECT_TRUE(refused_error);
  EXPECT_NE(refused.find("a, b"), std::string::npos) << refused;
}

// A zoom range the axis cannot hold is refused and the plot keeps its window: a width that overflows Qwt's scale
// division, bounds beyond what the nanosecond time base can hold, a range so narrow the axis collapses. A range of
// epoch seconds still applies.
TEST_F(McpEndpointTest, PlotTabZoomRefusesARangeThatCannotBeDrawn) {
  openPublic();
  ASSERT_NE(loadMock(), 0);
  for (const json& args :
       {json{{"action", "create"}, {"tab", "a"}},
        json{{"action", "add"}, {"tab", "a"}, {"curves", {"mock/file_data/value"}}}}) {
    const auto [text, error] = result(call("plot_tab", args));
    ASSERT_FALSE(error) << text;
  }
  PJ::PlotDocker* docker = window_->pluginPlotTabs().ownedTab(u"agent-test"_s, u"a"_s);
  ASSERT_NE(docker, nullptr);
  PJ::PlotWidget* plot = docker->plotAt(0)->plotWidget();
  ASSERT_NE(plot, nullptr);
  const QRectF before = plot->currentBoundingRect();

  for (const auto& [start, end] :
       {std::pair{-1.7e308, 1.7e308}, std::pair{0.0, 1e10}, std::pair{-1.7976931348623157e308, 1e291},
        std::pair{0.0, 5e-324}}) {
    const auto [refused, refused_error] =
        result(call("plot_tab", {{"action", "zoom"}, {"tab", "a"}, {"start_s", start}, {"end_s", end}}));
    EXPECT_TRUE(refused_error) << start << ".." << end << ": " << refused;
    EXPECT_NE(refused.find("zoom range"), std::string::npos) << refused;
    EXPECT_EQ(plot->currentBoundingRect(), before) << start << ".." << end;
  }

  // The viewport service refuses non-finite values before they get here and the tool's JSON cannot carry them, so this
  // only guards the controller.
  const double inf = std::numeric_limits<double>::infinity();
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (const auto& [t0, t1] : {std::pair{0.0, inf}, std::pair{-inf, 0.0}, std::pair{nan, 1.0}, std::pair{0.0, nan}}) {
    EXPECT_FALSE(window_->pluginPlotTabs().zoomToTimeRange(u"agent-test"_s, t0, t1, u"a"_s).has_value())
        << t0 << ".." << t1;
    EXPECT_EQ(plot->currentBoundingRect(), before);
  }

  const auto [applied, applied_error] =
      result(call("plot_tab", {{"action", "zoom"}, {"tab", "a"}, {"start_s", 1.7e9}, {"end_s", 1.7e9 + 60.0}}));
  ASSERT_FALSE(applied_error) << applied;
  EXPECT_NEAR(plot->currentBoundingRect().left(), 1.7e9, 1e-3);
  EXPECT_NEAR(plot->currentBoundingRect().right(), 1.7e9 + 60.0, 1e-3);
}

// The first curve in a plot_tab frames the plot to its data: the empty plot's 0..1 window shows none of it (nothing at
// all for epoch-time series). A curve added to a plot that has curves leaves the view where the caller put it.
TEST_F(McpEndpointTest, PlotTabAddFitsAnEmptyPlotAndKeepsAZoomedOne) {
  openPublic();
  ASSERT_NE(loadMock(), 0);  // samples 100 ns apart: the data spans far less than the empty plot's 1 s
  const auto [created, create_error] = result(call("plot_tab", {{"action", "create"}, {"tab", "a"}}));
  ASSERT_FALSE(create_error) << created;
  const auto [added, add_error] =
      result(call("plot_tab", {{"action", "add"}, {"tab", "a"}, {"curves", {"mock/file_data/value"}}}));
  ASSERT_FALSE(add_error) << added;
  PJ::PlotWidget* plot = plotOf("agent-test", "a");  // the plot is built by the first curve
  ASSERT_NE(plot, nullptr);
  const QRectF fitted = plot->currentBoundingRect();
  EXPECT_GT(fitted.right(), fitted.left());
  EXPECT_LT(fitted.right() - fitted.left(), 1e-3) << "X is still the empty plot's 0..1";
  EXPECT_NEAR(fitted.left(), plot->maxZoomRect().left(), 1e-12);
  EXPECT_NEAR(fitted.right(), plot->maxZoomRect().right(), 1e-12);

  const auto [zoomed, zoom_error] =
      result(call("plot_tab", {{"action", "zoom"}, {"tab", "a"}, {"start_s", 10.0}, {"end_s", 20.0}}));
  ASSERT_FALSE(zoom_error) << zoomed;
  const auto [derived, derived_error] = result(call(
      "create_derived_series",
      {{"name", "tripled"}, {"inputs", {"mock/file_data/value"}}, {"expression", "value * 3"}}));
  ASSERT_FALSE(derived_error) << derived;
  const auto [more, more_error] = result(call(
      "plot_tab",
      {{"action", "add"}, {"tab", "a"}, {"curves", {json::parse(derived, nullptr, false).value("series", "")}}}));
  ASSERT_FALSE(more_error) << more;
  EXPECT_EQ(plot->curveList().size(), 2U) << "the second curve must have landed for the view to be tested";
  EXPECT_NEAR(plot->currentBoundingRect().left(), 10.0, 1e-9);
  EXPECT_NEAR(plot->currentBoundingRect().right(), 20.0, 1e-9);
}

// One call adding several curves to an empty tab frames all of them, not only the first: here the second dataset is
// shifted a thousand seconds from the first.
TEST_F(McpEndpointTest, PlotTabAddFramesEveryCurveOfTheCall) {
  openPublic();
  ASSERT_NE(loadMock(), 0);
  const auto [opened, open_error] =
      result(call("open_file", {{"path", pj_app_test::makeMockFile(data_, "b.mock").toStdString()}}));
  ASSERT_FALSE(open_error) << opened;
  const int second = json::parse(opened, nullptr, false).value("dataset_id", 0);
  ASSERT_NE(second, 0);
  window_->appSession().sessionManager().setDisplayOffset(
      static_cast<PJ::DatasetId>(second), PJ::DisplayOffset{PJ::Duration{-1'000'000'000'000}});

  const auto [created, create_error] = result(call("plot_tab", {{"action", "create"}, {"tab", "a"}}));
  ASSERT_FALSE(create_error) << created;
  const auto [added, add_error] = result(call(
      "plot_tab",
      {{"action", "add"}, {"tab", "a"}, {"curves", {"a.mock:mock/file_data/value", "b.mock:mock/file_data/value"}}}));
  ASSERT_FALSE(add_error) << added;
  PJ::PlotWidget* plot = plotOf("agent-test", "a");
  ASSERT_NE(plot, nullptr);
  ASSERT_EQ(plot->curveList().size(), 2U);
  const QRectF view = plot->currentBoundingRect();
  EXPECT_GT(view.right() - view.left(), 900.0) << "the view frames only the first curve";
  EXPECT_NEAR(view.left(), plot->maxZoomRect().left(), 1e-6);
  EXPECT_NEAR(view.right(), plot->maxZoomRect().right(), 1e-6);
}

TEST_F(McpEndpointTest, TearingDownTheSessionRevokesAndDropsItsEvaluation) {
  ASSERT_NO_FATAL_FAILURE(openPublic());
  ASSERT_NE(loadMock(), 0);
  Plugin plugin = launch(u"toolbox-mcp-a"_s);
  ASSERT_FALSE(plugin.token.empty());
  const std::unique_ptr<QTcpSocket> socket = request(
      toolsCall(
          "evaluate", {{"inputs", {"mock/file_data/value"}},
                       {"at_s", 0.0},
                       {"body", "return { y = 1 }"},
                       {"outputs", {"y:number"}}}),
      plugin.token, "assistant");
  ASSERT_TRUE(pumpUntil([&] { return PJ::McpTestPeer::deferred(*server()) == 1; }));
  EXPECT_FALSE(socket->readAll().contains("HTTP/1.1")) << "evaluate answered at once: nothing was deferred";
  plugin.session.reset();  // its evaluation releases into services that die right after
  EXPECT_EQ(PJ::McpTestPeer::deferred(*server()), 0U);
  EXPECT_EQ(exchange(*socket).responses, 0);
  EXPECT_EQ(callAs(plugin.token, "list_topics", json::object()).status, 401);
}

TEST_F(McpEndpointTest, ADeferredResultWhoseClientLeftIsDropped) {
  ASSERT_NO_FATAL_FAILURE(openPublic());
  const Plugin plugin = launch(u"toolbox-mcp-a"_s);
  ASSERT_FALSE(plugin.token.empty());
  PJ::McpServer& mcp = *server();
  for (const std::string& token : {token_, plugin.token}) {
    auto client = std::make_unique<QTcpSocket>();
    int resumes = 0;
    PJ::McpTestPeer::deferForever(mcp, QByteArray::fromStdString(token), client.get(), resumes);
    ASSERT_TRUE(pumpUntil([&] { return resumes >= 2; })) << token;
    client.reset();
    const int seen = resumes;
    static_cast<void>(pumpUntil([] { return false; }, 200));  // a few resume ticks
    EXPECT_EQ(PJ::McpTestPeer::deferred(mcp), 0U) << token;
    EXPECT_EQ(resumes, seen) << token;
  }
}

TEST_F(McpEndpointTest, TearingDownASessionWhileResumingDropsItsQueuedResultsBeforeItsServices) {
  Plugin a = launch(u"toolbox-mcp-a"_s);
  Plugin b = launch(u"toolbox-mcp-b"_s);
  Plugin c = launch(u"toolbox-mcp-c"_s);
  ASSERT_FALSE(a.token.empty());
  ASSERT_FALSE(b.token.empty());
  ASSERT_FALSE(c.token.empty());
  PJ::McpServer& mcp = *server();
  QTcpSocket client;  // stands for each caller's live connection
  // Set only while a session is being destroyed: its token is revoked first, its services after.
  bool tearing_down = false;
  const auto tear_down = [&tearing_down](Plugin& plugin) {
    tearing_down = true;
    plugin.session.reset();
    tearing_down = false;
  };
  struct Queued {
    int resumes = 0;
    bool dropped_in_teardown = false;
  };
  const auto queue = [&](const Plugin& plugin, Queued& queued) {
    const auto token = lifetimeToken([&queued, &tearing_down] { queued.dropped_in_teardown = tearing_down; });
    PJ::McpTestPeer::defer(
        mcp, QByteArray::fromStdString(plugin.token), &client,
        [&queued, token](PJ::agent_tools::ToolContext&) {
          ++queued.resumes;
          return PJ::agent_tools::ToolResult::success("ran");
        },
        [](const json&) { ADD_FAILURE() << "a revoked token's result was sent"; });
  };
  // a's continuation tears b's session down, a's reply c's; b and c are queued behind a.
  bool replied = false;
  PJ::McpTestPeer::defer(
      mcp, QByteArray::fromStdString(a.token), &client,
      [&](PJ::agent_tools::ToolContext&) {
        tear_down(b);
        return PJ::agent_tools::ToolResult::success("done");
      },
      [&](const json&) {
        replied = true;
        tear_down(c);
      });
  Queued queued_b;
  Queued queued_c;
  queue(b, queued_b);
  queue(c, queued_c);
  ASSERT_TRUE(pumpUntil([&replied] { return replied; }));
  static_cast<void>(pumpUntil([] { return false; }, 200));  // a few more resume ticks
  EXPECT_TRUE(queued_b.dropped_in_teardown) << "b's result outlived its token, into its services' death";
  EXPECT_TRUE(queued_c.dropped_in_teardown) << "c's result outlived its token, into its services' death";
  EXPECT_EQ(queued_b.resumes, 0);
  EXPECT_EQ(queued_c.resumes, 0);
  EXPECT_EQ(PJ::McpTestPeer::deferred(mcp), 0U);
}

TEST_F(McpEndpointTest, AFollowUpOfARevokedTokenIsNotQueued) {
  Plugin plugin = launch(u"toolbox-mcp-a"_s);
  ASSERT_FALSE(plugin.token.empty());
  PJ::McpServer& mcp = *server();
  QTcpSocket client;  // stands for the caller's live connection
  bool resumed = false;
  bool follow_up_dropped = false;
  int follow_up_resumes = 0;
  PJ::McpTestPeer::defer(
      mcp, QByteArray::fromStdString(plugin.token), &client,
      [&](PJ::agent_tools::ToolContext&) {
        resumed = true;
        release(*plugin.session);  // the plugin lets its endpoint go mid-call; its services stay
        return PJ::agent_tools::ToolResult::deferred([&follow_up_resumes, token = lifetimeToken([&follow_up_dropped] {
                                                                            follow_up_dropped = true;
                                                                          })](PJ::agent_tools::ToolContext&) {
          ++follow_up_resumes;
          return PJ::agent_tools::ToolResult::success("late");
        });
      },
      [](const json&) { ADD_FAILURE() << "a revoked token's result was sent"; });
  ASSERT_TRUE(pumpUntil([&resumed] { return resumed; }));
  EXPECT_TRUE(follow_up_dropped);
  EXPECT_EQ(PJ::McpTestPeer::deferred(mcp), 0U);
  static_cast<void>(pumpUntil([] { return false; }, 200));  // a few more resume ticks
  EXPECT_EQ(follow_up_resumes, 0);
}

TEST_F(McpEndpointTest, APluginSeesAndStopsOnlyItsOwnJobs) {
  ASSERT_NO_FATAL_FAILURE(openPublic());
  const Plugin a = launch(u"toolbox-mcp-a"_s);
  const Plugin b = launch(u"toolbox-mcp-b"_s);
  ASSERT_FALSE(a.token.empty());
  ASSERT_FALSE(b.token.empty());
  QTcpSocket client;
  int resumes = 0;
  PJ::McpTestPeer::deferForever(*server(), QByteArray::fromStdString(a.token), &client, resumes);
  const json mine = json::parse(result(callAs(a.token, "jobs_list", json::object())).first, nullptr, false);
  ASSERT_EQ(mine.size(), 1U) << mine.dump();
  const json id = mine[0]["job_id"];
  for (const std::string& other : {b.token, token_}) {
    EXPECT_EQ(result(callAs(other, "jobs_list", json::object())).first, "[]");
    for (const char* tool : {"job_wait", "job_kill"}) {
      const auto [text, error] = result(callAs(other, tool, {{"job_id", id}}));
      EXPECT_TRUE(error) << tool;
      EXPECT_NE(text.find("no such job"), std::string::npos) << text;
    }
    // Nor does another client's cancellation reach it.
    EXPECT_EQ(
        rpcAs(other, {{"jsonrpc", "2.0"}, {"method", "notifications/cancelled"}, {"params", {{"requestId", 1}}}})
            .status,
        202);
  }
  EXPECT_EQ(PJ::McpTestPeer::deferred(*server()), 1U) << "another client stopped the plugin's job";
}

TEST_F(McpEndpointTest, AnEndpointWhoseServerIsGoneReleasesSafely) {
  const Plugin plugin = launch(u"toolbox-mcp-a"_s);
  ASSERT_FALSE(plugin.token.empty());
  PJ::McpTestPeer::destroyServer(*window_);
  release(*plugin.session);
  release(*plugin.session);
}

}  // namespace
