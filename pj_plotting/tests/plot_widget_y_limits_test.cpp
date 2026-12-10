// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Fixed Y edges (PlotWidgetBase::setYLimits): every auto-fit honours a fixed edge and lets the other follow the data,
// the layout keeps them in PJ3's <limitY>, and the side panel's Y Range rows drive them.

#include <gtest/gtest.h>

#include <QCheckBox>
#include <QDomDocument>
#include <QPushButton>
#include <QSignalSpy>
#include <limits>

#include "pj_datastore/writer.hpp"
#include "pj_plotting/PlotWidget.h"
#include "pj_plotting/PlotYRangePanel.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/XmlStateOptions.h"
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

// A fixed Max replaces the data's top at once (the plot re-fits Y itself), in zoom out and in the zoom-out extent; Min
// keeps following the data. The extent follows the change with no announcement (pj_plotting invariant:
// zoomLimitInputs covers every input).
TEST(PlotWidgetYLimits, FixedMaxWinsAndMinFollowsTheData) {
  RampFixture fixture;
  ASSERT_NEAR(fixture.plot.maxZoomRect().top(), kDataMax + kMargin, 1e-9);

  ASSERT_TRUE(fixture.plot.setYLimits({.min = std::nullopt, .max = 5.0}));
  EXPECT_NEAR(fixture.plot.maxZoomRect().top(), 5.0, 1e-9);
  EXPECT_NEAR(fixture.plot.currentBoundingRect().top(), 5.0, 1e-9);
  fixture.plot.zoomOut(/*emit_signal=*/false);
  const QRectF shown = fixture.plot.currentBoundingRect();
  EXPECT_NEAR(shown.top(), 5.0, 1e-9);
  EXPECT_NEAR(shown.bottom(), kDataMin - kMargin, 1e-9);

  ASSERT_TRUE(fixture.plot.setYLimits({}));
  EXPECT_NEAR(fixture.plot.maxZoomRect().top(), kDataMax + kMargin, 1e-9);
  EXPECT_NEAR(fixture.plot.currentBoundingRect().top(), kDataMax + kMargin, 1e-9);
}

// One fixed edge beyond all the data: the free edge sits a margin past it, so the axis keeps a height. A zero-height
// range gives Qwt an empty scale: a blank plot, and a layout saved without its <range>.
TEST(PlotWidgetYLimits, OneFixedEdgeBeyondTheDataKeepsTheAxisReadable) {
  RampFixture fixture;
  ASSERT_TRUE(fixture.plot.setYLimits({.min = 20.0, .max = std::nullopt}));
  const QRectF shown = fixture.plot.currentBoundingRect();
  EXPECT_DOUBLE_EQ(shown.bottom(), 20.0);
  EXPECT_GT(shown.top(), shown.bottom());

  ASSERT_TRUE(fixture.plot.setYLimits({.min = std::nullopt, .max = -50.0}));
  const auto range = fixture.plot.getVisualizationRangeY(fixture.plot.getVisualizationRangeX());
  EXPECT_DOUBLE_EQ(range.max, -50.0);
  EXPECT_LT(range.min, range.max);
}

// Both edges fixed: exactly those, whatever the data.
TEST(PlotWidgetYLimits, BothEdgesFixedAreTheRange) {
  RampFixture fixture;
  ASSERT_TRUE(fixture.plot.setYLimits({.min = -100.0, .max = 0.5}));
  const auto range = fixture.plot.getVisualizationRangeY(fixture.plot.getVisualizationRangeX());
  EXPECT_DOUBLE_EQ(range.min, -100.0);
  EXPECT_DOUBLE_EQ(range.max, 0.5);
}

