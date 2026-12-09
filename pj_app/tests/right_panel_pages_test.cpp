// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// The right panel's plot and State Transitions pages: which page a focused dock shows, what each binds, and the plot
// page's Curve Width / Curve Style buttons as user edits (one undo step each) and as <right_panel_state>.

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QApplication>
#include <QDomDocument>
#include <QPointer>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <memory>

#include "MainWindow.h"
#include "pj_plotting/CurveEditor.h"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_plotting/StateTransitionsDockWidget.h"
#include "pj_plotting/TabbedPlotWidget.h"
#include "support/remove_all.h"
#include "ui/PlotConfigPanel.h"
#include "ui/StateTransitionsConfigPanel.h"

using namespace Qt::StringLiterals;

namespace PJ {

class RightPanelPagesTestPeer {
 public:
  static void resetHistory(MainWindow& window) {
    window.resetUndoHistory();
  }
  [[nodiscard]] static std::size_t undoSize(const MainWindow& window) {
    return window.undo_states_.size();
  }
  // As if kUndoCoalesceMs passed: edits closer than that merge into one step.
  static void endCoalescing(MainWindow& window) {
    window.undo_timer_.invalidate();
  }
  static void undo(MainWindow& window) {
    window.onUndo();
  }
  static void focus(MainWindow& window, DockWidget* dock) {
    window.onDockFocused(dock);
  }
  [[nodiscard]] static QWidget* currentPage(const MainWindow& window) {
    return window.right_panel_stack_->currentWidget();
  }
  [[nodiscard]] static QDomElement saveRightPanelState(const MainWindow& window, QDomDocument& doc) {
    return window.saveRightPanelState(doc);
  }
  static void restoreRightPanelState(MainWindow& window, const QDomElement& element) {
    window.restoreRightPanelState(element);
  }
};

namespace {

using Peer = RightPanelPagesTestPeer;

class RightPanelPagesTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(extensions_dir_.isValid());
    window_ = std::make_unique<MainWindow>(extensions_dir_.path());
    auto* tabs = window_->findChild<TabbedPlotWidget*>(u"tabbedPlotWidget"_s);
    ASSERT_NE(tabs, nullptr);
    docker_ = tabs->currentTab();
    ASSERT_NE(docker_, nullptr);
    dock_ = docker_->plotAt(0);
    ASSERT_NE(dock_, nullptr);
    plot_page_ = window_->findChild<PlotConfigPanel*>();
    strip_page_ = window_->findChild<StateTransitionsConfigPanel*>();
    ASSERT_NE(plot_page_, nullptr);
    ASSERT_NE(strip_page_, nullptr);
  }

  [[nodiscard]] QAbstractButton* button(const char* name) const {
    return plot_page_->findChild<QAbstractButton*>(QString::fromLatin1(name));
  }

  QTemporaryDir extensions_dir_;
  std::unique_ptr<MainWindow> window_;
  PlotDocker* docker_ = nullptr;
  DockWidget* dock_ = nullptr;
  PlotConfigPanel* plot_page_ = nullptr;
  StateTransitionsConfigPanel* strip_page_ = nullptr;
};

TEST_F(RightPanelPagesTest, CurveWidthAndStyleClicksEditTheFocusedPlotOneUndoStepEach) {
  QPointer<PlotWidget> plot = dock_->ensurePlotWidget();
  ASSERT_FALSE(plot.isNull());
  Peer::focus(*window_, dock_);
  ASSERT_EQ(Peer::currentPage(*window_), plot_page_);
  ASSERT_EQ(plot_page_->plot(), plot);
  QAbstractButton* width_2 = button("globalWidth2_0");
  QAbstractButton* dots = button("globalStyleDots");
  ASSERT_NE(width_2, nullptr);
  ASSERT_NE(dots, nullptr);
  ASSERT_TRUE(width_2->isEnabled());

  Peer::resetHistory(*window_);
  const std::size_t before = Peer::undoSize(*window_);
  width_2->click();
  EXPECT_EQ(plot->lineWidth(), LineWidth::kPoints20);
  EXPECT_EQ(Peer::undoSize(*window_), before + 1) << "a Curve Width click is one undo step";
  Peer::endCoalescing(*window_);
  dots->click();
  EXPECT_EQ(plot->defaultCurveStyle(), PlotWidgetBase::kDots);
  EXPECT_EQ(Peer::undoSize(*window_), before + 2) << "a Curve Style click is one undo step";

  Peer::undo(*window_);
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QCoreApplication::processEvents();
  PlotWidget* restored = plot_page_->plot();
  ASSERT_NE(restored, nullptr) << "the page lost its plot across the undo";
  EXPECT_EQ(restored->defaultCurveStyle(), PlotWidgetBase::kLines);
  EXPECT_EQ(restored->lineWidth(), LineWidth::kPoints20);
  EXPECT_TRUE(button("globalStyleLines")->isChecked()) << "the style buttons did not follow the undo";
  EXPECT_TRUE(button("globalWidth2_0")->isChecked());
}

TEST_F(RightPanelPagesTest, AFocusedStripShowsItsOwnPageBoundToTheStrip) {
  const QPointer<StateTransitionsDockWidget> strip = pj_app_test::stripWaitingForRobotCsv(*docker_, *dock_);
  ASSERT_FALSE(strip.isNull());
  auto* strip_editor = strip_page_->findChild<CurveEditor*>();
  ASSERT_NE(strip_editor, nullptr);

  Peer::focus(*window_, dock_);
  EXPECT_EQ(Peer::currentPage(*window_), strip_page_);
  EXPECT_EQ(strip_editor->stateTransitions(), strip->controller());
  EXPECT_EQ(plot_page_->plot(), nullptr) << "the plot page kept a plot while a strip has focus";

  Peer::focus(*window_, nullptr);
  EXPECT_NE(Peer::currentPage(*window_), strip_page_);
  EXPECT_EQ(strip_editor->stateTransitions(), nullptr) << "leaving the strip did not release the page";
}

TEST_F(RightPanelPagesTest, RightPanelStateKeepsTheChosenWidthAndStyle) {
  QDomDocument doc;
  ASSERT_TRUE(doc.setContent(u"<right_panel_state width=\"2\" style=\"1\"/>"_s));
  Peer::restoreRightPanelState(*window_, doc.documentElement());
  EXPECT_TRUE(button("globalWidth2_0")->isChecked()) << "an older layout's width=\"2\"";
  EXPECT_TRUE(button("globalStyleDots")->isChecked());

  QDomDocument out;
  const QDomElement saved = Peer::saveRightPanelState(*window_, out);
  EXPECT_EQ(saved.attribute(u"width"_s), u"2.0"_s);
  EXPECT_EQ(saved.attribute(u"style"_s), u"1"_s);

  ASSERT_TRUE(doc.setContent(u"<right_panel_state style=\"99\"/>"_s));
  Peer::restoreRightPanelState(*window_, doc.documentElement());
  EXPECT_TRUE(button("globalStyleDots")->isChecked()) << "an unknown style changed the choice";
}

}  // namespace
}  // namespace PJ
