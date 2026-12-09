// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Fixed Y edges (PlotWidgetBase::setYLimits): every auto-fit honours a fixed edge and lets the other follow the data,
// the layout keeps them in PJ3's <limitY>, and the side panel's Y Range rows drive them.

#include <gtest/gtest.h>

#include <QCheckBox>
#include <QDomDocument>
#include <QSignalSpy>

#include "pj_datastore/writer.hpp"
#include "pj_plotting/PlotWidget.h"
#include "pj_plotting/PlotYRangePanel.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"
#include "pj_widgets/DoubleScrubber.h"

using namespace Qt::StringLiterals;

namespace {

constexpr PJ::Timestamp kT0Ns = 1'600'000'000'000'000'000;
constexpr PJ::Timestamp kOneSecondNs = 1'000'000'000;
// Data spans [-2, 8]: the auto-fit adds a 2.5% margin, 0.25, on each side.
constexpr double kDataMin = -2.0;
constexpr double kDataMax = 8.0;
constexpr double kMargin = 0.25;

struct RampFixture {
  PJ::SessionManager session;
  PJ::CatalogModel catalog{&session};
  PJ::PlotWidget plot{&session, &catalog};

  RampFixture() {
    auto domain = session.dataEngine().createTimeDomain("run");
    EXPECT_TRUE(domain.has_value()) << domain.error();
    auto dataset =
        session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "run.mcap", .time_domain_id = *domain});
    EXPECT_TRUE(dataset.has_value()) << dataset.error();
    PJ::DataWriter writer = session.dataEngine().createWriter();
    auto handle = writer.registerScalarSeries(*dataset, "/ramp", PJ::NumericType::kFloat64);
    EXPECT_TRUE(handle.has_value()) << handle.error();
    writer.appendScalar(*handle, kT0Ns, kDataMin);
    writer.appendScalar(*handle, kT0Ns + kOneSecondNs, kDataMax);
    EXPECT_FALSE(session.commitChunks(writer.flushAll()).empty());
    for (const auto& curve : catalog.curves()) {
      if (const auto descriptor = catalog.curveDescriptor(curve.name);
          descriptor && descriptor->topic_id == handle->topic_id) {
        EXPECT_NE(plot.addCurve(curve.name), nullptr);
      }
    }
    plot.zoomOut(/*emit_signal=*/false);
  }
};

}  // namespace

// A fixed Max replaces the data's top in zoom out and in the zoom-out extent; Min keeps following the data. The extent
// follows the change with no announcement (pj_plotting invariant: zoomLimitInputs covers every input).
TEST(PlotWidgetYLimits, FixedMaxWinsAndMinFollowsTheData) {
  RampFixture fixture;
  ASSERT_NEAR(fixture.plot.maxZoomRect().top(), kDataMax + kMargin, 1e-9);

  fixture.plot.setYLimits({.min = std::nullopt, .max = 5.0});
  EXPECT_NEAR(fixture.plot.maxZoomRect().top(), 5.0, 1e-9);
  fixture.plot.zoomOut(/*emit_signal=*/false);
  const QRectF shown = fixture.plot.currentBoundingRect();
  EXPECT_NEAR(shown.top(), 5.0, 1e-9);
  EXPECT_NEAR(shown.bottom(), kDataMin - kMargin, 1e-9);

  fixture.plot.setYLimits({});
  EXPECT_NEAR(fixture.plot.maxZoomRect().top(), kDataMax + kMargin, 1e-9);
}

// A fixed edge beyond the data's other edge pulls that edge along, so the range never inverts.
TEST(PlotWidgetYLimits, FixedMinAboveTheDataCollapsesTheTopOntoIt) {
  RampFixture fixture;
  fixture.plot.setYLimits({.min = 20.0, .max = std::nullopt});
  const auto range = fixture.plot.getVisualizationRangeY(fixture.plot.getVisualizationRangeX());
  EXPECT_DOUBLE_EQ(range.min, 20.0);
  EXPECT_DOUBLE_EQ(range.max, 20.0);
}

