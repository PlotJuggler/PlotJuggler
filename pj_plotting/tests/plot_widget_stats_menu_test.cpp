// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// "Show Data Statistics..." in a plot's right-click menu: offered on a time-series plot with a curve, asks the host for
// the statistics window (statsPanelRequested), and is absent from an XY plot, where the series are not time series.

#include <gtest/gtest.h>
#include <qwt_plot.h>

#include <QApplication>
#include <QMenu>
#include <QMouseEvent>
#include <QPointF>
#include <QStringList>
#include <QTimer>
#include <QWidget>
#include <string_view>
#include <vector>

#include "pj_datastore/writer.hpp"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"

using namespace Qt::StringLiterals;

namespace {

PJ::TopicId addScalarTopic(PJ::SessionManager& session, PJ::DatasetId dataset_id, std::string_view topic_name) {
  PJ::DataWriter writer = session.dataEngine().createWriter();
  auto handle_or = writer.registerScalarSeries(dataset_id, topic_name, PJ::NumericType::kFloat64);
  EXPECT_TRUE(handle_or.has_value()) << handle_or.error();
  if (!handle_or.has_value()) {
    return 0;
  }
  writer.appendScalar(*handle_or, 100, 1.0);
  writer.appendScalar(*handle_or, 200, 2.0);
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

struct MenuProbe {
  bool opened = false;
  QStringList labels;
};

// Right-clicks the plot's canvas. The menu blocks in QMenu::exec() where the platform can show it, so a timer reads its
// entries (clicking `click`, when set) and closes it. Whether the popup materializes is platform-dependent, hence
// `opened`.
MenuProbe rightClick(PJ::PlotWidget& plot, const QString& click = {}) {
  plot.resize(400, 300);
  plot.show();
  QApplication::processEvents();

  MenuProbe probe;
  QTimer inspect;
  inspect.setInterval(10);
  QObject::connect(&inspect, &QTimer::timeout, [&]() {
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    if (menu == nullptr) {
      return;
    }
    probe.opened = true;
    for (QAction* action : menu->actions()) {
      probe.labels.push_back(action->text());
      if (!click.isEmpty() && action->text() == click) {
        action->trigger();
      }
    }
    menu->close();
  });
  inspect.start();

  QWidget* canvas = plot.findChild<QwtPlot*>()->canvas();
  const QPointF pos(10.0, 10.0);
  QMouseEvent press(
      QEvent::MouseButtonPress, pos, canvas->mapToGlobal(pos), Qt::RightButton, Qt::RightButton, Qt::NoModifier);
  QApplication::sendEvent(canvas, &press);
  return probe;
}

}  // namespace

TEST(PlotWidgetStatsMenu, TimeSeriesPlotOffersShowStatisticsAndRequestsThePanel) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  auto dataset = session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  const QString key = keyForTopic(catalog, addScalarTopic(session, *dataset, "/imu/accel"));
  ASSERT_FALSE(key.isEmpty());

  PJ::PlotWidget plot(&session, &catalog);
  ASSERT_NE(plot.addCurve(key), nullptr);
  std::vector<PJ::PlotWidget*> requested;
  QObject::connect(
      &plot, &PJ::PlotWidget::statsPanelRequested, [&](PJ::PlotWidget* origin) { requested.push_back(origin); });

  const MenuProbe probe = rightClick(plot, u"Show Data Statistics..."_s);
  if (!probe.opened) {
    GTEST_SKIP() << "this platform did not show the context menu";
  }
  EXPECT_TRUE(probe.labels.contains(u"Show Data Statistics..."_s));
  ASSERT_EQ(requested.size(), 1U);
  EXPECT_EQ(requested.front(), &plot);
}

TEST(PlotWidgetStatsMenu, XyPlotDoesNotOfferShowStatistics) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  auto dataset = session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  const QString key_x = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/x"));
  const QString key_y = keyForTopic(catalog, addScalarTopic(session, *dataset, "/pos/y"));
  ASSERT_FALSE(key_x.isEmpty());
  ASSERT_FALSE(key_y.isEmpty());

  PJ::PlotWidget plot(&session, &catalog);
  plot.setModeXY(true);
  ASSERT_NE(plot.addCurveXY(key_x, key_y, u"y vs x"_s), nullptr);

  const MenuProbe probe = rightClick(plot);
  if (!probe.opened) {
    GTEST_SKIP() << "this platform did not show the context menu";
  }
  EXPECT_FALSE(probe.labels.contains(u"Show Data Statistics..."_s));
  EXPECT_FALSE(probe.labels.contains(u"Apply Filter..."_s)) << "the menu is the XY one, not an empty read";
}

TEST(PlotWidgetStatsMenu, PlotWithoutCurvesDoesNotOfferShowStatistics) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  PJ::PlotWidget plot(&session, &catalog);

  const MenuProbe probe = rightClick(plot);
  if (!probe.opened) {
    GTEST_SKIP() << "this platform did not show the context menu";
  }
  EXPECT_FALSE(probe.labels.contains(u"Show Data Statistics..."_s));
  EXPECT_TRUE(probe.labels.contains(u"Copy"_s)) << "the menu itself opened";
}
