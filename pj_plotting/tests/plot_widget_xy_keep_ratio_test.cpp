// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// An XY plot with "keep ratio" on fits each requested viewport to the canvas aspect ratio by widening one axis. A
// startup restore applies the saved range while the window still has a transient size; the resizes that follow must
// re-fit the saved range, not the already-widened view, or the zoom creeps outward on every save and restart.

#include <gtest/gtest.h>
#include <qwt_plot.h>
#include <qwt_plot_canvas.h>

#include <QApplication>
#include <QDomDocument>
#include <QRectF>
#include <array>
#include <string_view>

#include "pj_datastore/writer.hpp"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"
using namespace Qt::StringLiterals;

namespace {

constexpr PJ::Timestamp kNs = 1'000'000'000;

PJ::TopicId addScalarTopic(
    PJ::SessionManager& session, PJ::DatasetId dataset_id, std::string_view topic_name, std::array<double, 3> values) {
  PJ::DataWriter writer = session.dataEngine().createWriter();
  auto handle_or = writer.registerScalarSeries(dataset_id, topic_name, PJ::NumericType::kFloat64);
  EXPECT_TRUE(handle_or.has_value()) << handle_or.error();
  if (!handle_or.has_value()) {
    return 0;
  }
  for (int i = 0; i < 3; ++i) {
    writer.appendScalar(*handle_or, static_cast<PJ::Timestamp>(i + 1) * kNs, values[static_cast<std::size_t>(i)]);
  }
  EXPECT_FALSE(session.commitChunks(writer.flushAll()).empty());
  return handle_or->topic_id;
}

QString keyForTopic(PJ::CatalogModel& catalog, PJ::TopicId topic_id) {
  for (const auto& curve : catalog.curves()) {
    if (const auto descriptor = catalog.curveDescriptor(curve.name); descriptor && descriptor->topic_id == topic_id) {
      return curve.name;
    }
  }
  return {};
}

void resizeAndSettle(QWidget& widget, int width, int height) {
  widget.resize(width, height);
  QApplication::processEvents();
}

// The zoom-out extent of an XY plot keeping its ratio has the canvas shape, so the wheel-out clamp and Zoom Out frame
// the data without skewing it.
void expectCanvasShape(PJ::PlotWidget& plot) {
  const QRectF extent = plot.maxZoomRect().normalized();
  const QSizeF area = plot.findChild<QwtPlot*>()->canvas()->contentsRect().size();
  EXPECT_NEAR(extent.width() / extent.height(), area.width() / area.height(), 0.01 * area.width() / area.height())
      << "the zoom-out extent does not have the canvas shape " << area.width() << "x" << area.height();
}

void expectSavedRange(const QDomElement& plot_element, double left, double right, double bottom, double top) {
  const QDomElement range = plot_element.firstChildElement(u"range"_s);
  ASSERT_FALSE(range.isNull());
  EXPECT_DOUBLE_EQ(range.attribute(u"left"_s).toDouble(), left);
  EXPECT_DOUBLE_EQ(range.attribute(u"right"_s).toDouble(), right);
  EXPECT_DOUBLE_EQ(range.attribute(u"bottom"_s).toDouble(), bottom);
  EXPECT_DOUBLE_EQ(range.attribute(u"top"_s).toDouble(), top);
}

void expectSameRect(const QRectF& actual, const QRectF& expected) {
  const double tolerance = 1e-6 * expected.width();
  EXPECT_NEAR(actual.left(), expected.left(), tolerance);
  EXPECT_NEAR(actual.right(), expected.right(), tolerance);
  EXPECT_NEAR(actual.top(), expected.top(), tolerance);
  EXPECT_NEAR(actual.bottom(), expected.bottom(), tolerance);
}

}  // namespace

