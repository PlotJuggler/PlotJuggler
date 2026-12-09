#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QPointer>
#include <QWidget>
#include <memory>

#include "pj_widgets/ChromeMetrics.h"

namespace Ui {
class PlotYRangePanel;
}

namespace PJ {

class PlotWidget;

// "Y Range" section of the plot side panel: a Min and a Max row, each a checkbox that fixes that edge of the bound
// plot's Y axis (PlotWidget::setYLimits) and the value it is fixed at. An unchecked row's field is disabled and follows
// the axis edge, so ticking it fixes the edge in view. The header's "Default limits" button (PJ3's "Default
// Limits") clears both. A toggle or a settled field edit is one undo step, through the
// plot's undoableChange. Bind with setPlot(plot) / setPlot(nullptr); every call re-reads the plot, so a re-bind after
// a layout restore shows the restored limits.
class PlotYRangePanel : public QWidget {
  Q_OBJECT
 public:
  explicit PlotYRangePanel(QWidget* parent = nullptr);
  ~PlotYRangePanel() override;

  void setPlot(PlotWidget* plot);

 public slots:
  void onChromeMetricsChanged(const ChromeMetrics& metrics);
  // Re-tints the header's "Default limits" icon to the new theme.
  void onStylesheetChanged(const QString& theme);

 private:
  // Shows the plot's limits, and the axis edges in the unfixed rows, without echoing back through apply().
  void syncFromPlot();
  // Sends the rows to the plot; true when it took new limits. A Min above Max is held back until `settled` (a drag
  // released, a typed value committed, a toggle), then the two swap.
  bool apply(bool settled);

  std::unique_ptr<Ui::PlotYRangePanel> ui_;
  QPointer<PlotWidget> plot_;
  QMetaObject::Connection axis_connection_;
};

}  // namespace PJ
