// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QString>
#include <QWidget>
#include <memory>

#include "pj_widgets/ChromeMetrics.h"

namespace Ui {
class StateTransitionsConfigPanel;
}

namespace PJ {

class StateTransitionsDockWidget;

// Right-side-panel page for the focused State Transitions strip: the CurveEditor over the strip's series. The strip
// owns them; the editor turns gestures into strip calls.
class StateTransitionsConfigPanel : public QWidget {
  Q_OBJECT
 public:
  explicit StateTransitionsConfigPanel(QWidget* parent = nullptr);
  ~StateTransitionsConfigPanel() override;

  // nullptr detaches. Safe to call repeatedly.
  void bindDock(StateTransitionsDockWidget* dock);

 public slots:
  void onStylesheetChanged(QString theme);
  void onChromeMetricsChanged(const ChromeMetrics& metrics);

 private:
  std::unique_ptr<Ui::StateTransitionsConfigPanel> ui_;
};

}  // namespace PJ