// Min at or above Max, or a non-finite edge, is refused and the plot keeps its limits.
TEST(PlotWidgetYLimits, InvertedOrNonFiniteLimitsAreRefused) {
  RampFixture fixture;
  ASSERT_TRUE(fixture.plot.setYLimits({.min = 1.0, .max = std::nullopt}));
  const PJ::PlotWidgetBase::YLimits kept{.min = 1.0, .max = std::nullopt};
  EXPECT_FALSE(fixture.plot.setYLimits({.min = 5.0, .max = 1.0}));
  EXPECT_FALSE(fixture.plot.setYLimits({.min = 2.0, .max = 2.0}));
  EXPECT_FALSE(fixture.plot.setYLimits({.min = std::numeric_limits<double>::quiet_NaN(), .max = std::nullopt}));
  EXPECT_FALSE(fixture.plot.setYLimits({.min = std::nullopt, .max = std::numeric_limits<double>::infinity()}));
  EXPECT_EQ(fixture.plot.yLimits(), kept);
}

// A layout (or set_widget_state) carrying an inverted <limitY> loads with no limits, and the validator says why.
TEST(PlotWidgetYLimits, InvertedLimitYInALayoutLoadsNone) {
  RampFixture fixture;
  QDomDocument doc;
  QDomElement plot_element = fixture.plot.xmlSaveState(doc);
  QDomElement limit = doc.createElement(u"limitY"_s);
  limit.setAttribute(u"min"_s, u"5"_s);
  limit.setAttribute(u"max"_s, u"1"_s);
  plot_element.appendChild(limit);
  ASSERT_TRUE(fixture.plot.setYLimits({.min = -1.0, .max = std::nullopt}));

  ASSERT_TRUE(fixture.plot.xmlLoadState(plot_element));
  EXPECT_EQ(fixture.plot.yLimits(), PJ::PlotWidgetBase::YLimits{});

  PJ::XmlOptionsRecorder recorder;
  static_cast<void>(fixture.plot.xmlValidateState(plot_element));
  EXPECT_FALSE(recorder.firstRejection().isEmpty());
}

// Save Layout writes <limitY> with only the fixed edges; Load Layout restores exactly them.
TEST(PlotWidgetYLimits, LayoutRoundTripKeepsOnlyTheFixedEdges) {
  RampFixture fixture;
  ASSERT_TRUE(fixture.plot.setYLimits({.min = -0.125, .max = std::nullopt}));
  QDomDocument doc;
  const QDomElement saved = fixture.plot.xmlSaveState(doc);
  const QDomElement limit = saved.firstChildElement(u"limitY"_s);
  ASSERT_FALSE(limit.isNull());
  EXPECT_FALSE(limit.hasAttribute(u"max"_s));

  PJ::PlotWidget reloaded{&fixture.session, &fixture.catalog};
  ASSERT_TRUE(reloaded.xmlLoadState(saved));
  EXPECT_EQ(reloaded.yLimits(), (PJ::PlotWidgetBase::YLimits{.min = -0.125, .max = std::nullopt}));

  ASSERT_TRUE(fixture.plot.setYLimits({}));
  QDomDocument cleared_doc;
  EXPECT_TRUE(fixture.plot.xmlSaveState(cleared_doc).firstChildElement(u"limitY"_s).isNull());
}

// A layout without <limitY> clears limits a plot had: undo restores a snapshot taken before they were set.
TEST(PlotWidgetYLimits, LoadingALayoutWithoutLimitsClearsThem) {
  RampFixture fixture;
  QDomDocument doc;
  const QDomElement before = fixture.plot.xmlSaveState(doc);
  ASSERT_TRUE(fixture.plot.setYLimits({.min = 1.0, .max = 2.0}));
  ASSERT_TRUE(fixture.plot.xmlLoadState(before));
  EXPECT_EQ(fixture.plot.yLimits(), PJ::PlotWidgetBase::YLimits{});
}

namespace {

struct PanelFixture : RampFixture {
  PJ::PlotYRangePanel panel;
  QCheckBox* check_max = nullptr;
  QCheckBox* check_min = nullptr;
  PJ::DoubleScrubber* scrub_max = nullptr;
  PJ::DoubleScrubber* scrub_min = nullptr;

