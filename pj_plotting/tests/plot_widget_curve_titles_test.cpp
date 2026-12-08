// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// A curve's title is "topic/field" while one loaded dataset has that field, and "topic/field [label]" once another
// dataset has it too, following loads, removals and relabels on a plot already drawn. Only the title changes: the
// curve keeps its key, the view stays where it was, and no curve-list change or undo step is reported.

#include <gtest/gtest.h>
#include <qwt_interval.h>
#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_text.h>

#include <QCoreApplication>
#include <QSignalSpy>
#include <QString>
#include <memory>
#include <string_view>

#include "pj_datastore/writer.hpp"
#include "pj_plotting/CurveTracker.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/CurveDisplayName.h"
#include "pj_runtime/SessionManager.h"
using namespace Qt::StringLiterals;

namespace {

constexpr std::string_view kTopic = "/vehicle_local_position/z";

// Samples 0..10 s, one per second.
PJ::TopicId addRampTopic(PJ::SessionManager& session, PJ::DatasetId dataset_id, std::string_view topic_name) {
  PJ::DataWriter writer = session.dataEngine().createWriter();
  auto handle = writer.registerScalarSeries(dataset_id, topic_name, PJ::NumericType::kFloat64);
  EXPECT_TRUE(handle.has_value()) << (handle.has_value() ? "" : handle.error());
  if (!handle.has_value()) {
    return 0;
  }
  for (int k = 0; k <= 10; ++k) {
    writer.appendScalar(*handle, static_cast<PJ::Timestamp>(k) * 1'000'000'000, static_cast<double>(k));
  }
  EXPECT_FALSE(session.commitChunks(writer.flushAll()).empty());
  return handle->topic_id;
}

QString keyForTopic(PJ::CatalogModel& catalog, PJ::TopicId topic_id) {
  for (const auto& curve : catalog.curves()) {
    if (curve.topic_id == topic_id) {
      return curve.name;
    }
  }
  return {};
}

class TitlesPlot final : public PJ::PlotWidget {
 public:
  using PJ::PlotWidget::PlotWidget;
  using PJ::PlotWidgetBase::qwtPlot;
};

// Dataset "a.ulg" with kTopic plotted on its own; a second dataset loads on demand.
struct TitlesFixture {
  TitlesFixture() : catalog(&session) {
    run_a = *session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "a.ulg"});
    key_a = keyForTopic(catalog, addRampTopic(session, run_a, kTopic));
    bare = PJ::curveDisplayName(*catalog.curveDescriptor(key_a));
    plot = std::make_unique<TitlesPlot>(&session, &catalog);
    plot->setTrackerParameter(PJ::CurveTracker::kValueName);
    EXPECT_NE(plot->addCurve(key_a), nullptr);
    plot->zoomOut(false);
    plot->setTrackerPosition(5.0);
  }

  // Loads dataset `source` with the same topic and returns its curve key, after the deferred re-title ran.
  QString loadSecond(const char* source) {
    run_b = *session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = source});
    QString key = keyForTopic(catalog, addRampTopic(session, run_b, kTopic));
    QCoreApplication::processEvents();
    return key;
  }

  QString title(const QString& key) {
    const PJ::PlotWidgetBase::CurveInfo* info = plot->curveFromTitle(key);
    return info != nullptr ? info->curve->title().text() : QString{};
  }

  PJ::SessionManager session;
  PJ::CatalogModel catalog;
  PJ::DatasetId run_a = 0;
  PJ::DatasetId run_b = 0;
  QString key_a;
  QString bare;
  std::unique_ptr<TitlesPlot> plot;
};

}  // namespace

// The user's flow: plot a field, then open a second file with the same field.
TEST(PlotWidgetCurveTitles, LoadingASecondDatasetQualifiesTheCurveAlreadyPlotted) {
  TitlesFixture fixture;
  ASSERT_EQ(fixture.bare, u"vehicle_local_position/z/value"_s);
  ASSERT_EQ(fixture.title(fixture.key_a), fixture.bare) << "one dataset: the bare name";

  fixture.loadSecond("b.ulg");

  EXPECT_EQ(fixture.title(fixture.key_a), fixture.bare + u" [a.ulg]"_s);
  EXPECT_TRUE(fixture.plot->trackerValueBoxText().contains(fixture.bare + u" [a.ulg]"_s))
      << fixture.plot->trackerValueBoxText().toStdString();
}

TEST(PlotWidgetCurveTitles, TheSecondDatasetsCurveCarriesItsOwnLabel) {
  TitlesFixture fixture;
  const QString key_b = fixture.loadSecond("b.ulg");
  ASSERT_NE(fixture.plot->addCurve(key_b), nullptr);

  EXPECT_EQ(fixture.title(fixture.key_a), fixture.bare + u" [a.ulg]"_s);
  EXPECT_EQ(fixture.title(key_b), fixture.bare + u" [b.ulg]"_s);
}

// The same file opened twice: the copies read as the tree lists them.
TEST(PlotWidgetCurveTitles, TwoCopiesOfOneFileReadAsTheTreeNamesThem) {
  TitlesFixture fixture;
  const QString key_b = fixture.loadSecond("a.ulg");
  ASSERT_NE(fixture.plot->addCurve(key_b), nullptr);

  EXPECT_EQ(fixture.title(fixture.key_a), fixture.bare + u" [a.ulg]"_s);
  EXPECT_EQ(fixture.title(key_b), fixture.bare + u" [a.ulg (2)]"_s);
}

