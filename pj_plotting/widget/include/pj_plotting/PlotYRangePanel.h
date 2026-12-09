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

// "Y Range" section of the plot side panel: a Max and a Min row, each a checkbox that fixes that edge of the bound
// plot's Y axis (PlotWidgetBase::setYLimits) and the value it is fixed at. An unchecked row's field is disabled and
// shows the axis edge as it is now. Bind with setPlot(plot) / setPlot(nullptr); every call re-reads the plot, so a
// re-bind after a layout restore shows the restored limits.
class PlotYRangePanel : public QWidget {
  Q_OBJECT
 public:
  explicit PlotYRangePanel(QWidget* parent = nullptr);
  ~PlotYRangePanel() override;

  void setPlot(PlotWidget* plot);

 public slots:
  void onChromeMetricsChanged(const ChromeMetrics& metrics);

 signals:
  // Once per settled edit (a checkbox toggle, a scrubber's editingFinished), not per drag tick: an undo step.
  void limitsCommitted();

 private:
  // Shows the plot's limits, and the axis edges in the unfixed rows, without echoing back through apply().
  void syncFromPlot();
  void apply();

  std::unique_ptr<Ui::PlotYRangePanel> ui_;
  QPointer<PlotWidget> plot_;
  QMetaObject::Connection rect_connection_;
};

}  // namespace PJ
