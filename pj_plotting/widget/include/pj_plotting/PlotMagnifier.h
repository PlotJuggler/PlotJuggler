#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QPointF>
#include <QRectF>
#include <array>

#include "splot/interaction/magnifier.h"

namespace PJ {

class PlotMagnifier : public splot::Magnifier {
  Q_OBJECT
 public:
  enum AxisMode { kXAxis, kYAxis, kBothAxes };

  explicit PlotMagnifier(splot::PlotView* view);
  ~PlotMagnifier() override = default;

  void setAxisLimits(splot::PlotView::Axis axis, double lower, double upper);
  // When true, the X axis carries absolute time (seconds) and magnification is
  // clamped so the window never shrinks below the smallest non-degenerate window
  // an integer-nanosecond saved viewport can represent (plotting_detail::
  // ulpAwareMinTimeXWidthSec, ~2 ns, widened near epoch scale). Saved viewports
  // persist X as rounded integer nanoseconds, so a sub-floor window would round to
  // a degenerate (equal-edge) range and could not survive save/load; the clamp
  // keeps every reachable zoom above that floor. XY plots' X is a data value with
  // no such quantization, so leave this false for them.
  void setTimeXAxis(bool is_time) {
    x_is_time_ = is_time;
  }
  void widgetWheelEvent(QWheelEvent* event) override;
  void rescale(double factor) override {
    rescale(factor, default_mode_);
  }
  void setDefaultMode(AxisMode mode) {
    default_mode_ = mode;
  }
  void rescale(double factor, AxisMode axis);

 signals:
  void rescaled(QRectF rect);

 protected:
  void widgetMousePressEvent(QMouseEvent* event) override;

 private:
  QPointF invTransform(QPoint pos);

  // Indexed by splot::PlotView::Axis.
  std::array<double, 2> lower_bounds_;
  std::array<double, 2> upper_bounds_;
  QPointF mouse_position_;
  AxisMode default_mode_ = kBothAxes;
  bool x_is_time_ = false;
};

}  // namespace PJ