TEST(PlotWidgetCurveTitles, RemovingTheOtherDatasetMakesTheTitleBareAgain) {
  TitlesFixture fixture;
  const QString key_b = fixture.loadSecond("b.ulg");
  ASSERT_NE(fixture.plot->addCurve(key_b), nullptr);

  fixture.plot->removeCurve(key_b);
  fixture.catalog.removeDataset(fixture.run_b, /*tombstone=*/false);
  fixture.session.removeDataset(fixture.run_b);
  QCoreApplication::processEvents();

  EXPECT_EQ(fixture.title(fixture.key_a), fixture.bare);
}

TEST(PlotWidgetCurveTitles, RelabellingADatasetRetitlesItsCurve) {
  TitlesFixture fixture;
  fixture.loadSecond("b.ulg");

  fixture.catalog.setDatasetDisplayName(fixture.run_a, u"flight 1"_s);
  QCoreApplication::processEvents();

  EXPECT_EQ(fixture.title(fixture.key_a), fixture.bare + u" [flight 1]"_s);
}

// The title is display only: the view, the curve list and the undo history do not move.
TEST(PlotWidgetCurveTitles, ARetitleLeavesTheViewTheCurveListAndTheHistoryAlone) {
  TitlesFixture fixture;
  const QwtInterval x_before = fixture.plot->qwtPlot()->axisInterval(QwtPlot::xBottom);
  const QwtInterval y_before = fixture.plot->qwtPlot()->axisInterval(QwtPlot::yLeft);
  QSignalSpy list_changed(fixture.plot.get(), &PJ::PlotWidgetBase::curveListChanged);
  QSignalSpy undoable(fixture.plot.get(), &PJ::PlotWidget::undoableChange);

  fixture.loadSecond("b.ulg");

  ASSERT_EQ(fixture.title(fixture.key_a), fixture.bare + u" [a.ulg]"_s);
  EXPECT_EQ(fixture.plot->qwtPlot()->axisInterval(QwtPlot::xBottom), x_before);
  EXPECT_EQ(fixture.plot->qwtPlot()->axisInterval(QwtPlot::yLeft), y_before);
  EXPECT_EQ(list_changed.count(), 0);
  EXPECT_EQ(undoable.count(), 0);
  EXPECT_EQ(fixture.plot->curveList().front().source_name, fixture.key_a);
}

// An XY curve's title is the alias the user typed, saved with the layout: a second dataset never renames it.
TEST(PlotWidgetCurveTitles, AnXYCurveKeepsItsAlias) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  const PJ::DatasetId run_a = *session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "a.ulg"});
  const QString x_a = keyForTopic(catalog, addRampTopic(session, run_a, "/x"));
  const QString y_a = keyForTopic(catalog, addRampTopic(session, run_a, "/y"));
  TitlesPlot plot(&session, &catalog);
  plot.setModeXY(true);
  ASSERT_NE(plot.addCurveXY(x_a, y_a, u"path"_s), nullptr);

  const PJ::DatasetId run_b = *session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "b.ulg"});
  addRampTopic(session, run_b, "/x");
  addRampTopic(session, run_b, "/y");
  QCoreApplication::processEvents();

  ASSERT_EQ(plot.curveList().size(), 1U);
  EXPECT_EQ(plot.curveList().front().curve->title().text(), u"path"_s);
}

// A stream dataset is "[stream] <label>": its title is bracketed once.
TEST(PlotWidgetCurveTitles, AStreamLabelIsBracketedOnce) {
  TitlesFixture fixture;
  const QString key_b = fixture.loadSecond("[stream] Dummy Streamer");
  ASSERT_NE(fixture.plot->addCurve(key_b), nullptr);

  EXPECT_EQ(fixture.title(key_b), fixture.bare + u" [Dummy Streamer]"_s);
}

// The tag is dropped only while the rest still tells the datasets apart.
TEST(PlotWidgetCurveTitles, ALabelKeepsItsTagWhenTheRestIsNotUnique) {
  TitlesFixture fixture;
  const QString key_day1 = fixture.loadSecond("[day 1] run.ulg");
  const QString key_day2 = fixture.loadSecond("[day 2] run.ulg");
  const QString key_tagged_a = fixture.loadSecond("[x] a.ulg");
  for (const QString& key : {key_day1, key_day2, key_tagged_a}) {
    ASSERT_NE(fixture.plot->addCurve(key), nullptr);
  }
  QCoreApplication::processEvents();

  EXPECT_EQ(fixture.title(key_day1), fixture.bare + u" [[day 1] run.ulg]"_s);
  EXPECT_EQ(fixture.title(key_day2), fixture.bare + u" [[day 2] run.ulg]"_s);
  EXPECT_EQ(fixture.title(key_tagged_a), fixture.bare + u" [[x] a.ulg]"_s) << "a.ulg is another dataset's label";
  EXPECT_EQ(fixture.title(fixture.key_a), fixture.bare + u" [a.ulg]"_s);
}
