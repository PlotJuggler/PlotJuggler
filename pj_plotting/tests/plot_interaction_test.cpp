// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Zoom, pan, wheel and keys through the canvas event filters of a PlotWidgetBase, where the plot's own filter (the
// legend) and the interaction tools share the events.

#include <gtest/gtest.h>

#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QRhiWidget>
#include <QTest>
#include <QWheelEvent>
#include <memory>

#include "pj_plotting/PlotRhiCanvas.h"
#include "pj_plotting/PlotWidgetBase.h"

using namespace Qt::StringLiterals;

namespace {

class TestPlot final : public PJ::PlotWidgetBase {
 public:
  using PJ::PlotWidgetBase::applyRectToAxes;
  using PJ::PlotWidgetBase::PlotWidgetBase;
};

class PlotInteraction : public ::testing::Test {
 protected:
  void SetUp() override {
    // The raster canvas paints through QPainter, which lays out the legend entries.
    create(/*gpu_canvas=*/false);
  }

  void TearDown() override {
    plot_.reset();
    PJ::PlotWidgetBase::setGpuCanvasDisabledOverride(false);
  }

  void create(bool gpu_canvas) {
    PJ::PlotWidgetBase::setGpuCanvasDisabledOverride(!gpu_canvas);
    plot_ = std::make_unique<TestPlot>();
    curve_ = plot_->addCurve(u"ramp"_s, new PJ::PlotPointSeries({{0.0, 0.0}, {100.0, 100.0}}), Qt::red);
    plot_->resize(800, 400);
  }

  void show() {
    plot_->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(plot_.get()));
    setView(QRectF(40.0, 40.0, 10.0, 10.0));
  }

  void setView(const QRectF& view) {
    plot_->applyRectToAxes(view);
    plot_->replot();
  }

  [[nodiscard]] QWidget& canvas() {
    return *plot_->canvasWidget();
  }

  // Shown ranges, top() being the lower Y bound.
  [[nodiscard]] QRectF view() {
    const splot::ScaleMap x = plot_->scaleMap(splot::PlotView::X_AXIS);
    const splot::ScaleMap y = plot_->scaleMap(splot::PlotView::Y_AXIS);
    return {x.s1(), y.s1(), x.s2() - x.s1(), y.s2() - y.s1()};
  }

  void mouse(
      QEvent::Type type, QPoint pos, Qt::MouseButton button, Qt::MouseButtons buttons,
      Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QMouseEvent event(type, pos, canvas().mapToGlobal(QPointF(pos)), button, buttons, modifiers);
    QApplication::sendEvent(&canvas(), &event);
  }

  void drag(QPoint from, QPoint to, Qt::MouseButton button, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    mouse(QEvent::MouseButtonPress, from, button, button, modifiers);
    mouse(QEvent::MouseMove, (from + to) / 2, Qt::NoButton, button, modifiers);
    mouse(QEvent::MouseMove, to, Qt::NoButton, button, modifiers);
    mouse(QEvent::MouseButtonRelease, to, button, Qt::NoButton, modifiers);
  }

  void wheel(QPoint pos, int delta, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    wheelOn(canvas(), pos, delta, modifiers);
  }