// Save at the final window size, restore while the window is square, then grow it back: the range is the saved one.
TEST(PlotWidgetXyKeepRatio, StartupRestoreAtTransientSizeKeepsSavedRange) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  auto dataset = session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  const QString key_x = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/x", {-1.0, 0.0, 1.0}));
  const QString key_y = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/y", {-1.0, 0.5, 1.0}));
  ASSERT_FALSE(key_x.isEmpty());
  ASSERT_FALSE(key_y.isEmpty());

  PJ::PlotWidget plot(&session, &catalog);
  plot.setModeXY(true);
  plot.setKeepRatioXY(true);
  ASSERT_NE(plot.addCurveXY(key_x, key_y, u"y vs x"_s), nullptr);
  resizeAndSettle(plot, 900, 600);
  plot.show();
  QApplication::processEvents();
  plot.setZoomRectangle(QRectF(QPointF(-3.463, 2.305), QPointF(2.704, -1.917)), /*emit_signal=*/false);
  const QRectF saved = plot.currentBoundingRect();

  QDomDocument doc;
  QDomElement plot_element = plot.xmlSaveState(doc);
  plot.stampLiveCurveKeys(plot_element);

  resizeAndSettle(plot, 600, 600);
  ASSERT_TRUE(plot.xmlLoadState(plot_element));
  plot.setKeepRatioXY(true);  // the shell re-applies its global toggles to every restored plot
  resizeAndSettle(plot, 900, 600);

  expectSameRect(plot.currentBoundingRect(), saved);
}

// Narrowing and widening the window back is not a zoom gesture: the view returns to what it was.
TEST(PlotWidgetXyKeepRatio, ResizeRoundTripKeepsRange) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  auto dataset = session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  const QString key_x = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/x", {-1.0, 0.0, 1.0}));
  const QString key_y = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/y", {-1.0, 0.5, 1.0}));
  ASSERT_FALSE(key_x.isEmpty());
  ASSERT_FALSE(key_y.isEmpty());

  PJ::PlotWidget plot(&session, &catalog);
  plot.setModeXY(true);
  plot.setKeepRatioXY(true);
  ASSERT_NE(plot.addCurveXY(key_x, key_y, u"y vs x"_s), nullptr);
  resizeAndSettle(plot, 900, 600);
  plot.show();
  QApplication::processEvents();
  plot.setZoomRectangle(QRectF(QPointF(-3.0, 2.0), QPointF(3.0, -2.0)), /*emit_signal=*/false);
  const QRectF before = plot.currentBoundingRect();

  resizeAndSettle(plot, 600, 600);
  resizeAndSettle(plot, 900, 600);

  expectSameRect(plot.currentBoundingRect(), before);
}

// The fit widens one axis and so changes its tick labels, the axis width and the canvas it was measured on. A requested
// view near a tick-step boundary alternates between two label widths (wider labels push the range past the boundary to
// a coarser step, whose narrower labels bring it back), so the fit has no fixed point. Whatever the requested view, the
// shown range has the canvas shape, and a resize round trip ends where it started.
TEST(PlotWidgetXyKeepRatio, FitMatchesTheCanvasAcrossATickStepBoundary) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  auto dataset = session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  const QString key_x = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/x", {-1.0, 0.0, 1.0}));
  const QString key_y = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/y", {-1.0, 0.5, 1.0}));
  ASSERT_FALSE(key_x.isEmpty());
  ASSERT_FALSE(key_y.isEmpty());

  PJ::PlotWidget plot(&session, &catalog);
  plot.setModeXY(true);
  plot.setKeepRatioXY(true);
  ASSERT_NE(plot.addCurveXY(key_x, key_y, u"y vs x"_s), nullptr);
  resizeAndSettle(plot, 900, 600);
  plot.show();
  QApplication::processEvents();
  const auto* canvas = plot.findChild<QwtPlot*>()->canvas();

  // Half-widths whose fitted Y half-height sweeps across 2, where the tick step goes from 0.5 to 1.
  for (int step = 0; step <= 40; ++step) {
    const double half_width = 2.9 + (0.01 * step);
    SCOPED_TRACE(half_width);
    plot.setZoomRectangle(QRectF(QPointF(-half_width, 2.0), QPointF(half_width, -2.0)), /*emit_signal=*/false);
    const QRectF before = plot.currentBoundingRect();
    const QRectF shown = before.normalized();
    const QSizeF area = canvas->contentsRect().size();
    // Two pixels of canvas width: with the tick steps held, the end labels' overhang can still move the canvas by a
    // pixel between fits (1.5 px seen on Windows), which has no fixed point either. Before the fix it missed by 23 px.
    EXPECT_NEAR(shown.width() / shown.height(), area.width() / area.height(), 2.0 / area.height())
        << "the shown range does not have the canvas shape " << area.width() << "x" << area.height();

    resizeAndSettle(plot, 600, 600);
    resizeAndSettle(plot, 900, 600);
    expectSameRect(plot.currentBoundingRect(), before);
  }
}

