// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Clicking a legend entry toggles only that curve's visibility: the user's
// current X/Y view must survive the click instead of snapping back to the full
// data range.

#include <gtest/gtest.h>

#include <QTest>
#include <string_view>

#include "pj_datastore/writer.hpp"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"

namespace {

PJ::TopicId addScalarTopic(PJ::SessionManager& session, PJ::DatasetId dataset_id, std::string_view topic_name) {
  PJ::DataWriter writer = session.dataEngine().createWriter();
  auto handle = writer.registerScalarSeries(dataset_id, topic_name, PJ::NumericType::kFloat64);
  EXPECT_TRUE(handle.has_value()) << (handle.has_value() ? "" : handle.error());
  if (!handle.has_value()) {
    return 0;
  }
  for (int i = 0; i <= 10; ++i) {
    writer.appendScalar(*handle, PJ::Timestamp{i} * 1'000'000'000, static_cast<double>(i));
  }
  EXPECT_FALSE(session.commitChunks(writer.flushAll()).empty());
  return handle->topic_id;
}

QString keyForTopic(PJ::CatalogModel& catalog, PJ::TopicId topic_id) {
  for (const auto& curve : catalog.curves()) {
    if (const auto descriptor = catalog.curveDescriptor(curve.name); descriptor && descriptor->topic_id == topic_id) {
      return curve.name;
    }
  }
  return {};
}

}  // namespace

TEST(PlotWidgetLegendToggle, TogglingCurveKeepsCurrentZoom) {
  // The raster canvas paints through QPainter, which lays out the legend entries.
  PJ::PlotWidgetBase::setGpuCanvasDisabledOverride(true);

  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  auto dataset = session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "run.csv"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  const QString key_a = keyForTopic(catalog, addScalarTopic(session, *dataset, "/a"));
  const QString key_b = keyForTopic(catalog, addScalarTopic(session, *dataset, "/b"));

  PJ::PlotWidget widget(&session, &catalog);
  ASSERT_NE(widget.addCurve(key_a), nullptr);
  ASSERT_NE(widget.addCurve(key_b), nullptr);
  widget.resize(800, 400);
  widget.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&widget));

  widget.setZoomRectangle(QRectF(QPointF(2.0, 1.0), QPointF(4.0, 5.0)), /*emit_signal=*/false);
  widget.replot();
  widget.canvasWidget()->repaint();  // computes the legend entry geometry

  const PJ::PlotWidgetBase::CurveInfo* curve_b = widget.curveFromTitle(key_b);
  ASSERT_NE(curve_b, nullptr);
  const QRect entry_rect = widget.legendEntryRect(*curve_b);
  ASSERT_FALSE(entry_rect.isEmpty()) << "legend entry was not laid out";

  const auto expect_view_unchanged = [&widget] {
    const splot::ScaleMap x = widget.scaleMap(splot::PlotView::X_AXIS);
    const splot::ScaleMap y = widget.scaleMap(splot::PlotView::Y_AXIS);
    EXPECT_DOUBLE_EQ(x.s1(), 2.0);
    EXPECT_DOUBLE_EQ(x.s2(), 4.0);
    EXPECT_DOUBLE_EQ(y.s1(), 1.0);
    EXPECT_DOUBLE_EQ(y.s2(), 5.0);
  };
  const QPoint entry = entry_rect.center();

  QTest::mouseClick(widget.canvasWidget(), Qt::LeftButton, Qt::NoModifier, entry);
  EXPECT_FALSE(curve_b->isVisible());
  expect_view_unchanged();

  QTest::mouseClick(widget.canvasWidget(), Qt::LeftButton, Qt::NoModifier, entry);
  EXPECT_TRUE(curve_b->isVisible());
  expect_view_unchanged();
}
