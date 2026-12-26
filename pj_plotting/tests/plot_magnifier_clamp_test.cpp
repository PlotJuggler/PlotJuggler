// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The PlotMagnifier enforces a minimum on-screen X width of 2 ns on a TIME axis.
// Saved viewports persist X as rounded integer nanoseconds, so a window narrower
// than 2 ns would round to a degenerate (equal-edge) range that cannot survive
// save/load; the clamp keeps every reachable interactive zoom above that floor.
// An XY plot's X is a data value with no such quantization, so it is not clamped.

#include <gtest/gtest.h>

#include <QApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QRectF>
#include <QWheelEvent>
#include <QWidget>
#include <QtGlobal>
#include <array>
#include <cmath>

#include "pj_plotting/PlotMagnifier.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"

namespace {

// The span of an axis of `plot`.
double axisSpan(const PJ::PlotWidget& plot, splot::PlotView::Axis axis) {
  const splot::ScaleMap map = plot.scaleMap(axis);
  return map.s2() - map.s1();
}

// The PlotMagnifierKeys tests exercise the canvas event-filter chain, which also supplies the default zoom mode.
TEST(PlotMagnifierKeys, HeldAxisKeySurvivesTheCanvasWheelFilter) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  PJ::PlotWidget widget(&session, &catalog);
  widget.resize(800, 400);
  for (const auto key : {Qt::Key_X, Qt::Key_Y}) {
    widget.setZoomRectangle(QRectF(0.0, 0.0, 10.0, 10.0), /*emit_signal=*/false);
    widget.replot();
    QWidget* canvas = widget.canvasWidget();
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QApplication::sendEvent(canvas, &press);
    const QPointF pos(canvas->width() / 2.0, canvas->height() / 2.0);
    QWheelEvent wheel(
        pos, canvas->mapToGlobal(pos.toPoint()), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
        false);
    QApplication::sendEvent(canvas, &wheel);
    const double x_span = axisSpan(widget, splot::PlotView::X_AXIS);
    const double y_span = axisSpan(widget, splot::PlotView::Y_AXIS);
    if (key == Qt::Key_X) {
      EXPECT_NE(x_span, 10.0);
      EXPECT_DOUBLE_EQ(y_span, 10.0);
    } else {
      EXPECT_DOUBLE_EQ(x_span, 10.0);
      EXPECT_NE(y_span, 10.0);
    }
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    QApplication::sendEvent(canvas, &release);
  }
}

TEST(PlotMagnifierKeys, HoveredPlotUsesHeldKeyRegardlessOfFocusAndResetsAfterReleaseOrDeactivation) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  PJ::PlotWidget widget(&session, &catalog);
  widget.resize(800, 400);
  QLineEdit focused;
  QWidget* canvas = widget.canvasWidget();
  const auto wheel_and_expect = [&](bool zoom_x, bool zoom_y) {
    widget.setZoomRectangle(QRectF(0.0, 0.0, 10.0, 10.0), /*emit_signal=*/false);
    widget.replot();
    const QPointF pos(canvas->width() / 2.0, canvas->height() / 2.0);
    QWheelEvent wheel(
        pos, canvas->mapToGlobal(pos.toPoint()), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
        false);
    QApplication::sendEvent(canvas, &wheel);
    EXPECT_EQ(axisSpan(widget, splot::PlotView::X_AXIS) != 10.0, zoom_x);
    EXPECT_EQ(axisSpan(widget, splot::PlotView::Y_AXIS) != 10.0, zoom_y);
  };
  QKeyEvent press(QEvent::KeyPress, Qt::Key_X, Qt::NoModifier, QStringLiteral("x"));
  QApplication::sendEvent(&focused, &press);
  EXPECT_EQ(focused.text(), QStringLiteral("x"));
  wheel_and_expect(true, false);
  QKeyEvent repeat_release(QEvent::KeyRelease, Qt::Key_X, Qt::NoModifier, {}, true);
  QApplication::sendEvent(&focused, &repeat_release);
  wheel_and_expect(true, false);
  QKeyEvent release(QEvent::KeyRelease, Qt::Key_X, Qt::NoModifier);
  QApplication::sendEvent(&focused, &release);
  wheel_and_expect(true, true);
  QApplication::sendEvent(&focused, &press);
  QEvent deactivate(QEvent::ApplicationDeactivate);
  QApplication::sendEvent(qApp, &deactivate);
  wheel_and_expect(true, true);
  QKeyEvent cut(QEvent::KeyPress, Qt::Key_X, Qt::ControlModifier);
  QApplication::sendEvent(&focused, &cut);
  wheel_and_expect(true, true);
}

