// SPDX-License-Identifier: MPL-2.0
#include <gtest/gtest.h>

#include <QAction>
#include <QTemporaryDir>

#include "MainWindow.h"
#include "PreferencesDialog.h"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/TabbedPlotWidget.h"
#include "pj_scene3d_widgets/Scene3DDockWidget.h"
#include "pj_scene3d_widgets/scene_view_widget.h"
#include "pj_widgets/ToggleSwitch.h"
#include "support/modal_answerer.h"

using namespace Qt::StringLiterals;

namespace {

TEST(PreferencesScene3DPreview, OnlyOkChangesCurrentAndFutureDocksForThisSession) {
  QTemporaryDir extensions;
  ASSERT_TRUE(extensions.isValid());
  PJ::MainWindow window(extensions.path());
  auto* preferences = window.findChild<QAction*>(u"actionPreferences"_s);
  ASSERT_NE(preferences, nullptr);
  const auto edit = [&](bool expected, bool accept) {
    pj_app_test::ModalAnswerer answerer;
    answerer.next(
        [](QWidget* modal) { return qobject_cast<PJ::PreferencesDialog*>(modal) != nullptr; },
        [expected, accept](QWidget* modal) {
          auto* toggle = modal->findChild<PJ::ToggleSwitch*>(u"renderPreviewToggle"_s);
          EXPECT_NE(toggle, nullptr);
          if (toggle) {
            EXPECT_EQ(toggle->isChecked(), expected);
            toggle->setChecked(!expected, false);
          }
          QMetaObject::invokeMethod(modal, accept ? "accept" : "reject", Qt::QueuedConnection);
        });
    preferences->trigger();
    EXPECT_EQ(answerer.answered(), 1);
  };
  auto* tabs = window.findChild<PJ::TabbedPlotWidget*>();
  ASSERT_NE(tabs, nullptr);
  const auto add = [&]() -> pj::scene3d::SceneViewWidget* {
    auto* dock = tabs->addTab(u"Scene"_s)->plotAt(0);
    dock->objectFamilyRequested(dock, PJ::VisualizationKind::kScene3D);
    QCoreApplication::processEvents();
    auto* scene = dock->findChild<PJ::Scene3DDockWidget*>();
    return scene ? scene->sceneView() : nullptr;
  };
  auto* first = add();
  ASSERT_NE(first, nullptr);
  const pj::scene3d::SceneViewWidget::Preview off{};
  const pj::scene3d::SceneViewWidget::Preview on{true, true, true, true, true, true};
  edit(false, false);
  EXPECT_EQ(first->preview(), off);
  edit(false, true);
  EXPECT_EQ(first->preview(), on);
  auto* second = add();
  ASSERT_NE(second, nullptr);
  EXPECT_EQ(second->preview(), on);
  edit(true, true);
  EXPECT_EQ(first->preview(), off);
  EXPECT_EQ(second->preview(), off);
}
}  // namespace
