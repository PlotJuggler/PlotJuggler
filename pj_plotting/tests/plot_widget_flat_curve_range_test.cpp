// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// A time series whose samples all share one value must still get a readable Y
// axis. PlotWidgetBase::getVisualizationRangeY derives its headroom from a 2.5%
// proportional margin, which is exactly 0 when min == max, collapsing the range
// to zero height (Qwt then draws a flat, unreadable axis). The fallback pads a
// flat curve by a fixed ±0.1 so the constant value sits centered with headroom.
// The X extent of a single sample collapses the same way, in time and XY plots.

#include <gtest/gtest.h>

#include <QApplication>
#include <QDomDocument>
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
constexpr double kFlatValue = 5.0;

QString keyForTopic(PJ::CatalogModel& catalog, PJ::TopicId topic_id) {
  for (const auto& curve : catalog.curves()) {
    if (const auto descriptor = catalog.curveDescriptor(curve.name); descriptor && descriptor->topic_id == topic_id) {
      return curve.name;
    }
  }
  return {};
}

// One plot showing a single curve whose two samples both equal kFlatValue.
struct FlatCurveFixture {
  PJ::SessionManager session;
  PJ::CatalogModel catalog{&session};
  PJ::PlotWidget plot{&session, &catalog};

  FlatCurveFixture() {
    auto domain = session.dataEngine().createTimeDomain("run");
    EXPECT_TRUE(domain.has_value()) << domain.error();
    auto dataset =
        session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "run.mcap", .time_domain_id = *domain});
    EXPECT_TRUE(dataset.has_value()) << dataset.error();

    PJ::DataWriter writer = session.dataEngine().createWriter();
    auto handle = writer.registerScalarSeries(*dataset, "/const", PJ::NumericType::kFloat64);
    EXPECT_TRUE(handle.has_value()) << handle.error();
    writer.appendScalar(*handle, kT0Ns, kFlatValue);
    writer.appendScalar(*handle, kT0Ns + kOneSecondNs, kFlatValue);
    EXPECT_FALSE(session.commitChunks(writer.flushAll()).empty());

    EXPECT_NE(plot.addCurve(keyForTopic(catalog, handle->topic_id)), nullptr);
  }
};

// One series holding a single sample: a file or a stream with one row so far.
struct SingleSampleFixture {
  PJ::SessionManager session;
  PJ::CatalogModel catalog{&session};
  PJ::PlotWidget plot{&session, &catalog};
  QString time_key;
  QString value_key;

  SingleSampleFixture() {
    auto domain = session.dataEngine().createTimeDomain("run");
    EXPECT_TRUE(domain.has_value()) << domain.error();
    auto dataset =
        session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "one.csv", .time_domain_id = *domain});
    EXPECT_TRUE(dataset.has_value()) << dataset.error();

    PJ::DataWriter writer = session.dataEngine().createWriter();
    auto x = writer.registerScalarSeries(*dataset, "/x", PJ::NumericType::kFloat64);
    auto y = writer.registerScalarSeries(*dataset, "/y", PJ::NumericType::kFloat64);
    EXPECT_TRUE(x.has_value() && y.has_value());
    writer.appendScalar(*x, kT0Ns, 2.0);
    writer.appendScalar(*y, kT0Ns, kFlatValue);
    EXPECT_FALSE(session.commitChunks(writer.flushAll()).empty());
    time_key = keyForTopic(catalog, x->topic_id);
    value_key = keyForTopic(catalog, y->topic_id);
  }

  // The <range> File > Save Layout writes for a plot's view; null when it writes none.
  [[nodiscard]] static QDomElement savedRange(const PJ::PlotWidget& plot, QDomDocument& doc) {
    return plot.xmlSaveState(doc).firstChildElement(u"range"_s);
  }
};

constexpr double kSampleSeconds = static_cast<double>(kT0Ns) / 1e9;  // display time: the offset is off by default

}  // namespace

