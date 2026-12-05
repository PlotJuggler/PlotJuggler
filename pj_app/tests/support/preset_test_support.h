#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Shared by the browser-preset GUI tests (remote_preset_replay_test,
// streaming_preset_test): the MainWindow state a preset load leaves behind, and
// the modal boxes (a picker prompt or a warning) it may show.

#include <QApplication>
#include <QByteArray>
#include <QDomDocument>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <algorithm>
#include <optional>
#include <vector>

#include "FileLoader.h"
#include "MainWindow.h"
#include "PendingDisplayBinder.h"
#include "SourceTimelineController.h"
#include "StreamingSourceManager.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/AppSession.h"

namespace PJ {

// Reaches the private MainWindow state the preset tests check.
class PresetTestPeer {
 public:
  using Workspace = MainWindow::CapturedWorkspace;

  [[nodiscard]] static AppSession& session(MainWindow& window) {
    return *window.session_;
  }
  [[nodiscard]] static FileLoader& fileLoader(MainWindow& window) {
    return *window.file_loader_;
  }
  [[nodiscard]] static StreamingSourceManager& streams(MainWindow& window) {
    return *window.streaming_manager_;
  }
  [[nodiscard]] static bool loadPending(const MainWindow& window) {
    return window.layout_selection_pending_;
  }
  [[nodiscard]] static Workspace capture(const MainWindow& window, SnapshotScope scope = SnapshotScope::kFull) {
    return window.captureWorkspace(scope);
  }
  // As --layout opens it, or as File → Load Layout does when `interactive` (which asks
  // before reloading or starting the layout's sources).
  static void loadLayoutFile(MainWindow& window, const QString& path, bool interactive = false) {
    window.loadLayoutFromPath(
        path, interactive ? MainWindow::LayoutLoadInteractivity::kInteractive
                          : MainWindow::LayoutLoadInteractivity::kAutomated);
  }
  // File → Save Layout, "Bind to this data source" as given.
  static void saveLayoutFile(MainWindow& window, const QString& path, bool include_data_source) {
    window.saveLayoutToPath(path, include_data_source);
  }
  // What File → Save Layout with Sources writes.
  [[nodiscard]] static std::optional<QDomDocument> sourceLayout(const MainWindow& window, QString& error) {
    return window.browserSourceLayoutDocument(error);
  }
  [[nodiscard]] static QString sideFilePrompt(const QString& name, const QString& source_path, int number, int total) {
    return MainWindow::browserReplaySideFilePrompt(name, source_path, number, total);
  }
  // The undo/redo snapshot of the live workspace.
  [[nodiscard]] static QByteArray liveState(const MainWindow& window) {
    return window.xmlSaveState().toByteArray(2);
  }
  // Where `restored` differs from the history state `target`, as the runtime audit of an undo judges it.
  [[nodiscard]] static QStringList historyDifferences(
      const MainWindow& window, const Workspace& target, const Workspace& restored) {
    return window.historyRestoreDifferences(target, restored);
  }
  // The newest undo state: once a change is recorded, the workspace as it is now.
  [[nodiscard]] static std::optional<Workspace> historyTip(const MainWindow& window) {
    return window.undo_states_.empty() ? std::nullopt : std::optional<Workspace>(window.undo_states_.back());
  }
  // No undo step waits on the scene debounce or a plugin's history step.
  [[nodiscard]] static bool historySettled(const MainWindow& window) {
    return !window.scene_undo_debounce_.isActive() && !window.plugin_history_step_.isActive();
  }
  static void syncCustomTopicsPanel(MainWindow& window) {
    window.syncCustomTopicsPanel();
  }
  static void recordDiscreteState(MainWindow& window) {
    window.onUndoableChange(/*force_new_state=*/true);
  }
  static void undo(MainWindow& window) {
    window.onUndo();
  }
  static void redo(MainWindow& window) {
    window.onRedo();
  }
  // The curve drops and wires the binder holds for data that has not arrived.
  [[nodiscard]] static int pendingBindings(const MainWindow& window) {
    return window.pending_binder_ != nullptr ? window.pending_binder_->size() : 0;
  }
  // Whether derived entries a layout kept wait for their input.
  [[nodiscard]] static bool keepsDerivedEntries(const MainWindow& window) {
    return !window.kept_derived_.documentElement().firstChildElement().isNull();
  }
  [[nodiscard]] static std::size_t undoStates(const MainWindow& window) {
    return window.undo_states_.size();
  }
  [[nodiscard]] static std::size_t redoStates(const MainWindow& window) {
    return window.redo_states_.size();
  }
  // Whether an undo or redo state's layout holds `text`.
  [[nodiscard]] static bool historyMentions(const MainWindow& window, const QString& text) {
    const QByteArray needle = text.toUtf8();
    const auto holds = [&needle](const Workspace& state) { return state.xml.contains(needle); };
    return std::ranges::any_of(window.undo_states_, holds) || std::ranges::any_of(window.redo_states_, holds);
  }
  // How many undo states the history keeps: a step past it drops the oldest.
  [[nodiscard]] static constexpr std::size_t undoCapacity() {
    return MainWindow::kMaxUndoStates;
  }
  // The stream the playback transport follows (0 = none).
  [[nodiscard]] static DatasetId followedStream(const MainWindow& window) {
    return window.active_streaming_dataset_id_;
  }
  [[nodiscard]] static std::vector<DatasetId> timelineOrder(const MainWindow& window) {
    return window.source_timeline_controller_->currentTrackOrder();
  }
  // The plot whose saved id is `state_id`, or null.
  [[nodiscard]] static PlotWidget* plot(MainWindow& window, const QString& state_id) {
    PlotWidget* found = nullptr;
    window.forEachPlot([&found, &state_id](PlotWidget* plot) {
      if (plot->stateId() == state_id) {
        found = plot;
      }
    });
    return found;
  }
  [[nodiscard]] static int curveCount(MainWindow& window) {
    return static_cast<int>(curveKeys(window).size());
  }
  // The catalog keys of every plotted curve; distinct keys are distinct series.
  [[nodiscard]] static QStringList curveKeys(MainWindow& window) {
    QStringList keys;
    window.forEachPlot([&keys](PlotWidget* plot) {
      for (const auto& curve : plot->curveList()) {
        keys.push_back(curve.source_name);
      }
    });
    return keys;
  }
};

}  // namespace PJ

namespace pj_app_test {

// The visible top-level modal boxes (a picker prompt or a warning).
[[nodiscard]] inline int visibleDialogs() {
  const QWidgetList widgets = QApplication::topLevelWidgets();
  return static_cast<int>(std::count_if(widgets.cbegin(), widgets.cend(), [](const QWidget* widget) {
    return widget->isModal() && widget->isVisible();
  }));
}

inline void closeDialogs() {
  for (QWidget* widget : QApplication::topLevelWidgets()) {
    if (widget->isModal() && widget->isVisible()) {
      widget->close();
    }
  }
}

}  // namespace pj_app_test
