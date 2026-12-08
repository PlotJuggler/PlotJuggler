// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The maximum zoom-out extent (PlotWidgetBase::maxZoomRect, which also feeds the
// magnifier's wheel-zoom-out clamp and the shell's linked zoom-out union) must
// track every input: the curve set, their visibility and per-dataset
// display-offset edits.
// A Source Timeline drag emits SessionManager::displayOffsetChanged(DatasetId);
// the plot deliberately keeps its CURRENT zoom so the curve slides in place, but
// the max zoom-out rect is view-independent data state and must follow the
// curves' new X extent. Without that refresh the max range freezes at the
// pre-drag union: after aligning two far-apart recordings the user can still
// zoom out to the huge stale range (and, dragging the other way, canNOT zoom
// out far enough to reach the moved curve).

#include <gtest/gtest.h>
#include <qwt_plot.h>

#include <QApplication>
#include <QDomDocument>
#include <QRectF>
#include <QWheelEvent>
#include <QtGlobal>
#include <string_view>

#include "pj_datastore/writer.hpp"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/Time.h"

using namespace Qt::StringLiterals;

namespace {

constexpr PJ::Timestamp kT0Ns = 1'600'000'000'000'000'000;  // ~2020 epoch, in ns
constexpr PJ::Timestamp kOneSecondNs = 1'000'000'000;
// Dataset B is recorded 100 s after dataset A — the "two MCAPs from different
// runs" gap the Source Timeline exists to align away.
constexpr PJ::Timestamp kGapNs = 100 * kOneSecondNs;

PJ::TopicId addScalarTopic(
    PJ::SessionManager& session, PJ::DatasetId dataset_id, std::string_view topic_name, PJ::Timestamp start_ns) {
  PJ::DataWriter writer = session.dataEngine().createWriter();
  auto handle = writer.registerScalarSeries(dataset_id, topic_name, PJ::NumericType::kFloat64);
  EXPECT_TRUE(handle.has_value()) << handle.error();
  if (!handle.has_value()) {
    return 0;
  }
  writer.appendScalar(*handle, start_ns, 1.0);
  writer.appendScalar(*handle, start_ns + kOneSecondNs, 2.0);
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

// One plot showing a curve from each of two datasets whose raw recordings sit
// kGapNs apart. Each dataset owns its TimeDomain (mirrors FileLoader), so the
// Source Timeline's per-source offset writes have somewhere to land.
struct TwoDatasetFixture {
  PJ::SessionManager session;
  PJ::CatalogModel catalog{&session};
  PJ::PlotWidget plot{&session, &catalog};
  PJ::DatasetId dataset_b = 0;

  TwoDatasetFixture() {
    const auto make_dataset = [this](const char* domain_name, const char* source_name) -> PJ::DatasetId {
      auto domain = session.dataEngine().createTimeDomain(domain_name);
      EXPECT_TRUE(domain.has_value()) << domain.error();
      auto dataset = session.dataEngine().createDataset(
          PJ::DatasetDescriptor{.source_name = source_name, .time_domain_id = *domain});
      EXPECT_TRUE(dataset.has_value()) << dataset.error();
      return *dataset;
    };

    const PJ::DatasetId dataset_a = make_dataset("run_a", "run_a.mcap");
    dataset_b = make_dataset("run_b", "run_b.mcap");
    const PJ::TopicId topic_a = addScalarTopic(session, dataset_a, "/pose/x", kT0Ns);
    const PJ::TopicId topic_b = addScalarTopic(session, dataset_b, "/pose/x", kT0Ns + kGapNs);

    EXPECT_NE(plot.addCurve(keyForTopic(catalog, topic_a)), nullptr);
    EXPECT_NE(plot.addCurve(keyForTopic(catalog, topic_b)), nullptr);
  }
};

}  // namespace

// A per-dataset offset edit (Timeline drag) must refresh maxZoomRect in BOTH
// directions: aligning B onto A shrinks the union [0, 101] -> [0, 1]; dragging B
// the other way grows it to [0, 201], which zoom-out must be able to reach.
TEST(PlotWidgetMaxZoomOffset, MaxZoomRectTracksPerDatasetOffsetChange) {
  TwoDatasetFixture fixture;
  fixture.session.setUseTimeOffset(true);  // display frame starts at A's first sample

  // Seed the max zoom area at the unaligned union: A at [0, 1], B at [100, 101].
  fixture.plot.zoomOut(/*emit_signal=*/false);
  ASSERT_NEAR(fixture.plot.maxZoomRect().left(), 0.0, 1e-6);
  ASSERT_NEAR(fixture.plot.maxZoomRect().right(), 100.0 + 1.0, 1e-6);

  // Timeline drag: align B's start onto A's (per-source shift = the raw gap).
  fixture.session.setDisplayOffset(fixture.dataset_b, PJ::DisplayOffset{PJ::Duration{kGapNs}});
  EXPECT_NEAR(fixture.plot.maxZoomRect().left(), 0.0, 1e-6);
  EXPECT_NEAR(fixture.plot.maxZoomRect().right(), 1.0, 1e-6) << "max zoom-out extent must shrink to the aligned union";

  // Drag B the other way: display [200, 201]. The max extent must grow so
  // zoom-out can reach the moved curve.
  fixture.session.setDisplayOffset(fixture.dataset_b, PJ::DisplayOffset{PJ::Duration{-kGapNs}});
  EXPECT_NEAR(fixture.plot.maxZoomRect().right(), 200.0 + 1.0, 1e-6)
      << "max zoom-out extent must grow to include the moved curve";
}

// A layout restore's zoom-out extent covers every curve, while the view frames the saved range.
TEST(PlotWidgetMaxZoomOffset, LayoutRestoreCoversEveryCurveAndKeepsTheSavedRange) {
  TwoDatasetFixture fixture;
  fixture.session.setUseTimeOffset(true);
  QString curves;
  for (const auto& info : fixture.plot.curveList()) {
    curves += u"<curve name=\"%1\" color=\"#1f77b4\" visible=\"true\"/>"_s.arg(info.source_name);
  }
  QDomDocument doc;
  ASSERT_TRUE(
      static_cast<bool>(doc.setContent(
          u"<plot mode=\"TimeSeries\" style=\"Lines\"><range bottom=\"0\" top=\"3\" left=\"0\" right=\"1\" "
          u"left_ns=\"%1\" right_ns=\"%2\" x_basis=\"absolute\"/>%3</plot>"_s.arg(kT0Ns)
              .arg(kT0Ns + kOneSecondNs)
              .arg(curves))));

  PJ::PlotWidget restored{&fixture.session, &fixture.catalog};
  ASSERT_TRUE(restored.xmlLoadState(doc.documentElement(), /*autozoom=*/true));

  ASSERT_EQ(restored.curveList().size(), 2U);
  EXPECT_NEAR(restored.maxZoomRect().left(), 0.0, 1e-6);
  EXPECT_NEAR(restored.maxZoomRect().right(), 100.0 + 1.0, 1e-6);
  EXPECT_NEAR(restored.currentBoundingRect().left(), 0.0, 1e-6);
  EXPECT_NEAR(restored.currentBoundingRect().right(), 1.0, 1e-6);
}

// Hiding a curve (the legend click, the curve editor, an MCP state change: all through setCurveVisible) takes it out of
// the zoom-out extent; the linked zoom-out reads maxZoomRect() for its union before it zooms any plot.
TEST(PlotWidgetMaxZoomOffset, HidingACurveDropsItFromTheZoomOutExtent) {
  TwoDatasetFixture fixture;
  fixture.session.setUseTimeOffset(true);
  fixture.plot.zoomOut(/*emit_signal=*/false);
  ASSERT_NEAR(fixture.plot.maxZoomRect().right(), 100.0 + 1.0, 1e-6);

  fixture.plot.setCurveVisible(fixture.plot.curveList().back().source_name, false);
  EXPECT_NEAR(fixture.plot.maxZoomRect().left(), 0.0, 1e-6);
  EXPECT_NEAR(fixture.plot.maxZoomRect().right(), 1.0, 1e-6) << "the hidden curve still widens the zoom-out extent";
}

// Showing a hidden curve widens the extent, so the wheel can zoom out far enough to reach it.
TEST(PlotWidgetMaxZoomOffset, ShowingAHiddenCurveWidensTheZoomOutExtent) {
  TwoDatasetFixture fixture;
  fixture.session.setUseTimeOffset(true);
  const QString far_curve = fixture.plot.curveList().back().source_name;
  fixture.plot.setCurveVisible(far_curve, false);
  fixture.plot.zoomOut(/*emit_signal=*/false);
  ASSERT_NEAR(fixture.plot.maxZoomRect().right(), 1.0, 1e-6);

  fixture.plot.setCurveVisible(far_curve, true);
  EXPECT_NEAR(fixture.plot.maxZoomRect().right(), 100.0 + 1.0, 1e-6) << "the shown curve is out of zoom-out reach";
}

// The wheel-out clamp follows a hide at the plot's next replot, with nothing reading maxZoomRect() in between: the
// mouse wheel cannot zoom out past the curves still shown.
TEST(PlotWidgetMaxZoomOffset, WheelOutStopsAtTheShownCurvesAfterAHide) {
  TwoDatasetFixture fixture;
  fixture.session.setUseTimeOffset(true);
  fixture.plot.resize(800, 400);
  fixture.plot.zoomOut(/*emit_signal=*/false);
  fixture.plot.setCurveVisible(fixture.plot.curveList().back().source_name, false);

  QWidget* canvas = fixture.plot.findChild<QwtPlot*>()->canvas();
  for (int notch = 0; notch < 5; ++notch) {
    const QPointF pos(canvas->width() / 2.0, canvas->height() / 2.0);
    QWheelEvent wheel(
        pos, canvas->mapToGlobal(pos.toPoint()), {}, QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase,
        false);
    QApplication::sendEvent(canvas, &wheel);
  }
  EXPECT_LE(fixture.plot.currentBoundingRect().right(), 1.0 + 1e-6) << "the wheel zoomed out to the hidden curve";
}