// A layout stores the range the user asked for, not the axes widened to the canvas shape: a layout saved at one window
// shape and loaded at another would otherwise widen again on every save.
TEST(PlotWidgetXyKeepRatio, SaveStoresRequestedRangeAcrossWindowShapes) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  auto dataset = session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  const QString key_x = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/x", {-1.0, 0.0, 1.0}));
  const QString key_y = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/y", {-1.0, 0.5, 1.0}));
  ASSERT_FALSE(key_x.isEmpty());
  ASSERT_FALSE(key_y.isEmpty());

  PJ::PlotWidget plot(&session, &catalog);
  plot.setModeXY(true);
  plot.setKeepRatioXY(true);
  ASSERT_NE(plot.addCurveXY(key_x, key_y, u"y vs x"_s), nullptr);
  resizeAndSettle(plot, 900, 600);
  plot.show();
  QApplication::processEvents();
  plot.setZoomRectangle(QRectF(QPointF(-3.0, 2.0), QPointF(3.0, -2.0)), /*emit_signal=*/false);

  QDomDocument doc;
  QDomElement first_save = plot.xmlSaveState(doc);
  expectSavedRange(first_save, -3.0, 3.0, -2.0, 2.0);

  plot.stampLiveCurveKeys(first_save);
  resizeAndSettle(plot, 600, 600);
  ASSERT_TRUE(plot.xmlLoadState(first_save));
  plot.setKeepRatioXY(true);  // the shell re-applies its global toggles to every restored plot
  resizeAndSettle(plot, 600, 800);
  expectSavedRange(plot.xmlSaveState(doc), -3.0, 3.0, -2.0, 2.0);
}

// Turning keep-ratio on fits the zoom-out extent to the canvas, as a reset would.
TEST(PlotWidgetXyKeepRatio, ZoomOutExtentTakesTheCanvasShapeWhenKeepRatioTurnsOn) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  auto dataset = session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  const QString key_x = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/x", {-1.0, 0.0, 1.0}));
  const QString key_y = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/y", {-1.0, 0.5, 1.0}));

  PJ::PlotWidget plot(&session, &catalog);
  plot.setModeXY(true);
  ASSERT_NE(plot.addCurveXY(key_x, key_y, u"y vs x"_s), nullptr);
  resizeAndSettle(plot, 900, 600);
  plot.show();
  QApplication::processEvents();
  plot.zoomOut(/*emit_signal=*/false);

  plot.setKeepRatioXY(true);
  expectCanvasShape(plot);
}

// A resize changes the canvas shape and so the zoom-out extent.
TEST(PlotWidgetXyKeepRatio, ZoomOutExtentFollowsTheCanvasShapeAcrossAResize) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  auto dataset = session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  const QString key_x = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/x", {-1.0, 0.0, 1.0}));
  const QString key_y = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/y", {-1.0, 0.5, 1.0}));

  PJ::PlotWidget plot(&session, &catalog);
  plot.setModeXY(true);
  plot.setKeepRatioXY(true);
  ASSERT_NE(plot.addCurveXY(key_x, key_y, u"y vs x"_s), nullptr);
  resizeAndSettle(plot, 900, 600);
  plot.show();
  QApplication::processEvents();
  plot.zoomOut(/*emit_signal=*/false);
  expectCanvasShape(plot);

  resizeAndSettle(plot, 600, 900);
  expectCanvasShape(plot);
}
