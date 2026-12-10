// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QString>
#include <QWidget>
#include <memory>
#include <optional>

#include "pj_plotting/PlotWidgetBase.h"
#include "pj_widgets/ChromeMetrics.h"

class QButtonGroup;

namespace Ui {
class PlotConfigPanel;
}

namespace PJ {

class PlotWidget;

// Right-side-panel page for the focused plot: Curve Width and Curve Style (plot-level defaults the plot's curves
// inherit), the CurveEditor over its curves, and Y Range. The plot owns every value; the page reads it back on each
// bind and turns gestures into plot calls, each one undo step through the plot's undoableChange.
class PlotConfigPanel : public QWidget {
  Q_OBJECT
 public:
  explicit PlotConfigPanel(QWidget* parent = nullptr);
  ~PlotConfigPanel() override;

  // nullptr detaches; the width and style buttons disable. Re-binding the bound plot refreshes the curve rows: a
  // restore can change a colour, a visibility or the markers without a curve-list signal.
  void bindPlot(PlotWidget* plot);
  [[nodiscard]] PlotWidget* plot() const;

  // The checked Curve Width and Curve Style, which <right_panel_state> persists.
  [[nodiscard]] std::optional<LineWidth> checkedLineWidth() const;
  [[nodiscard]] std::optional<PlotWidgetBase::CurveStyle> checkedCurveStyle() const;
  // Check a button without emitting curveDefaultsChosen.
  void showLineWidth(LineWidth width);
  void showCurveStyle(PlotWidgetBase::CurveStyle style);

 signals:
  // A Curve Width or Curve Style click, after the plot took it.
  void curveDefaultsChosen();

 public slots:
  void onStylesheetChanged(QString theme);
  void onChromeMetricsChanged(const ChromeMetrics& metrics);

 private:
  std::unique_ptr<Ui::PlotConfigPanel> ui_;
  QButtonGroup* width_group_ = nullptr;
  QButtonGroup* style_group_ = nullptr;
};

}  // namespace PJ
