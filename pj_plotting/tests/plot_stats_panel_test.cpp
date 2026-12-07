// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// PlotStatsPanel: one table row per curve of the plot it is bound to, over the plot's visible X range or the whole
// series. The numbers come from computeCurveStats (curve_stats_test); this suite pins what the panel does with them.

#include <gtest/gtest.h>
#include <qwt_plot_curve.h>
#include <qwt_text.h>

#include <QApplication>
#include <QComboBox>
#include <QPoint>
#include <QRectF>
#include <QScrollBar>
#include <QTableWidget>
#include <QTest>
#include <QWheelEvent>
#include <memory>
#include <string_view>

#include "pj_datastore/writer.hpp"
#include "pj_plotting/PlotStatsPanel.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"

using namespace Qt::StringLiterals;

namespace {

constexpr PJ::Timestamp kNs = 1'000'000'000;
constexpr int kWholeSeriesIndex = 1;
// Column order of the table (PlotStatsPanel.cpp).
constexpr int kName = 0;
constexpr int kCount = 1;
constexpr int kMin = 2;
constexpr int kMax = 3;
constexpr int kPeakToPeak = 4;
constexpr int kAverage = 5;
constexpr int kRms = 6;
constexpr int kStddev = 7;
constexpr int kMeanAbs = 8;
constexpr int kAvgInterval = 9;

// Five samples at 0..4 s holding 1..5.
PJ::TopicId addRampTopic(PJ::SessionManager& session, PJ::DatasetId dataset_id, std::string_view topic_name) {
  PJ::DataWriter writer = session.dataEngine().createWriter();
  auto handle_or = writer.registerScalarSeries(dataset_id, topic_name, PJ::NumericType::kFloat64);
  EXPECT_TRUE(handle_or.has_value()) << handle_or.error();
  if (!handle_or.has_value()) {
    return 0;
  }
  for (int i = 0; i < 5; ++i) {
    writer.appendScalar(*handle_or, static_cast<PJ::Timestamp>(i) * kNs, static_cast<double>(i + 1));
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

class PlotStatsPanelTest : public ::testing::Test {
 protected:
  void SetUp() override {
    session_.setUseTimeOffset(false);
    auto dataset_or = session_.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
    ASSERT_TRUE(dataset_or.has_value()) << dataset_or.error();
    dataset_ = *dataset_or;
    plot_ = std::make_unique<PJ::PlotWidget>(&session_, &catalog_);
    key_ = addCurve("/imu/accel");
    panel_ = std::make_unique<PJ::PlotStatsPanel>(plot_.get(), &session_, &catalog_);
  }

  QString addCurve(std::string_view topic_name) {
    const PJ::TopicId topic = addRampTopic(session_, dataset_, topic_name);
    const QString key = keyForTopic(catalog_, topic);
    EXPECT_FALSE(key.isEmpty());
    EXPECT_NE(plot_->addCurve(key), nullptr);
    return key;
  }

  QTableWidget* table() const {
    return panel_->findChild<QTableWidget*>(u"tableStats"_s);
  }

  QComboBox* range() const {
    return panel_->findChild<QComboBox*>(u"comboRange"_s);
  }

  QString cell(int row, int column) const {
    const QTableWidgetItem* item = table()->item(row, column);
    return item != nullptr ? item->text() : QString();
  }

  PJ::SessionManager session_;
  PJ::CatalogModel catalog_{&session_};
  PJ::DatasetId dataset_ = 0;
  std::unique_ptr<PJ::PlotWidget> plot_;
  std::unique_ptr<PJ::PlotStatsPanel> panel_;
  QString key_;
};

}  // namespace

TEST_F(PlotStatsPanelTest, WholeSeriesFillsEveryColumnOfTheCurveRow) {
  range()->setCurrentIndex(kWholeSeriesIndex);  // refreshes

  ASSERT_EQ(table()->rowCount(), 1);
  EXPECT_EQ(cell(0, kName), plot_->curveList().front().curve->title().text());
  EXPECT_EQ(cell(0, kCount), u"5"_s);
  EXPECT_EQ(cell(0, kMin), u"1"_s);
  EXPECT_EQ(cell(0, kMax), u"5"_s);
  EXPECT_EQ(cell(0, kPeakToPeak), u"4"_s);
  EXPECT_EQ(cell(0, kAverage), u"3"_s);
  EXPECT_EQ(cell(0, kRms), u"3.31662"_s);     // sqrt(11)
  EXPECT_EQ(cell(0, kStddev), u"1.41421"_s);  // sqrt(2)
  EXPECT_EQ(cell(0, kMeanAbs), u"3"_s);
  EXPECT_EQ(cell(0, kAvgInterval), u"1"_s);  // 4 s over 4 intervals
}

TEST_F(PlotStatsPanelTest, VisibleRangeFollowsTheAxisAndWholeSeriesIgnoresIt) {
  // X in [1, 2.5] s holds the samples 2 and 3.
  plot_->setZoomRectangle(QRectF(1.0, -5.0, 1.5, 10.0), /*emit_signal=*/false);

  panel_->refresh();
  ASSERT_EQ(table()->rowCount(), 1);
  EXPECT_EQ(cell(0, kCount), u"2"_s);
  EXPECT_EQ(cell(0, kMin), u"2"_s);
  EXPECT_EQ(cell(0, kMax), u"3"_s);

  range()->setCurrentIndex(kWholeSeriesIndex);
  EXPECT_EQ(cell(0, kCount), u"5"_s);
  EXPECT_EQ(cell(0, kMin), u"1"_s);
}

TEST_F(PlotStatsPanelTest, AWindowWithNoSampleShowsDashesNotZeros) {
  plot_->setZoomRectangle(QRectF(100.0, -5.0, 1.0, 10.0), /*emit_signal=*/false);

  panel_->refresh();
  ASSERT_EQ(table()->rowCount(), 1);
  EXPECT_EQ(cell(0, kCount), u"0"_s);
  const QString dash = QString::fromUtf8("\xE2\x80\x94");
  for (int column : {kMin, kMax, kPeakToPeak, kAverage, kRms, kStddev, kMeanAbs, kAvgInterval}) {
    EXPECT_EQ(cell(0, column), dash) << "column " << column;
  }
}

TEST_F(PlotStatsPanelTest, AHiddenCurveStaysListedAndSaysSo) {
  plot_->curveList().front().curve->setVisible(false);

  panel_->refresh();
  ASSERT_EQ(table()->rowCount(), 1);
  EXPECT_TRUE(cell(0, kName).endsWith(u" (hidden)"_s)) << cell(0, kName).toStdString();
}

TEST_F(PlotStatsPanelTest, AddingACurveAddsARowAfterTheRefreshDelay) {
  panel_->refresh();
  ASSERT_EQ(table()->rowCount(), 1);

  addCurve("/imu/gyro");

  // curveListChanged schedules the refresh; the table is not rewritten inside the signal.
  EXPECT_EQ(table()->rowCount(), 1);
  for (int waited_ms = 0; table()->rowCount() != 2 && waited_ms < 2000; waited_ms += 20) {
    QTest::qWait(20);
  }
  EXPECT_EQ(table()->rowCount(), 2);
}

TEST_F(PlotStatsPanelTest, KeepsTheLastTableWhenThePlotIsDestroyed) {
  panel_->refresh();
  ASSERT_EQ(table()->rowCount(), 1);
  const QString count_before = cell(0, kCount);

  plot_.reset();
  panel_->refresh();

  EXPECT_EQ(table()->rowCount(), 1);
  EXPECT_EQ(cell(0, kCount), count_before);
}

TEST_F(PlotStatsPanelTest, ShiftWheelScrollsTheTableSideways) {
  panel_->resize(300, 200);  // narrower than the columns
  panel_->show();
  QApplication::processEvents();
  QScrollBar* bar = table()->horizontalScrollBar();
  if (bar->maximum() == 0) {
    GTEST_SKIP() << "the table did not overflow on this platform";
  }
  ASSERT_EQ(bar->value(), 0);

  const QPointF pos = table()->viewport()->rect().center();
  // angleDelta on y: the platforms that do not swap the axis under Shift.
  QWheelEvent wheel(
      pos, table()->viewport()->mapToGlobal(pos), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::ShiftModifier,
      Qt::NoScrollPhase, false);
  QApplication::sendEvent(table()->viewport(), &wheel);

  EXPECT_GT(bar->value(), 0);
}
