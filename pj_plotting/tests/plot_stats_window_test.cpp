// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// A plot's statistics window (PlotWidget::showStatsWindow): one per plot, owned by the plot, titled after the dock
// hosting it. It follows the plot into a new dock on layout restore and undo, and dies with the plot.

#include <gtest/gtest.h>

#include <QApplication>
#include <QDomDocument>
#include <QDomElement>
#include <QLabel>
#include <QPointer>
#include <string_view>

#include "pj_datastore/writer.hpp"
#include "pj_plotting/DockToolbar.h"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/PlotStatsPanel.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"
#include "pj_widgets/Dialog.h"

using namespace Qt::StringLiterals;

namespace {

class PlotStatsWindowTest : public ::testing::Test {
 protected:
  void SetUp() override {
    auto dataset = session_.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
    ASSERT_TRUE(dataset.has_value()) << dataset.error();
    PJ::DataWriter writer = session_.dataEngine().createWriter();
    auto handle = writer.registerScalarSeries(*dataset, "/imu/accel", PJ::NumericType::kFloat64);
    ASSERT_TRUE(handle.has_value()) << handle.error();
    writer.appendScalar(*handle, 100, 1.0);
    writer.appendScalar(*handle, 200, 2.0);
    ASSERT_FALSE(session_.commitChunks(writer.flushAll()).empty());
    ASSERT_EQ(catalog_.curves().size(), 1U);
    key_ = catalog_.curves().front().name;

    // The first dock starts as a placeholder.
    dock_ = docker_.plotAt(0);
    ASSERT_NE(dock_, nullptr);
    dock_->setPlotWidget(new PJ::PlotWidget(&session_, &catalog_));
    ASSERT_NE(plot(), nullptr);
    ASSERT_NE(plot()->addCurve(key_), nullptr);
  }

  PJ::PlotWidget* plot() {
    return docker_.plotAt(0)->plotWidget();
  }

  // The plot's open statistics window, or null.
  static PJ::Dialog* windowOf(PJ::PlotWidget* plot) {
    const auto panels = plot->findChildren<PJ::PlotStatsPanel*>();
    return panels.isEmpty() ? nullptr : qobject_cast<PJ::Dialog*>(panels.front()->window());
  }

  // The layout saved now, with the one dock renamed to `area_name`.
  QDomDocument savedLayoutNamed(const QString& area_name) {
    QDomDocument doc;
    doc.appendChild(docker_.xmlSaveState(doc));
    QDomElement area = doc.elementsByTagName(u"DockArea"_s).at(0).toElement();
    EXPECT_FALSE(area.isNull());
    area.setAttribute(u"name"_s, area_name);
    return doc;
  }

  PJ::SessionManager session_;
  PJ::CatalogModel catalog_{&session_};
  PJ::PlotDocker docker_{u"tab"_s, &session_, &catalog_};
  PJ::DockWidget* dock_ = nullptr;
  QString key_;
};

TEST_F(PlotStatsWindowTest, AskingTwiceShowsOneWindow) {
  plot()->showStatsWindow();
  plot()->showStatsWindow();
  EXPECT_EQ(plot()->findChildren<PJ::PlotStatsPanel*>().size(), 1);
  ASSERT_NE(windowOf(plot()), nullptr);
  EXPECT_TRUE(windowOf(plot())->isVisible());
}

TEST_F(PlotStatsWindowTest, TheWindowDiesWithThePlotAtOnce) {
  auto* lone_plot = new PJ::PlotWidget(&session_, &catalog_);
  ASSERT_NE(lone_plot->addCurve(key_), nullptr);
  lone_plot->showStatsWindow();
  const QPointer<PJ::Dialog> window = windowOf(lone_plot);
  ASSERT_NE(window, nullptr);

  delete lone_plot;
  EXPECT_EQ(window, nullptr) << "deleted with the plot, not on a later event-loop turn";
}

TEST_F(PlotStatsWindowTest, TheTitleFollowsTheDocksName) {
  plot()->showStatsWindow();
  PJ::Dialog* window = windowOf(plot());
  ASSERT_NE(window, nullptr);
  EXPECT_EQ(window->dialogTitle(), u"Statistics"_s) << "an unnamed dock reads \"...\", which is no name";

  dock_->setName(u"Front"_s);
  EXPECT_EQ(window->dialogTitle(), u"Statistics | Front"_s);

  // An interactive rename: DockToolbar::commitRename sets the label, then emits titleChanged.
  dock_->toolBar()->label()->setText(u"Rear"_s);
  emit dock_->toolBar()->titleChanged(u"Rear"_s);
  EXPECT_EQ(window->dialogTitle(), u"Statistics | Rear"_s);

  dock_->setName(u"..."_s);
  EXPECT_EQ(window->dialogTitle(), u"Statistics"_s);
}

TEST_F(PlotStatsWindowTest, ARestoreThatKeepsThePlotKeepsTheWindowAndItsTitleFollows) {
  dock_->setName(u"Front"_s);
  PJ::PlotWidget* const kept_plot = plot();
  kept_plot->showStatsWindow();
  const QPointer<PJ::Dialog> window = windowOf(kept_plot);
  ASSERT_NE(window, nullptr);

  // What undo and a layout restore into this tab do: the plot moves into a new DockWidget.
  const QDomDocument layout = savedLayoutNamed(u"Rear"_s);
  ASSERT_TRUE(docker_.xmlLoadState(layout.documentElement()));
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

  ASSERT_EQ(plot(), kept_plot) << "the restore reuses the plot by its id";
  ASSERT_NE(docker_.plotAt(0), dock_) << "in a new dock";
  ASSERT_NE(window, nullptr);
  EXPECT_TRUE(window->isVisible());
  EXPECT_EQ(window->dialogTitle(), u"Statistics | Rear"_s);

  docker_.plotAt(0)->setName(u"Side"_s);
  EXPECT_EQ(window->dialogTitle(), u"Statistics | Side"_s);
}

TEST_F(PlotStatsWindowTest, ARestoreThatDropsThePlotClosesTheWindow) {
  plot()->showStatsWindow();
  const QPointer<PJ::Dialog> window = windowOf(plot());
  ASSERT_NE(window, nullptr);

  // A layout whose one dock holds no plot: what a new tab saves.
  PJ::PlotDocker empty_tab(u"tab"_s, &session_, &catalog_);
  QDomDocument layout;
  layout.appendChild(empty_tab.xmlSaveState(layout));
  ASSERT_TRUE(docker_.xmlLoadState(layout.documentElement()));
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

  EXPECT_EQ(window, nullptr);
}

TEST_F(PlotStatsWindowTest, BecomingAnXyPlotClosesTheWindow) {
  plot()->showStatsWindow();
  const QPointer<PJ::Dialog> window = windowOf(plot());
  ASSERT_NE(window, nullptr);

  plot()->setModeXY(true);
  EXPECT_EQ(window, nullptr);
}

}  // namespace
