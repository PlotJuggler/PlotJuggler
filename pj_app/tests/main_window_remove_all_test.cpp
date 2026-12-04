// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Removing every dataset is a restart, whatever the route: the Datasets menu's "Remove all Datasets", "Remove" on every
// dataset row, trash with every dataset selected. A drop or a restored series that waited for the removed data does
// not bind when the same stream starts or the same file loads again, as it would not after a fresh start, and each
// route leaves what a restart leaves.

#include <gtest/gtest.h>

#include <QApplication>
#include <QDomDocument>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <functional>
#include <memory>

#include "MainWindow.h"
#include "dataset_test_helpers.h"
#include "event_pump_test_utils.h"
#include "pj_base/sdk/object_topic_metadata.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_plotting/StateTransitionsController.h"
#include "pj_plotting/StateTransitionsDockWidget.h"
#include "pj_plotting/TabbedPlotWidget.h"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"
#include "pj_widgets/VisualizationKind.h"
#include "support/modal_answerer.h"
#include "support/preset_test_support.h"
#include "support/restart_check.h"
#include "ui/CurveListPanel.h"
#ifdef PJ_WITH_SCENE3D
#include "pj_scene3d_widgets/Scene3DDockWidget.h"
#endif

using namespace Qt::StringLiterals;

namespace PJ {
namespace {

using RemoveAll = std::function<void(CurveListPanel&)>;

void removeAllFromTheMenu(CurveListPanel& panel) {
  emit panel.clearAllCurvesRequested();
}

void trashEveryDataset(CurveListPanel& panel) {
  emit panel.trashRequested({}, /*covers_all=*/true);
}

class MainWindowRemoveAllTest : public ::testing::Test {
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
    panel_ = window_->findChild<CurveListPanel*>(u"curveListPanel"_s);
    ASSERT_NE(panel_, nullptr);
  }

  [[nodiscard]] AppSession& app() const {
    return PresetTestPeer::session(*window_);
  }

  // "Remove" in the dataset rows' context menu with every row selected, confirmed.
  [[nodiscard]] RemoveAll removeEveryDatasetRow() {
    return [this](CurveListPanel& panel) {
      QList<DatasetId> every_dataset;
      for (const DatasetId id : app().sessionManager().dataEngine().listDatasets()) {
        every_dataset.push_back(id);
      }
      pj_app_test::ModalAnswerer answerer;
      int confirmations = 0;
      answerer.next(pj_app_test::messageBoxWithButton({u"Remove"_s}), [&confirmations](QWidget* box) {
        ++confirmations;
        pj_app_test::clickMessageBoxButton(box, {u"Remove"_s});
      });
      emit panel.removeDatasetsRequested(every_dataset);
      test::pumpUntil([this] { return app().sessionManager().dataEngine().listDatasets().empty(); });
      EXPECT_EQ(confirmations, 1) << "the removal never asked the user";
    };
  }

  // The dataset of a stream that advertised `topic_name` and sent nothing for it yet.
  [[nodiscard]] DatasetId advertisingDataset(const QString& topic_name, sdk::BuiltinObjectType classification) {
    const DatasetId dataset = pj_test::createDataset(app(), "stream", /*own_time_domain=*/true);
    EXPECT_NE(dataset, 0U);
    app().catalogModel().setAdvertisedTopics(dataset, {AdvertisedTopic{topic_name, classification}});
    return dataset;
  }

  // A drop of the advertised scalar topic /future waits on the plot for its first data; after `remove_all` the same
  // stream starts again (a new dataset of the same source) and brings a /future with data.
  void expectThePendingCurveDropIsGone(const RemoveAll& remove_all) {
    const DatasetId streamed = advertisingDataset(u"/future"_s, sdk::BuiltinObjectType::kNone);
    ASSERT_NE(streamed, 0U);
    QPointer<PlotWidget> plot = dock_->ensurePlotWidget();
    ASSERT_FALSE(plot.isNull());
    emit dock_->placeholderTopicDropped(dock_, streamed, u"/future"_s, sdk::BuiltinObjectType::kNone);
    ASSERT_EQ(plot->pendingCurveIntentCount(), 1U);

    remove_all(*panel_);
    expectWhatARestartLeaves(*window_);
    // The plot keeps the drop as workspace state apart from the binder's entry: a saved layout writes it, and the
    // next binding rebuild stages it again.
    if (!plot.isNull()) {
      EXPECT_EQ(plot->pendingCurveIntentCount(), 0U) << "the plot still keeps the drop made before Remove all";
    }

    const DatasetId restarted = pj_test::createDataset(app(), "stream", /*own_time_domain=*/true);
    ASSERT_NE(restarted, 0U);
    ASSERT_NE(pj_test::addScalarTopic(app(), restarted, "/future"), 0U);
    QApplication::processEvents();
    EXPECT_EQ(PresetTestPeer::curveCount(*window_), 0)
        << "the drop made before Remove all bound to the restarted stream";
  }

#ifdef PJ_WITH_SCENE3D
  [[nodiscard]] static Scene3DDockWidget* sceneOf(DockWidget* dock) {
    IDataWidget* widget = dock != nullptr ? dock->objectWidget() : nullptr;
    return widget != nullptr ? qobject_cast<Scene3DDockWidget*>(widget->widget()) : nullptr;
  }

