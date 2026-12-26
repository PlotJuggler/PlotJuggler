// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The order of the steps inside one replot, which listeners rely on: an axis reads its new range before its range
// notification, both notifications precede the window the curves are told, the curves hold that window in
// beforeCanvasReplot() (the trackers sample them there), and the canvas is asked to paint after it.

#include <gtest/gtest.h>

#include <QApplication>
#include <QEvent>
#include <QMouseEvent>
#include <QPointF>
#include <QRectF>
#include <QTest>
#include <QWheelEvent>
#include <algorithm>
#include <cstddef>
#include <functional>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "pj_plotting/PlotSeries.h"
#include "pj_plotting/PlotWidget.h"

using namespace Qt::StringLiterals;

namespace {

struct Step {
  std::string name;
  QRectF view;    // currentBoundingRect() at that moment
  QRectF window;  // the last window the series was told
};

using Names = std::vector<std::string>;

// Reports every window it is told.
class LoggedSeries final : public PJ::PlotPointSeries {
 public:
  LoggedSeries(const QList<QPointF>& samples, std::function<void(const QRectF&)> on_window)
      : PJ::PlotPointSeries(samples), on_window_(std::move(on_window)) {}

  void setRectOfInterest(const QRectF& rect) override {
    on_window_(rect);
  }

 private:
  std::function<void(const QRectF&)> on_window_;
};

class LoggedPlot final : public PJ::PlotWidget {
 public:
  LoggedPlot() {
    connect(this, &PJ::PlotWidget::visibleXRangeChanged, this, [this] { flushPaintThenLog("x range"); });
    connect(this, &PJ::PlotWidget::visibleYRangeChanged, this, [this] { flushPaintThenLog("y range"); });
    auto* series = new LoggedSeries({{0.0, 0.0}, {50.0, 100.0}, {100.0, 0.0}}, [this](const QRectF& rect) {
      // A replot may tell the same window again: only a new one is a step.
      if (rect != window_) {
        flushPaint();
        window_ = rect;
        log("window");
      }
    });
    PJ::PlotWidgetBase::addCurve(u"triangle"_s, series, Qt::red);
  }

  // A step repeated in a row is one step: how often a replot repeats itself is not part of the contract.
  void log(const std::string& name) {
    Step step{.name = name, .view = currentBoundingRect(), .window = window_};
    if (!steps_.empty() && steps_.back().name == name) {
      steps_.back() = std::move(step);
    } else {
      steps_.push_back(std::move(step));
    }
  }

  // The steps since the last call, the paint they asked for included.
  std::vector<Step> takeSteps() {
    QApplication::processEvents();
    return std::exchange(steps_, {});
  }

  bool eventFilter(QObject* object, QEvent* event) override {
    if (object == canvasWidget() && event->type() == QEvent::Paint) {
      log("paint");
    }
    return PJ::PlotWidget::eventFilter(object, event);
  }

 protected:
  void beforeCanvasReplot() override {
    flushPaintThenLog("before canvas replot");
    PJ::PlotWidget::beforeCanvasReplot();
  }

 private:
  // Delivers the paint of a canvas already asked to update. Every step does it before it is logged, so a request is
  // logged between the steps it falls between, not when the event loop runs.
  void flushPaint() {
    QApplication::sendPostedEvents(window(), QEvent::UpdateRequest);
  }

  void flushPaintThenLog(const std::string& name) {
    flushPaint();
    log(name);
  }

  QRectF window_;
  std::vector<Step> steps_;
};

Names names(const std::vector<Step>& steps) {
  Names out;
  for (const Step& step : steps) {
    out.push_back(step.name);
  }
  return out;
}

const Names kViewChange{"y range", "x range", "window", "before canvas replot", "paint"};

class PlotReplotOrder : public ::testing::Test {
 protected:
  void SetUp() override {
    PJ::PlotWidgetBase::setGpuCanvasDisabledOverride(true);  // no GPU offscreen: the QRhi canvas cannot paint
    plot_ = std::make_unique<LoggedPlot>();
    plot_->resize(800, 400);
    plot_->show();
    ASSERT_TRUE(QTest::qWaitForWindowExposed(plot_.get()));
    plot_->setZoomRectangle(QRectF(QPointF(40.0, 60.0), QPointF(50.0, 40.0)), /*emit_signal=*/false);
    plot_->replot();
    plot_->takeSteps();
    before_ = plot_->currentBoundingRect();
  }

  void TearDown() override {
    plot_.reset();
    PJ::PlotWidgetBase::setGpuCanvasDisabledOverride(false);
  }