// A plot of two axes over a bare canvas: all a PlotMagnifier sees of one.
class CanvasView final : public splot::PlotView {
 public:
  CanvasView(double x1, double x2, double y1, double y2) {
    canvas_.resize(800, 400);
    maps_[X_AXIS].setPaintInterval(0.0, canvas_.width());
    maps_[Y_AXIS].setPaintInterval(canvas_.height(), 0.0);
    setRange(X_AXIS, x1, x2);
    setRange(Y_AXIS, y1, y2);
  }

  [[nodiscard]] QWidget* canvas() const override {
    return &canvas_;
  }
  [[nodiscard]] splot::ScaleMap scaleMap(Axis axis) const override {
    return maps_[axis];
  }
  void setRange(Axis axis, double v1, double v2) override {
    maps_[axis].setScaleInterval(v1, v2);
  }
  [[nodiscard]] bool autoReplot() const override {
    return false;
  }
  void setAutoReplot(bool /*on*/) override {}
  void replot() override {}

 private:
  mutable QWidget canvas_;
  std::array<splot::ScaleMap, 2> maps_;
};

// A plot whose canvas carries a PlotMagnifier, framed on a realistic ~1 s window
// (so the clamp's ns-domain floor is the interesting bound, not a
// coordinate-precision artifact).
struct MagnifierFixture {
  CanvasView view{0.0, 1.0, -1.0, 1.0};  // 1 s window
  PJ::PlotMagnifier magnifier{&view};

  void zoomX(double factor) {
    magnifier.rescale(factor, PJ::PlotMagnifier::kXAxis);
  }

  [[nodiscard]] double xWidth() const {
    const splot::ScaleMap map = view.scaleMap(splot::PlotView::X_AXIS);
    return std::abs(map.s2() - map.s1());
  }

  // Plant the zoom center at the axis midpoint by sending one wheel notch at the
  // canvas center (widgetWheelEvent sets mouse_position_ from that pixel).
  void plantMouseAtCenter() {
    QWidget* canvas = view.canvas();
    const QPointF pos(canvas->width() / 2.0, canvas->height() / 2.0);
    QWheelEvent event(
        pos, canvas->mapToGlobal(pos.toPoint()), QPoint(0, 0), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
        Qt::NoScrollPhase, false);
    QApplication::sendEvent(canvas, &event);
  }
};

}  // namespace

// A single huge zoom-in on a time axis stops at the 2 ns floor, never below it.
TEST(PlotMagnifierClamp, TimeAxisCannotZoomBelowTwoNanoseconds) {
  MagnifierFixture fixture;
  fixture.magnifier.setTimeXAxis(true);
  fixture.magnifier.setDefaultMode(PJ::PlotMagnifier::kXAxis);

  // Zoom in by 1e10x in one step: 1 s -> would be 1e-10 s (0.1 ns) without clamp.
  fixture.zoomX(1.0e10);

  const double width = fixture.xWidth();
  EXPECT_GE(width, 2.0e-9) << "time-axis X window must not shrink below 2 ns";
  // The clamp targets exactly the floor (not far above it) for this deep zoom.
  EXPECT_NEAR(width, 2.0e-9, 1e-12);
}

