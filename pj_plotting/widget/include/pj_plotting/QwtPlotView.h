#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <qwt_plot.h>
#include <qwt_scale_map.h>

#include "splot/interaction/plot_view.h"

namespace PJ {

/// The bottom X and left Y axis of a QwtPlot, as Splot's interaction tools see them. Both scale engines must be linear:
/// splot::ScaleMap has no transformation. The plot must outlive the view, and the view the tools.
class QwtPlotView final : public splot::PlotView {
 public:
  explicit QwtPlotView(QwtPlot* plot) : plot_(plot) {}

  [[nodiscard]] QWidget* canvas() const override {
    return plot_->canvas();
  }
  [[nodiscard]] splot::ScaleMap scaleMap(Axis axis) const override {
    const QwtScaleMap source = plot_->canvasMap(axisId(axis));
    splot::ScaleMap map;
    map.setScaleInterval(source.s1(), source.s2());
    map.setPaintInterval(source.p1(), source.p2());
    return map;
  }
  void setRange(Axis axis, double v1, double v2) override {
    plot_->setAxisScale(axisId(axis), v1, v2);
  }
  [[nodiscard]] bool autoReplot() const override {
    return plot_->autoReplot();
  }
  void setAutoReplot(bool on) override {
    plot_->setAutoReplot(on);
  }
  void replot() override {
    plot_->replot();
  }

 private:
  [[nodiscard]] static QwtAxisId axisId(Axis axis) {
    return axis == X_AXIS ? QwtPlot::xBottom : QwtPlot::yLeft;
  }

  QwtPlot* plot_;
};

}  // namespace PJ