  // Each step sees the state the steps before it left: a notification its axis' new range, every later step the whole
  // new view, and the curves the window of that view.
  void expectEachStepSeesTheNewView(const std::vector<Step>& steps) {
    const QRectF after = plot_->currentBoundingRect();
    ASSERT_NE(after.left(), before_.left()) << "the view did not change";
    for (const Step& step : steps) {
      SCOPED_TRACE(step.name);
      if (step.name != "x range") {
        EXPECT_EQ(step.view.top(), after.top());
        EXPECT_EQ(step.view.bottom(), after.bottom());
      }
      if (step.name != "y range") {
        EXPECT_EQ(step.view.left(), after.left());
        EXPECT_EQ(step.view.right(), after.right());
      }
      // The window's top is its lower Y, the view's bottom.
      if (step.name == "x range") {
        EXPECT_NE(step.window.left(), after.left()) << "the curves were told the window before the notification";
      } else if (step.name == "y range") {
        EXPECT_NE(step.window.top(), after.bottom()) << "the curves were told the window before the notification";
      } else {
        EXPECT_NEAR(step.window.left(), after.left(), 1e-9);
        EXPECT_NEAR(step.window.right(), after.right(), 1e-9);
        EXPECT_NEAR(step.window.top(), after.bottom(), 1e-9);
        EXPECT_NEAR(step.window.bottom(), after.top(), 1e-9);
      }
    }
  }

  void mouse(QEvent::Type type, QPointF pos, Qt::MouseButton button, Qt::MouseButtons buttons) {
    QWidget* canvas = plot_->canvasWidget();
    QMouseEvent event(type, pos, canvas->mapToGlobal(pos), button, buttons, Qt::NoModifier);
    QApplication::sendEvent(canvas, &event);
  }

  std::unique_ptr<LoggedPlot> plot_;
  QRectF before_;
};

// setZoomRectangle() moves the axes and the curves' window at once and leaves the replot to the caller.
TEST_F(PlotReplotOrder, SetZoomRectangleThenReplot) {
  plot_->setZoomRectangle(QRectF(QPointF(10.0, 30.0), QPointF(20.0, 10.0)), /*emit_signal=*/false);
  plot_->log("replot");
  plot_->replot();
  const std::vector<Step> steps = plot_->takeSteps();
  EXPECT_EQ(names(steps), (Names{"y range", "x range", "window", "replot", "before canvas replot", "paint"}));
  expectEachStepSeesTheNewView(steps);
}

TEST_F(PlotReplotOrder, WheelZoom) {
  QWidget* canvas = plot_->canvasWidget();
  const QPointF center = canvas->rect().center();
  QWheelEvent wheel(
      center, canvas->mapToGlobal(center), {}, QPoint(0, 120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
  QApplication::sendEvent(canvas, &wheel);
  const std::vector<Step> steps = plot_->takeSteps();
  EXPECT_EQ(names(steps), kViewChange);
  expectEachStepSeesTheNewView(steps);
}

TEST_F(PlotReplotOrder, Pan) {
  const QPointF from = plot_->canvasWidget()->rect().center();
  const QPointF to = from + QPointF(60.0, 40.0);
  mouse(QEvent::MouseButtonPress, from, Qt::MiddleButton, Qt::MiddleButton);
  mouse(QEvent::MouseMove, to, Qt::NoButton, Qt::MiddleButton);
  plot_->takeSteps();  // the drag moves an image of the canvas, not the view
  ASSERT_EQ(plot_->currentBoundingRect(), before_);
  mouse(QEvent::MouseButtonRelease, to, Qt::MiddleButton, Qt::NoButton);
  std::vector<Step> steps = plot_->takeSteps();
  // Taking that image away uncovers the canvas, which repaints it before the view moves.
  ASSERT_FALSE(steps.empty());
  ASSERT_EQ(steps.front().name, "paint");
  steps.erase(steps.begin());
  EXPECT_EQ(names(steps), kViewChange);
  expectEachStepSeesTheNewView(steps);
}

// A resize that keeps the view only repaints the canvas.
TEST_F(PlotReplotOrder, ResizeOfATimePlot) {
  plot_->resize(700, 500);
  EXPECT_EQ(names(plot_->takeSteps()), (Names{"paint"}));
  EXPECT_EQ(plot_->currentBoundingRect(), before_);
}

// The keep-ratio fit of an XY plot moves the axes, in as many passes as the tick labels need, before one replot.
TEST_F(PlotReplotOrder, ResizeOfAnXYPlotKeepingItsRatio) {
  plot_->setModeXY(true);
  plot_->setKeepRatioXY(true);
  plot_->takeSteps();
  plot_->resize(500, 700);
  std::vector<Step> steps = plot_->takeSteps();
  const Names all = names(steps);
  EXPECT_EQ(std::count(all.begin(), all.end(), "before canvas replot"), 1);
  const Names replot{"window", "before canvas replot", "paint"};
  ASSERT_GT(steps.size(), replot.size());
  EXPECT_EQ(Names(all.end() - static_cast<std::ptrdiff_t>(replot.size()), all.end()), replot);
  // Keep the last pass, with the range notifications before its window: the earlier ones saw views the fit left.
  const auto is_range = [](const Step& step) { return step.name == "x range" || step.name == "y range"; };
  const auto last_window = steps.end() - static_cast<std::ptrdiff_t>(replot.size());
  auto last_pass = last_window;
  while (last_pass != steps.begin() && is_range(*std::prev(last_pass))) {
    --last_pass;
  }
  EXPECT_NE(last_pass, last_window) << "no range notification before the last window";
  steps.erase(steps.begin(), last_pass);
  expectEachStepSeesTheNewView(steps);
}

}  // namespace