// Repeated aggressive zoom-ins stay pinned at the floor rather than accumulating
// below it -- the guard is a hard floor, not a one-shot.
TEST(PlotMagnifierClamp, RepeatedZoomStaysAtFloor) {
  MagnifierFixture fixture;
  fixture.magnifier.setTimeXAxis(true);
  fixture.magnifier.setDefaultMode(PJ::PlotMagnifier::kXAxis);

  for (int i = 0; i < 20; ++i) {
    fixture.zoomX(1000.0);
  }
  EXPECT_GE(fixture.xWidth(), 2.0e-9);
  EXPECT_NEAR(fixture.xWidth(), 2.0e-9, 1e-12);
}

// An XY plot's X is a value, not time: the floor does not apply, so a deep zoom
// takes the window well below 2 ns.
TEST(PlotMagnifierClamp, ValueAxisIsNotClamped) {
  MagnifierFixture fixture;
  fixture.magnifier.setTimeXAxis(false);
  fixture.magnifier.setDefaultMode(PJ::PlotMagnifier::kXAxis);

  fixture.zoomX(1.0e10);
  EXPECT_LT(fixture.xWidth(), 2.0e-9) << "a value X axis has no ns floor";
}

// A zoom box may leave the view past the end of the data. Wheel zooming there must keep a forward window: clamping
// its right edge to the data end alone would put it left of the left edge and fold the axis, and every later zoom
// would then start from that collapsed window.
TEST(PlotMagnifierClamp, WheelZoomBeyondTheDataKeepsAForwardWindow) {
  MagnifierFixture fixture;
  fixture.magnifier.setTimeXAxis(true);
  fixture.magnifier.setDefaultMode(PJ::PlotMagnifier::kXAxis);
  fixture.magnifier.setAxisLimits(splot::PlotView::X_AXIS, 0.0, 1.0);  // the data spans 0..1 s
  fixture.view.setRange(splot::PlotView::X_AXIS, 1.5, 3.0);            // the view lies after it

  fixture.plantMouseAtCenter();  // one notch in, centered at 2.25 s
  const splot::ScaleMap zoomed = fixture.view.scaleMap(splot::PlotView::X_AXIS);
  EXPECT_LT(zoomed.s1(), zoomed.s2()) << "the X axis folded";
  // One notch zooms in by the wheel factor (0.9): the window shrinks, and only by that much.
  EXPECT_NEAR(zoomed.s2() - zoomed.s1(), 1.5 * 0.9, 1e-6);

  fixture.zoomX(0.01);  // and zooming back out reaches the data again
  const splot::ScaleMap out = fixture.view.scaleMap(splot::PlotView::X_AXIS);
  EXPECT_LT(out.s1(), 1.0);
  EXPECT_LT(out.s1(), out.s2());
}

// Zooming OUT on a time axis is never affected by the floor.
TEST(PlotMagnifierClamp, ZoomOutUnaffectedByFloor) {
  MagnifierFixture fixture;
  fixture.magnifier.setTimeXAxis(true);
  fixture.magnifier.setDefaultMode(PJ::PlotMagnifier::kXAxis);

  fixture.zoomX(0.1);  // zoom out 10x
  EXPECT_GT(fixture.xWidth(), 1.0) << "zoom-out widens past the original 1 s window";
}

// The "Use time offset" toggle can be OFF, putting the time axis at wall-clock
// epoch scale (~1.6e9 s). A fixed 2 ns floor is not representable there -- a
// double's ULP at 1.6e9 s is ~2.4e-7 s -- so a fixed-floor clamp collapses the
// window to a single value. The ULP-aware floor must keep the edges distinct.
//
// The observable is the rescaled() signal's rect (the raw clamped edges). The zoom
// re-centers on the magnifier's mouse_position_, which defaults to (0,0); to keep
// the zoomed window AT epoch scale we drive a real wheel event whose canvas
// position maps to the axis midpoint (~1.6e9 s) before reading the emitted rect.
struct EpochMagnifierFixture {
  CanvasView view{1.6e9, 1.6e9 + 1.0, -1.0, 1.0};  // [1.6e9, 1.6e9+1] s
  PJ::PlotMagnifier magnifier{&view};
  QRectF last_rect;