// Save Layout writes <limitY> with only the fixed edges; Load Layout restores exactly them.
TEST(PlotWidgetYLimits, LayoutRoundTripKeepsOnlyTheFixedEdges) {
  RampFixture fixture;
  fixture.plot.setYLimits({.min = -0.125, .max = std::nullopt});
  QDomDocument doc;
  const QDomElement saved = fixture.plot.xmlSaveState(doc);
  const QDomElement limit = saved.firstChildElement(u"limitY"_s);
  ASSERT_FALSE(limit.isNull());
  EXPECT_FALSE(limit.hasAttribute(u"max"_s));

  PJ::PlotWidget reloaded{&fixture.session, &fixture.catalog};
  ASSERT_TRUE(reloaded.xmlLoadState(saved));
  EXPECT_EQ(reloaded.yLimits(), (PJ::PlotWidgetBase::YLimits{.min = -0.125, .max = std::nullopt}));

  fixture.plot.setYLimits({});
  QDomDocument cleared_doc;
  EXPECT_TRUE(fixture.plot.xmlSaveState(cleared_doc).firstChildElement(u"limitY"_s).isNull());
}

// A layout without <limitY> clears limits a plot had: undo restores a snapshot taken before they were set.
TEST(PlotWidgetYLimits, LoadingALayoutWithoutLimitsClearsThem) {
  RampFixture fixture;
  QDomDocument doc;
  const QDomElement before = fixture.plot.xmlSaveState(doc);
  fixture.plot.setYLimits({.min = 1.0, .max = 2.0});
  ASSERT_TRUE(fixture.plot.xmlLoadState(before));
  EXPECT_EQ(fixture.plot.yLimits(), PJ::PlotWidgetBase::YLimits{});
}

// Ticking Max fixes the top at the value its field shows (the axis top) and commits one undo step; unticking frees it.
TEST(PlotYRangePanel, MaxCheckboxFixesTheTopAndCommitsOnce) {
  RampFixture fixture;
  PJ::PlotYRangePanel panel;
  panel.setPlot(&fixture.plot);
  QSignalSpy committed(&panel, &PJ::PlotYRangePanel::limitsCommitted);
  auto* check_max = panel.findChild<QCheckBox*>(u"checkYMax"_s);
  auto* scrub_max = panel.findChild<PJ::DoubleScrubber*>(u"scrubYMax"_s);
  ASSERT_NE(check_max, nullptr);
  ASSERT_NE(scrub_max, nullptr);
  EXPECT_FALSE(scrub_max->isEnabled());
  EXPECT_NEAR(scrub_max->value(), kDataMax + kMargin, 1e-3);

  check_max->setChecked(true);
  EXPECT_EQ(committed.count(), 1);
  EXPECT_TRUE(scrub_max->isEnabled());
  ASSERT_TRUE(fixture.plot.yLimits().max.has_value());
  EXPECT_NEAR(*fixture.plot.yLimits().max, kDataMax + kMargin, 1e-3);

  scrub_max->setValue(4.0);
  EXPECT_NEAR(fixture.plot.currentBoundingRect().top(), 4.0, 1e-9);

  check_max->setChecked(false);
  EXPECT_FALSE(fixture.plot.yLimits().max.has_value());
  EXPECT_NEAR(fixture.plot.currentBoundingRect().top(), kDataMax + kMargin, 1e-9);
}

// Min at or above Max is not applied: the plot keeps its last valid limits.
TEST(PlotYRangePanel, InvertedPairIsNotApplied) {
  RampFixture fixture;
  PJ::PlotYRangePanel panel;
  panel.setPlot(&fixture.plot);
  panel.findChild<QCheckBox*>(u"checkYMax"_s)->setChecked(true);
  panel.findChild<PJ::DoubleScrubber*>(u"scrubYMax"_s)->setValue(3.0);
  panel.findChild<QCheckBox*>(u"checkYMin"_s)->setChecked(true);
  panel.findChild<PJ::DoubleScrubber*>(u"scrubYMin"_s)->setValue(3.5);
  EXPECT_EQ(fixture.plot.yLimits().max, 3.0);
  EXPECT_NE(fixture.plot.yLimits().min, 3.5);
}