  PanelFixture() {
    panel.setPlot(&plot);
    check_max = panel.findChild<QCheckBox*>(u"checkYMax"_s);
    check_min = panel.findChild<QCheckBox*>(u"checkYMin"_s);
    scrub_max = panel.findChild<PJ::DoubleScrubber*>(u"scrubYMax"_s);
    scrub_min = panel.findChild<PJ::DoubleScrubber*>(u"scrubYMin"_s);
    EXPECT_TRUE(check_max != nullptr && check_min != nullptr && scrub_max != nullptr && scrub_min != nullptr);
  }
};

}  // namespace

// Ticking Max fixes the top at the axis top and records one undo step (the plot's undoableChange); unticking frees it.
TEST(PlotYRangePanel, MaxCheckboxFixesTheTopAndCommitsOnce) {
  PanelFixture fixture;
  QSignalSpy undo_steps(&fixture.plot, &PJ::PlotWidget::undoableChange);
  EXPECT_FALSE(fixture.scrub_max->isEnabled());
  EXPECT_NEAR(fixture.scrub_max->value(), kDataMax + kMargin, 1e-3);

  fixture.check_max->setChecked(true);
  EXPECT_EQ(undo_steps.count(), 1);
  EXPECT_TRUE(fixture.scrub_max->isEnabled());
  ASSERT_TRUE(fixture.plot.yLimits().max.has_value());
  EXPECT_NEAR(*fixture.plot.yLimits().max, kDataMax + kMargin, 1e-3);

  fixture.scrub_max->setValue(4.0);
  EXPECT_NEAR(fixture.plot.currentBoundingRect().top(), 4.0, 1e-9);

  fixture.check_max->setChecked(false);
  EXPECT_EQ(undo_steps.count(), 2);
  EXPECT_FALSE(fixture.plot.yLimits().max.has_value());
  EXPECT_NEAR(fixture.plot.currentBoundingRect().top(), kDataMax + kMargin, 1e-9);
}

// An unticked field follows the axis through a zoom that announces nothing (Zoom Out All, auto-zoom, streaming
// follow, any XY gesture), so ticking it fixes the edge the user sees.
TEST(PlotYRangePanel, UntickedFieldFollowsASilentZoom) {
  PanelFixture fixture;
  const QRectF view = fixture.plot.currentBoundingRect();
  fixture.plot.setZoomRectangle(QRectF(view.left(), -1.0, view.width(), 4.2), /*emit_signal=*/false);
  EXPECT_NEAR(fixture.scrub_max->value(), 3.2, 1e-9);
  fixture.check_max->setChecked(true);
  EXPECT_EQ(fixture.plot.yLimits().max, 3.2);
}

// A value beyond any small fixed bound (an epoch in ns) is shown and kept as it is.
TEST(PlotYRangePanel, HugeLimitIsShownUnclamped) {
  PanelFixture fixture;
  constexpr double kEpochNs = 1.7e18;
  ASSERT_TRUE(fixture.plot.setYLimits({.min = std::nullopt, .max = kEpochNs}));
  fixture.panel.setPlot(&fixture.plot);
  EXPECT_DOUBLE_EQ(fixture.scrub_max->value(), kEpochNs);
  fixture.check_min->setChecked(true);
  EXPECT_EQ(fixture.plot.yLimits().max, kEpochNs);
}

// Min committed above Max swaps the two (PJ3's rule); while the edit is unsettled (a drag tick) the pair waits.
TEST(PlotYRangePanel, MinAboveMaxSwapsOnceTheEditSettles) {
  PanelFixture fixture;
  fixture.check_max->setChecked(true);
  fixture.scrub_max->setValue(3.0);
  fixture.check_min->setChecked(true);
  const auto before = fixture.plot.yLimits();

  fixture.scrub_min->setValue(6.0);  // a drag tick
  EXPECT_EQ(fixture.plot.yLimits(), before);
  emit fixture.scrub_min->editingFinished();  // released or committed
  EXPECT_EQ(fixture.plot.yLimits(), (PJ::PlotWidgetBase::YLimits{.min = 3.0, .max = 6.0}));
  EXPECT_DOUBLE_EQ(fixture.scrub_min->value(), 3.0);
  EXPECT_DOUBLE_EQ(fixture.scrub_max->value(), 6.0);
}

