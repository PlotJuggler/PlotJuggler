// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QPointer>
#include <QString>
#include <QWidget>
#include <optional>
#include <vector>

#include "pj_datastore/object_store.hpp"
#include "pj_widgets/LayerListView.h"

namespace PJ {

class SceneDockWidget;
class ConfigPanelHost;
class DualOptionsWidget;

// Right-side-panel page for the active scene dock: LayerListView and ConfigPanelHost over the SceneDockWidget base's
// accessors. The dock owns which layers exist, their order and visibility; each ISceneLayer owns its parameters; the
// panel only turns gestures into dock calls. The one 2D-specific control, the view rotation selector, shows only for a
// Scene2DDockWidget.
//
// The rows reconcile against the dock: when the page is shown, and once per event-loop turn after any of the dock's
// layer signals (a wake-up only: what changed is read back from layers()), the page compares the dock's rows with
// the ones it shows and applies only the difference. A path that changes the layers without its own signal is caught
// at the next wake-up or show. The Settings area is rebuilt only when the selected layer changes.
class Scene2DConfigPanel : public QWidget {
  Q_OBJECT
 public:
  explicit Scene2DConfigPanel(QWidget* parent = nullptr);
  ~Scene2DConfigPanel() override = default;

  // nullptr detaches. Safe to call repeatedly.
  void bindDock(SceneDockWidget* dock);

 public slots:
  // Re-tints the layer-list glyphs with the theme ink; MainWindow calls it on stylesheetChanged.
  void onStylesheetChanged(QString theme);

 protected:
  void showEvent(QShowEvent* event) override;

 private:
  void disconnectDock();
  [[nodiscard]] std::vector<LayerRow> dockRows() const;
  void scheduleReconcile();
  void reconcile();
  void updateConfigPane();
  // Called while the dock still holds the removed layer: the Settings widget it made must go before the layer does.
  void releaseSettingsOf(ObjectTopicId topic_id);
  void forgetDock();
  /// Mirrors the dock's rotation into the selector (restore/undo included).
  void syncRotation(int degrees);

  LayerListView* list_ = nullptr;
  QWidget* rotation_section_ = nullptr;
  DualOptionsWidget* rotation_ = nullptr;
  ConfigPanelHost* config_host_ = nullptr;
  QPointer<SceneDockWidget> dock_;
  QString theme_;
  std::vector<LayerRow> shown_rows_;
  // The layer whose settings the Settings area shows; nullopt when it shows none.
  std::optional<qint64> settings_for_;
  bool reconcile_scheduled_ = false;
};

}  // namespace PJ