  EpochMagnifierFixture() {
    QObject::connect(
        &magnifier, &PJ::PlotMagnifier::rescaled, view.canvas(), [this](const QRectF& rect) { last_rect = rect; });
  }

  // Plant the magnifier's zoom center at the axis midpoint (~1.6e9 s) by sending
  // one wheel notch at the canvas center -- widgetWheelEvent sets mouse_position_
  // from the invTransform of that pixel. A subsequent direct rescale() then zooms
  // AROUND epoch scale, which is what makes the ns floor's ULP-awareness matter.
  void zoomX(double factor) {
    magnifier.rescale(factor, PJ::PlotMagnifier::kXAxis);
  }

  void plantMouseAtCenter() {
    QWidget* canvas = view.canvas();
    const QPointF pos(canvas->width() / 2.0, canvas->height() / 2.0);
    QWheelEvent event(
        pos, canvas->mapToGlobal(pos.toPoint()), QPoint(0, 0), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
        Qt::NoScrollPhase, false);
    QApplication::sendEvent(canvas, &event);
  }
};

// A deep zoom at epoch scale must leave the two X edges as DISTINCT doubles. A
// fixed 2 ns floor collapses to a single value at 1.6e9 s (2 ns << ULP ~2.4e-7 s);
// the ULP-aware floor keeps them apart, so a saved viewport can round-trip.
TEST(PlotMagnifierClamp, EpochScaleZoomKeepsEdgesDistinct) {
  EpochMagnifierFixture fixture;
  fixture.magnifier.setTimeXAxis(true);
  fixture.magnifier.setDefaultMode(PJ::PlotMagnifier::kXAxis);

  fixture.plantMouseAtCenter();
  fixture.zoomX(1.0e12);  // zoom AROUND epoch scale; sub-ns window without a floor

  ASSERT_FALSE(fixture.last_rect.isNull()) << "the magnifier must have emitted at least one rescale";
  EXPECT_GT(fixture.last_rect.left(), 1.0e9) << "sanity: the window stayed at epoch scale";
  EXPECT_NE(fixture.last_rect.left(), fixture.last_rect.right())
      << "epoch-scale zoom must not collapse the clamped X edges to a single double";
  EXPECT_GT(fixture.last_rect.right() - fixture.last_rect.left(), 0.0);
}

// Axis limits are applied INSIDE the clamp, before the time-axis floor re-expands.
// A tight upper bound just above the zoom center must not be able to shave the
// window back below the floor: the clamped width still clears the ULP-aware floor.
TEST(PlotMagnifierClamp, BoundsCannotUndercutFloor) {
  MagnifierFixture fixture;
  QRectF last_rect;
  QObject::connect(
      &fixture.magnifier, &PJ::PlotMagnifier::rescaled, fixture.view.canvas(),
      [&last_rect](const QRectF& rect) { last_rect = rect; });
  fixture.magnifier.setTimeXAxis(true);
  fixture.magnifier.setDefaultMode(PJ::PlotMagnifier::kXAxis);
  // Zoom center at the axis midpoint (0.5), then cap the upper bound a hair ABOVE it
  // (0.5 + 1 ns). A naive clamp-then-bound ordering would widen the window to the 2 ns
  // floor around 0.5, then the min(v2, upper) would trim the right edge back to
  // 0.5 + 1 ns -- half the floor. Bounds-first keeps the clamped width intact.
  fixture.plantMouseAtCenter();
  fixture.magnifier.setAxisLimits(splot::PlotView::X_AXIS, -1.0, 0.5 + 1.0e-9);

  fixture.zoomX(1.0e10);

  // The clamp re-expands to ~2 ns; allow a hair of float noise from computing the edges at the 0.5 s offset scale. A
  // clamp-then-bound ordering would trim this to ~1 ns (half the floor), which this bound rejects.
  EXPECT_GT(last_rect.right() - last_rect.left(), 1.9e-9)
      << "a tight bound must not shave the clamped window below the 2 ns floor";
}