// Ticking Min while its field shows a value above the fixed Max swaps too.
TEST(PlotYRangePanel, TickingMinAboveMaxSwaps) {
  PanelFixture fixture;
  fixture.check_max->setChecked(true);
  fixture.scrub_max->setValue(3.0);
  const QRectF view = fixture.plot.currentBoundingRect();
  fixture.plot.setZoomRectangle(QRectF(view.left(), 6.0, view.width(), 1.0), /*emit_signal=*/false);
  fixture.check_min->setChecked(true);
  EXPECT_EQ(fixture.plot.yLimits(), (PJ::PlotWidgetBase::YLimits{.min = 3.0, .max = 6.0}));
}

// Min equal to Max cannot swap into a range: refused, and the row shows what the plot kept.
TEST(PlotYRangePanel, MinEqualToMaxRevertsTheRow) {
  PanelFixture fixture;
  fixture.check_max->setChecked(true);
  fixture.scrub_max->setValue(3.0);
  const QRectF view = fixture.plot.currentBoundingRect();
  fixture.plot.setZoomRectangle(QRectF(view.left(), 3.0, view.width(), 1.0), /*emit_signal=*/false);
  fixture.check_min->setChecked(true);
  EXPECT_EQ(fixture.plot.yLimits(), (PJ::PlotWidgetBase::YLimits{.min = std::nullopt, .max = 3.0}));
  EXPECT_FALSE(fixture.check_min->isChecked());
  EXPECT_FALSE(fixture.scrub_min->isEnabled());
}

// Small magnitudes get enough decimals to read and to survive an Enter on the field's text.
TEST(PlotYRangePanel, DecimalsFollowTheSpan) {
  PanelFixture fixture;
  ASSERT_TRUE(fixture.plot.setYLimits({.min = 0.0, .max = 2e-4}));
  fixture.panel.setPlot(&fixture.plot);
  EXPECT_GE(fixture.scrub_max->decimals(), 6);
}

// "Default limits" (PJ3's "Default Limits"): both edges follow the data again, the rows untick, one undo step.
TEST(PlotYRangePanel, DefaultLimitsButtonClearsBothEdges) {
  PanelFixture fixture;
  ASSERT_TRUE(fixture.plot.setYLimits({.min = -1.0, .max = 3.0}));
  fixture.panel.setPlot(&fixture.plot);
  QSignalSpy undo_steps(&fixture.plot, &PJ::PlotWidget::undoableChange);
  auto* reset = fixture.panel.findChild<QPushButton*>(u"buttonYRangeDefault"_s);
  ASSERT_NE(reset, nullptr);

  reset->click();
  EXPECT_EQ(fixture.plot.yLimits(), PJ::PlotWidgetBase::YLimits{});
  EXPECT_EQ(undo_steps.count(), 1);
  EXPECT_FALSE(fixture.check_max->isChecked());
  EXPECT_FALSE(fixture.check_min->isChecked());
  EXPECT_NEAR(fixture.plot.currentBoundingRect().top(), kDataMax + kMargin, 1e-9);
  EXPECT_NEAR(fixture.scrub_min->value(), kDataMin - kMargin, 1e-6);

  reset->click();  // nothing left to clear: no undo step
  EXPECT_EQ(undo_steps.count(), 1);
}

// A live light/dark switch re-tints the header's "Default limits" icon.
TEST(PlotYRangePanel, DefaultLimitsIconFollowsTheTheme) {
  PJ::PlotYRangePanel panel;
  auto* reset = panel.findChild<QPushButton*>(u"buttonYRangeDefault"_s);
  ASSERT_NE(reset, nullptr);
  panel.onStylesheetChanged(u"light"_s);
  const QImage light = reset->icon().pixmap(32).toImage();
  panel.onStylesheetChanged(u"dark"_s);
  EXPECT_NE(reset->icon().pixmap(32).toImage(), light);
}