  // A drop of the advertised point cloud /cloud waits on a 3D view for its first data; after `remove_all` the same
  // stream starts again and brings a /cloud.
  void expectThePendingSceneDropIsGone(const RemoveAll& remove_all) {
    const DatasetId streamed = advertisingDataset(u"/cloud"_s, sdk::BuiltinObjectType::kPointCloud);
    ASSERT_NE(streamed, 0U);
    emit docker_->objectFamilyRequested(dock_, VisualizationKind::kScene3D);
    QPointer<Scene3DDockWidget> scene = sceneOf(dock_);
    ASSERT_FALSE(scene.isNull());
    emit dock_->placeholderTopicDropped(dock_, streamed, u"/cloud"_s, sdk::BuiltinObjectType::kPointCloud);
    ASSERT_TRUE(scene->hasPendingRestoreDemands());

    remove_all(*panel_);
    expectWhatARestartLeaves(*window_);
    ASSERT_FALSE(scene.isNull()) << "a 3D view that never held content stays";
    EXPECT_FALSE(scene->hasPendingRestoreDemands()) << "the 3D view still waits for the drop made before Remove all";

    const DatasetId restarted = pj_test::createDataset(app(), "stream", /*own_time_domain=*/true);
    ASSERT_NE(restarted, 0U);
    const auto metadata =
        sdk::ObjectTopicMetadataBuilder().builtinObjectType(sdk::BuiltinObjectType::kPointCloud).build();
    ASSERT_TRUE(metadata.has_value());
    const auto cloud = app().sessionManager().objectStore().registerTopic(
        ObjectTopicDescriptor{.dataset_id = restarted, .topic_name = "/cloud", .metadata_json = *metadata});
    ASSERT_TRUE(cloud.has_value()) << cloud.error();
    app().catalogModel().rebuildFromDatastore();
    QApplication::processEvents();
    EXPECT_TRUE(scene->layers().empty()) << "the drop made before Remove all bound to the restarted stream";
  }
#endif

  [[nodiscard]] static StateTransitionsDockWidget* stripOf(DockWidget* dock) {
    IDataWidget* widget = dock != nullptr ? dock->objectWidget() : nullptr;
    return widget != nullptr ? qobject_cast<StateTransitionsDockWidget*>(widget->widget()) : nullptr;
  }

  QTemporaryDir extensions_dir_;
  std::unique_ptr<MainWindow> window_;
  PlotDocker* docker_ = nullptr;
  DockWidget* dock_ = nullptr;
  CurveListPanel* panel_ = nullptr;
};

TEST_F(MainWindowRemoveAllTest, RemoveAllDatasetsDropsAPendingCurveDrop) {
  expectThePendingCurveDropIsGone(removeAllFromTheMenu);
}

TEST_F(MainWindowRemoveAllTest, TrashingEveryDatasetDropsAPendingCurveDrop) {
  expectThePendingCurveDropIsGone(trashEveryDataset);
}

TEST_F(MainWindowRemoveAllTest, RemovingEveryDatasetRowDropsAPendingCurveDrop) {
  expectThePendingCurveDropIsGone(removeEveryDatasetRow());
}

// A strip series a layout restored before its file loaded waits for that file; after Remove all the file loads.
TEST_F(MainWindowRemoveAllTest, RemoveAllDatasetsDropsAStripSeriesWaitingForItsFile) {
  emit docker_->objectFamilyRequested(dock_, VisualizationKind::kStateTransitions);
  QPointer<StateTransitionsDockWidget> strip = stripOf(dock_);
  ASSERT_FALSE(strip.isNull());
  QDomDocument doc;
  ASSERT_TRUE(doc.setContent(
      u"<state_transitions><series dataset_id=\"999\" dataset_source=\"robot.csv\" topic=\"/mode\" field=\"value\"/>"
      u"</state_transitions>"_s));
  ASSERT_TRUE(strip->xmlLoadState(doc.documentElement()));
  ASSERT_EQ(strip->unresolvedRestores(), QStringList{u"/mode/value"_s});

  removeAllFromTheMenu(*panel_);
  expectWhatARestartLeaves(*window_);
  ASSERT_FALSE(strip.isNull()) << "a strip stays, as every panel does";
  EXPECT_TRUE(strip->unresolvedRestores().isEmpty()) << "the strip still waits for robot.csv after Remove all";

  const DatasetId loaded = pj_test::createDataset(app(), "robot.csv");
  ASSERT_NE(loaded, 0U);
  ASSERT_NE(pj_test::addScalarTopic(app(), loaded, "/mode"), 0U);
  QApplication::processEvents();
  EXPECT_EQ(strip->controller()->rowCount(), 0) << "the series restored before Remove all bound to robot.csv";
}

#ifdef PJ_WITH_SCENE3D
TEST_F(MainWindowRemoveAllTest, RemoveAllDatasetsDropsAPendingSceneDrop) {
  expectThePendingSceneDropIsGone(removeAllFromTheMenu);
}

TEST_F(MainWindowRemoveAllTest, TrashingEveryDatasetDropsAPendingSceneDrop) {
  expectThePendingSceneDropIsGone(trashEveryDataset);
}

TEST_F(MainWindowRemoveAllTest, RemovingEveryDatasetRowDropsAPendingSceneDrop) {
  expectThePendingSceneDropIsGone(removeEveryDatasetRow());
}
#endif

}  // namespace
}  // namespace PJ
