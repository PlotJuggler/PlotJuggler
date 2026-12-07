// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// A plot's "Show Data Statistics..." window (MainWindow::openStatsPanel): one non-modal window per plot, titled after
// the dock that hosts the plot, closed with the plot, and gone before the session it reads when the main window dies.

#include <gtest/gtest.h>

#include <QString>
#include <QTemporaryDir>
#include <QTest>
#include <QWidget>
#include <memory>

#include "MainWindow.h"
#include "dataset_test_helpers.h"
#include "pj_plotting/DockToolbar.h"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/PlotStatsPanel.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_plotting/TabbedPlotWidget.h"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "support/preset_test_support.h"

using namespace Qt::StringLiterals;

namespace PJ {
namespace {

class MainWindowStatsWindowTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(extensions_dir_.isValid());
    window_ = std::make_unique<MainWindow>(extensions_dir_.path());
    dock_ = window_->findChild<TabbedPlotWidget*>()->dockerAt(0)->plotAt(0);
    ASSERT_NE(dock_, nullptr);

    AppSession& app = PresetTestPeer::session(*window_);
    const DatasetId dataset = pj_test::createDataset(app, "stats");
    ASSERT_NE(pj_test::addScalarTopic(app, dataset, "/sensor", 0, 1'000'000'000), 0U);
    ASSERT_EQ(app.catalogModel().curves().size(), 1U);
    curve_key_ = app.catalogModel().curves().front().name;
    plot_ = newPlot();
  }

  // A plot with the one curve, placed in the first dock; the main window connects it as it does any new plot.
  PlotWidget* newPlot() {
    AppSession& app = PresetTestPeer::session(*window_);
    auto* plot = new PlotWidget(&app.sessionManager(), &app.catalogModel(), dock_);
    dock_->setPlotWidget(plot);
    EXPECT_NE(plot->addCurve(curve_key_), nullptr);
    return plot;
  }

  [[nodiscard]] QList<PlotStatsPanel*> panels() const {
    return window_->findChildren<PlotStatsPanel*>();
  }

  QTemporaryDir extensions_dir_;
  std::unique_ptr<MainWindow> window_;
  DockWidget* dock_ = nullptr;
  PlotWidget* plot_ = nullptr;
  QString curve_key_;
};

TEST_F(MainWindowStatsWindowTest, AskingTwiceForTheSamePlotShowsOneWindow) {
  emit plot_->statsPanelRequested(plot_);
  ASSERT_EQ(panels().size(), 1);
  QWidget* first = panels().front()->window();
  EXPECT_NE(first, window_.get());
  EXPECT_TRUE(first->isVisible());

  emit plot_->statsPanelRequested(plot_);
  ASSERT_EQ(panels().size(), 1) << "a second request opened a second window";
  EXPECT_EQ(panels().front()->window(), first);
}

TEST_F(MainWindowStatsWindowTest, TheTitleFollowsTheDocksName) {
  emit plot_->statsPanelRequested(plot_);
  ASSERT_EQ(panels().size(), 1);
  QWidget* window = panels().front()->window();
  EXPECT_TRUE(window->windowTitle().startsWith(u"Statistics"_s)) << window->windowTitle().toStdString();

  emit dock_->toolBar()->titleChanged(u"Accelerations"_s);
  EXPECT_EQ(window->windowTitle(), u"Statistics | Accelerations"_s);
}

TEST_F(MainWindowStatsWindowTest, TheWindowClosesWithItsPlotAndAnotherPlotCanOpenOne) {
  emit plot_->statsPanelRequested(plot_);
  ASSERT_EQ(panels().size(), 1);

  delete dock_->releasePlotWidget();
  EXPECT_TRUE(QTest::qWaitFor([this] { return panels().isEmpty(); }, 2000)) << "the window outlived its plot";

  PlotWidget* replacement = newPlot();
  emit replacement->statsPanelRequested(replacement);
  EXPECT_EQ(panels().size(), 1);
}

TEST_F(MainWindowStatsWindowTest, AnOpenWindowDoesNotOutliveTheMainWindow) {
  emit plot_->statsPanelRequested(plot_);
  ASSERT_EQ(panels().size(), 1);

  // The panel reads the session and watches the plot, both gone with the main window: destroying it must not leave the
  // window behind or crash (the process would die under the test, not fail an assertion).
  window_.reset();
  SUCCEED();
}

}  // namespace
}  // namespace PJ