// The Y extent of an all-same-value curve must be a visible ±0.1 band centered
// on the constant, not a zero-height range.
TEST(PlotWidgetFlatCurveRange, ConstantCurveGetsPaddedYRange) {
  FlatCurveFixture fixture;
  fixture.plot.zoomOut(/*emit_signal=*/false);

  const QRectF rect = fixture.plot.maxZoomRect();
  // top()/bottom() carry the Y max/min (the rect is built y-up), so top > bottom.
  EXPECT_NEAR(rect.top(), kFlatValue + 0.1, 1e-6);
  EXPECT_NEAR(rect.bottom(), kFlatValue - 0.1, 1e-6);
  EXPECT_NEAR(rect.top() - rect.bottom(), 0.2, 1e-6) << "flat curve must not collapse to zero height";
}

// Zoom out on a time plot whose curve holds one sample: a 1 s window centred on that instant. A zero-width X axis
// shows nothing readable, and the layout saves no range for it, so it reloads at a different view.
TEST(PlotWidgetFlatCurveRange, SingleSampleCurveGetsAWindowAroundItsInstant) {
  SingleSampleFixture fixture;
  ASSERT_NE(fixture.plot.addCurve(fixture.value_key), nullptr);
  fixture.plot.zoomOut(/*emit_signal=*/false);

  const QRectF shown = fixture.plot.currentBoundingRect();
  EXPECT_NEAR(shown.right() - shown.left(), 1.0, 1e-6) << "a single sample must not collapse the time axis";
  EXPECT_NEAR(0.5 * (shown.left() + shown.right()), kSampleSeconds, 1e-5);

  // File > Save Layout, Load Layout of that file, Save Layout again: the same window.
  QDomDocument first_doc;
  const QDomElement saved = fixture.plot.xmlSaveState(first_doc);
  const QDomElement first = saved.firstChildElement(u"range"_s);
  ASSERT_FALSE(first.isNull());
  PJ::PlotWidget reloaded{&fixture.session, &fixture.catalog};
  ASSERT_TRUE(reloaded.xmlLoadState(saved));
  QDomDocument second_doc;
  const QDomElement second = SingleSampleFixture::savedRange(reloaded, second_doc);
  ASSERT_FALSE(second.isNull());
  EXPECT_EQ(second.attribute(u"left_ns"_s), first.attribute(u"left_ns"_s));
  EXPECT_EQ(second.attribute(u"right_ns"_s), first.attribute(u"right_ns"_s));
}

// The same in an XY plot: its one point gets the +-0.1 a flat Y gets, on X too.
TEST(PlotWidgetFlatCurveRange, SinglePointXYCurveGetsAPaddedXRange) {
  SingleSampleFixture fixture;
  fixture.plot.setModeXY(true);
  ASSERT_NE(fixture.plot.addCurveXY(fixture.time_key, fixture.value_key, u"xy"_s), nullptr);
  fixture.plot.zoomOut(/*emit_signal=*/false);

  const QRectF rect = fixture.plot.maxZoomRect();
  EXPECT_NEAR(rect.left(), 2.0 - 0.1, 1e-9) << "a single point must not collapse the X axis";
  EXPECT_NEAR(rect.right(), 2.0 + 0.1, 1e-9);
  QDomDocument doc;
  EXPECT_FALSE(SingleSampleFixture::savedRange(fixture.plot, doc).isNull());
}

// A plot whose curve has no rows yet keeps no X window: its layout saves no range, so a reload fits the data once it
// arrives instead of restoring a window around nothing.
TEST(PlotWidgetFlatCurveRange, ACurveWithoutRowsKeepsNoWindow) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog{&session};
  PJ::PlotWidget plot{&session, &catalog};
  auto domain = session.dataEngine().createTimeDomain("run");
  ASSERT_TRUE(domain.has_value()) << domain.error();
  auto dataset =
      session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "run.mcap", .time_domain_id = *domain});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  PJ::DataWriter writer = session.dataEngine().createWriter();
  auto handle = writer.registerScalarSeries(*dataset, "/waiting", PJ::NumericType::kFloat64);
  ASSERT_TRUE(handle.has_value()) << handle.error();
  session.notifyIngest({handle->topic_id});  // the catalog lists the empty topic
  ASSERT_NE(plot.addCurve(keyForTopic(catalog, handle->topic_id)), nullptr);
  plot.zoomOut(/*emit_signal=*/false);

  EXPECT_EQ(plot.maxZoomRect().left(), plot.maxZoomRect().right());
  QDomDocument doc;
  EXPECT_TRUE(SingleSampleFixture::savedRange(plot, doc).isNull());
}