  void wheelOn(QWidget& target, QPoint pos, int delta, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    QWheelEvent event(
        pos, target.mapToGlobal(QPointF(pos)), {}, QPoint(0, delta), Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
    QApplication::sendEvent(&target, &event);
  }

  void key(int key, Qt::KeyboardModifiers modifiers) {
    QKeyEvent event(QEvent::KeyPress, key, modifiers);
    QApplication::sendEvent(&canvas(), &event);
  }

  // The centre of the legend entry of the curve.
  [[nodiscard]] QPoint legendEntry() {
    canvas().repaint();  // computes the legend entry geometry
    const QRect entry = plot_->legendEntryRect(*curve_);
    EXPECT_FALSE(entry.isEmpty()) << "legend entry was not laid out";
    return entry.center();
  }

  void expectDragPans(Qt::MouseButton button, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
    const QRectF before = view();
    const QPoint center = canvas().rect().center();
    drag(center, center + QPoint(60, 0), button, modifiers);
    EXPECT_LT(view().left(), before.left()) << "the drag did not pan, button " << button;
    EXPECT_NEAR(view().width(), before.width(), 1e-9);
  }

  // A press on the legend toggles the curve and belongs to the legend alone, a drag away from it included. Ctrl+wheel
  // there resizes the legend. A wheel over the X axis zooms X alone and leaves the next wheel on the canvas zooming
  // both axes: the plot's filter resets the magnifier's mode before the magnifier sees the event.
  void expectLegendOwnsItsEvents() {
    const QRectF before = view();
    const bool visible = curve_->isVisible();
    const QPoint entry = legendEntry();
    drag(entry, QPoint(canvas().width() / 3, canvas().height() * 3 / 4), Qt::LeftButton);
    EXPECT_EQ(curve_->isVisible(), !visible) << "the legend click did not toggle the curve";
    EXPECT_EQ(view(), before) << "a drag from the legend zoomed";

    plot_->setLegendSize(9);
    wheel(legendEntry(), 120, Qt::ControlModifier);
    EXPECT_EQ(plot_->legendSize(), 10);

    const QRectF before_axis_wheel = view();
    QWidget& x_axis = *plot_->axisWidget(splot::PlotView::X_AXIS);
    wheelOn(x_axis, x_axis.rect().center(), 120);
    const QRectF before_wheel = view();
    EXPECT_LT(before_wheel.width(), before_axis_wheel.width());
    EXPECT_EQ(before_wheel.height(), before_axis_wheel.height());
    wheel(canvas().rect().center(), 120);
    EXPECT_LT(view().width(), before_wheel.width());
    EXPECT_LT(view().height(), before_wheel.height()) << "the wheel on the canvas kept the X-only mode of the axis";
  }

  void expectToolsWork() {
    setView(QRectF(40.0, 40.0, 10.0, 10.0));
    wheel(canvas().rect().center(), 120);
    EXPECT_LT(view().width(), 10.0) << "the wheel did not zoom";
    expectDragPans(Qt::MiddleButton);
    expectDragPans(Qt::LeftButton, Qt::ControlModifier);
    const QRectF before = view();
    const QPoint center = canvas().rect().center();
    drag(center - QPoint(100, 50), center + QPoint(100, 50), Qt::LeftButton);
    EXPECT_LT(view().width(), before.width() / 2.0) << "the left drag did not zoom";
  }

  std::unique_ptr<TestPlot> plot_;
  const PJ::PlotWidgetBase::CurveInfo* curve_ = nullptr;
};

TEST_F(PlotInteraction, LegendOwnsItsEvents) {
  show();
  expectLegendOwnsItsEvents();
}

TEST_F(PlotInteraction, LegendOwnsItsEventsAfterAPan) {
  show();
  expectDragPans(Qt::MiddleButton);
  expectLegendOwnsItsEvents();
}

TEST_F(PlotInteraction, LegendOwnsItsEventsAfterZoomIsEnabledAgain) {
  show();
  plot_->setZoomEnabled(false);
  plot_->setZoomEnabled(true);
  expectLegendOwnsItsEvents();
}

TEST_F(PlotInteraction, LeftDragShowsTheDrawnRectangle) {
  show();
  const splot::ScaleMap x = plot_->scaleMap(splot::PlotView::X_AXIS);
  const splot::ScaleMap y = plot_->scaleMap(splot::PlotView::Y_AXIS);
  const QPoint from(100, 60);
  const QPoint to(400, 200);
  drag(from, to, Qt::LeftButton);
  EXPECT_NEAR(view().left(), x.invTransform(from.x()), 1e-9);
  EXPECT_NEAR(view().right(), x.invTransform(to.x()), 1e-9);
  EXPECT_NEAR(view().top(), y.invTransform(to.y()), 1e-9);
  EXPECT_NEAR(view().bottom(), y.invTransform(from.y()), 1e-9);
}

// The clicks that walk Splot's zoom stack do nothing here: the right button opens the context menu, the middle one
// pans.
TEST_F(PlotInteraction, ButtonsDoNotWalkTheZoomStack) {
  show();
  drag(QPoint(100, 60), QPoint(400, 200), Qt::LeftButton);
  const QRectF zoomed = view();
  drag(QPoint(100, 60), QPoint(400, 200), Qt::LeftButton);
  ASSERT_LT(view().width(), zoomed.width());
  key(Qt::Key_Minus, Qt::NoModifier);  // in the middle of the stack, a step either way shows
  ASSERT_EQ(view(), zoomed);

  const QPoint center = canvas().rect().center();
  const auto expect_click_ignored = [&](Qt::MouseButton button, Qt::KeyboardModifiers modifiers) {
    mouse(QEvent::MouseButtonPress, center, button, button, modifiers);
    mouse(QEvent::MouseButtonRelease, center, button, Qt::NoButton, modifiers);
    EXPECT_EQ(view(), zoomed) << "button " << button << ", modifiers " << modifiers;
  };
  expect_click_ignored(Qt::MiddleButton, Qt::ShiftModifier);  // forward
  expect_click_ignored(Qt::MiddleButton, Qt::NoModifier);     // back
  expect_click_ignored(Qt::RightButton, Qt::NoModifier);      // to the base
}

TEST_F(PlotInteraction, SwapZoomPanExchangesTheLeftDrags) {
  show();
  const QPoint from(100, 60);
  const QPoint to(400, 200);
  drag(from, to, Qt::LeftButton, Qt::ControlModifier);
  EXPECT_NEAR(view().width(), 10.0, 1e-9) << "Ctrl+drag pans";
  EXPECT_LT(view().left(), 40.0);

  plot_->setSwapZoomPan(true);
  setView(QRectF(40.0, 40.0, 10.0, 10.0));
  drag(from, to, Qt::LeftButton);
  EXPECT_NEAR(view().width(), 10.0, 1e-9) << "a plain drag pans when swapped";
  EXPECT_LT(view().left(), 40.0);
  drag(from, to, Qt::LeftButton, Qt::ControlModifier);
  EXPECT_LT(view().width(), 10.0) << "Ctrl+drag zooms when swapped";
}

// The wheel zooms in away from the user; the keys act the other way round: Ctrl+Plus widens the view.
TEST_F(PlotInteraction, WheelAndKeyDirections) {
  show();
  const auto width_ratio = [this](const auto& act) {
    setView(QRectF(40.0, 40.0, 10.0, 10.0));
    act();
    EXPECT_NEAR(view().width(), view().height(), 1e-9);
    return view().width() / 10.0;
  };
  const QPoint center = canvas().rect().center();
  EXPECT_NEAR(width_ratio([&] { wheel(center, 120); }), 0.9, 1e-9);
  EXPECT_NEAR(width_ratio([&] { wheel(center, -120); }), 1.0 / 0.9, 1e-9);
  EXPECT_NEAR(width_ratio([&] { key(Qt::Key_Plus, Qt::ControlModifier); }), 1.0 / 0.9, 1e-9);
  EXPECT_NEAR(width_ratio([&] { key(Qt::Key_Minus, Qt::ControlModifier); }), 0.9, 1e-9);
}

TEST_F(PlotInteraction, ToolsAndFilterOrderSurviveTheRasterFallback) {
  create(/*gpu_canvas=*/true);
  auto* failed = qobject_cast<PJ::PlotRhiCanvas*>(&canvas());
  ASSERT_NE(failed, nullptr);
  emit failed->renderFailed();  // before the plot is shown: no GPU is needed
  ASSERT_TRUE(QTest::qWaitFor([this] { return qobject_cast<PJ::PlotRhiCanvas*>(&canvas()) == nullptr; }));
  show();
  expectToolsWork();
  expectLegendOwnsItsEvents();
}

}  // namespace
