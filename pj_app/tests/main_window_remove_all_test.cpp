// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// "Remove all Datasets" asks first, then restarts the data, from the Datasets menu or from trash with every dataset
// selected. A drop or a restored series that waited for the removed data does not bind when the same stream starts or
// the same file loads again, as it would not after a fresh start, and each route leaves what a restart leaves.
// Removing the last dataset row is an ordinary removal: what waits for a source that is not loaded keeps waiting.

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
#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/writer.hpp"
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
#include "support/remove_all.h"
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
  pj_app_test::answerRemoveAll([&panel] { emit panel.clearAllCurvesRequested(); });
}

void trashEveryDataset(CurveListPanel& panel) {
  pj_app_test::answerRemoveAll([&panel] { emit panel.trashRequested({}, /*covers_all=*/true); });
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

  // "Remove" in the dataset rows' context menu on `dataset_ids`, confirmed.
  void removeDatasetRows(const QList<DatasetId>& dataset_ids) {
    pj_app_test::ModalAnswerer answerer;
    int confirmations = 0;
    answerer.next(pj_app_test::messageBoxWithButton({u"Remove"_s}), [&confirmations](QWidget* box) {
      ++confirmations;
      pj_app_test::clickMessageBoxButton(box, {u"Remove"_s});
    });
    emit panel_->removeDatasetsRequested(dataset_ids);
    test::pumpUntil([this, &dataset_ids] {
      for (const DatasetId id : app().sessionManager().dataEngine().listDatasets()) {
        if (dataset_ids.contains(id)) {
          return false;
        }
      }
      return true;
    });
    EXPECT_EQ(confirmations, 1) << "the removal never asked the user";
  }

  // A State Transitions strip in the first dock, holding a series a layout restored for robot.csv, which is not loaded.
  [[nodiscard]] QPointer<StateTransitionsDockWidget> stripWaitingForRobotCsv() {
    emit docker_->objectFamilyRequested(dock_, VisualizationKind::kStateTransitions);
    QPointer<StateTransitionsDockWidget> strip = stripOf(dock_);
    EXPECT_FALSE(strip.isNull());
    if (strip.isNull()) {
      return strip;
    }
    QDomDocument doc;
    EXPECT_TRUE(doc.setContent(
        u"<state_transitions><series dataset_id=\"999\" dataset_source=\"robot.csv\" topic=\"/mode\" field=\"value\"/>"
        u"</state_transitions>"_s));
    EXPECT_TRUE(strip->xmlLoadState(doc.documentElement()));
    EXPECT_EQ(strip->unresolvedRestores(), QStringList{u"/mode/value"_s});
    return strip;
  }

  // Loads robot.csv with the /mode the strip waits for.
  void loadRobotCsv() {
    const DatasetId loaded = pj_test::createDataset(app(), "robot.csv");
    ASSERT_NE(loaded, 0U);
    ASSERT_NE(pj_test::addScalarTopic(app(), loaded, "/mode"), 0U);
    QApplication::processEvents();
  }

  // Loads other.csv, a file no panel waits for.
  [[nodiscard]] DatasetId loadOtherCsv() {
    const DatasetId loaded = pj_test::createDataset(app(), "other.csv");
    EXPECT_NE(loaded, 0U);
    EXPECT_NE(pj_test::addScalarTopic(app(), loaded, "/speed"), 0U);
    return loaded;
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

// A strip series a layout restored before its file loaded waits for that file; after Remove all the file loads.
TEST_F(MainWindowRemoveAllTest, RemoveAllDatasetsDropsAStripSeriesWaitingForItsFile) {
  const QPointer<StateTransitionsDockWidget> strip = stripWaitingForRobotCsv();
  ASSERT_FALSE(strip.isNull());

  removeAllFromTheMenu(*panel_);
  expectWhatARestartLeaves(*window_);
  ASSERT_FALSE(strip.isNull()) << "a strip stays, as every panel does";
  EXPECT_TRUE(strip->unresolvedRestores().isEmpty()) << "the strip still waits for robot.csv after Remove all";

  loadRobotCsv();
  EXPECT_EQ(strip->controller()->rowCount(), 0) << "the series restored before Remove all bound to robot.csv";
}

// A plot restored with a file's markers hidden keeps the hidden scope while the file is not loaded, and hides that
// file's markers once it loads; after Remove all the file loads with its markers shown.
TEST_F(MainWindowRemoveAllTest, RemoveAllDatasetsDropsAHiddenMarkerScopeWaitingForItsFile) {
  QPointer<PlotWidget> plot = dock_->ensurePlotWidget();
  ASSERT_FALSE(plot.isNull());
  QDomDocument doc;
  ASSERT_TRUE(doc.setContent(
      u"<plot><marker_scope dataset_id=\"999\" dataset_source=\"robot.csv\" scope=\"dataset\" visible=\"false\"/>"
      u"</plot>"_s));
  ASSERT_TRUE(plot->xmlLoadState(doc.documentElement()));
  QDomDocument saved;
  ASSERT_FALSE(plot->xmlSaveState(saved).firstChildElement(u"marker_scope"_s).isNull())
      << "the plot did not keep the scope waiting for robot.csv";

  removeAllFromTheMenu(*panel_);
  expectWhatARestartLeaves(*window_);
  ASSERT_FALSE(plot.isNull());

  loadRobotCsv();
  const auto robot = app().sessionManager().dataEngine().listDatasets();
  ASSERT_EQ(robot.size(), 1U);
  plot->resolvePendingMarkerScopes();
  EXPECT_TRUE(plot->datasetMarkerScopeVisible(robot.front(), MarkerScope::kDataset))
      << "the scope restored before Remove all hid robot.csv's markers";
}

// Paused rows whose dataset the main store no longer lists (a stream that ended while paused, merged into a file
// before its rows were resumed) go too: kept, they make every later resume merge nothing.
TEST_F(MainWindowRemoveAllTest, RemoveAllDatasetsDropsPausedRowsTheMainStoreNoLongerLists) {
  const DatasetId listed = loadOtherCsv();
  ASSERT_NE(listed, 0U);
  DataEngine& paused = PresetTestPeer::streams(*window_).secondaryEngineForTests();
  auto orphan = paused.createDataset(DatasetDescriptor{.source_name = "stream", .time_domain_id = 0});
  ASSERT_TRUE(orphan.has_value()) << orphan.error();
  if (static_cast<DatasetId>(*orphan) == listed) {
    orphan = paused.createDataset(DatasetDescriptor{.source_name = "stream", .time_domain_id = 0});
    ASSERT_TRUE(orphan.has_value()) << orphan.error();
  }
  ASSERT_NE(static_cast<DatasetId>(*orphan), listed) << "the paused dataset must be one the main store does not list";
  DataWriter writer = paused.createWriter();
  auto handle = writer.registerScalarSeries(static_cast<DatasetId>(*orphan), "/late", NumericType::kFloat64);
  ASSERT_TRUE(handle.has_value()) << handle.error();
  writer.appendScalar(*handle, 100, 1.0);
  static_cast<void>(paused.commitChunks(writer.flushAll()));
  ASSERT_FALSE(paused.listDatasets().empty());

  removeAllFromTheMenu(*panel_);
  expectWhatARestartLeaves(*window_);
}

// The question comes before anything goes: Cancel keeps the data and what waits for more, "Remove all" then wipes.
TEST_F(MainWindowRemoveAllTest, RemoveAllDatasetsAsksBeforeItRemovesAnything) {
  const QPointer<StateTransitionsDockWidget> strip = stripWaitingForRobotCsv();
  ASSERT_FALSE(strip.isNull());
  ASSERT_NE(loadOtherCsv(), 0U);

  pj_app_test::answerRemoveAll([this] { emit panel_->clearAllCurvesRequested(); }, u"Cancel"_s);
  EXPECT_EQ(app().sessionManager().dataEngine().listDatasets().size(), 1U) << "Cancel removed the data";
  ASSERT_FALSE(strip.isNull());
  EXPECT_EQ(strip->unresolvedRestores(), QStringList{u"/mode/value"_s}) << "Cancel dropped a series waiting for data";

  removeAllFromTheMenu(*panel_);
  expectWhatARestartLeaves(*window_);
}

// "Remove" on the last dataset row removes that dataset, as on any other row: a series a layout restored for a file
// that is not loaded keeps waiting for it, and binds when it loads.
TEST_F(MainWindowRemoveAllTest, RemovingTheLastDatasetRowKeepsASeriesWaitingForAnotherFile) {
  const QPointer<StateTransitionsDockWidget> strip = stripWaitingForRobotCsv();
  ASSERT_FALSE(strip.isNull());
  const DatasetId other = loadOtherCsv();
  ASSERT_NE(other, 0U);

  removeDatasetRows({other});
  ASSERT_TRUE(app().sessionManager().dataEngine().listDatasets().empty());
  ASSERT_FALSE(strip.isNull());
  EXPECT_EQ(strip->unresolvedRestores(), QStringList{u"/mode/value"_s})
      << "removing the last dataset row dropped a series waiting for robot.csv";

  loadRobotCsv();
  EXPECT_EQ(strip->controller()->rowCount(), 1) << "the waiting series did not bind when robot.csv loaded";
}

#ifdef PJ_WITH_SCENE3D
TEST_F(MainWindowRemoveAllTest, RemoveAllDatasetsDropsAPendingSceneDrop) {
  expectThePendingSceneDropIsGone(removeAllFromTheMenu);
}

TEST_F(MainWindowRemoveAllTest, TrashingEveryDatasetDropsAPendingSceneDrop) {
  expectThePendingSceneDropIsGone(trashEveryDataset);
}
#endif

}  // namespace
}  // namespace PJ
