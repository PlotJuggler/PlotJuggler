// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The 2D and 3D scene pages of the right side panel show the focused scene's layers in its draw order, whatever path
// changed them. A drop of a topic a stream advertised waits for its first data; when two such drops bind in the other
// order, the later bind moves its layer to the position the user dropped it at, and the page follows.

#include <gtest/gtest.h>

#include <QApplication>
#include <QEvent>
#include <QPointer>
#include <QString>
#include <QTemporaryDir>
#include <memory>
#include <vector>

#include "MainWindow.h"
#include "dataset_test_helpers.h"
#include "pj_base/sdk/object_topic_metadata.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/TabbedPlotWidget.h"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"
#include "pj_scene_common/scene_dock_widget.h"
#include "pj_widgets/ConfigPanelHost.h"
#include "pj_widgets/LayerListView.h"
#include "pj_widgets/VisualizationKind.h"
#include "support/preset_test_support.h"
#ifdef PJ_WITH_SCENE2D
#include "ui/Scene2DConfigPanel.h"
#endif
#ifdef PJ_WITH_SCENE3D
#include "ui/Scene3DConfigPanel.h"
#endif

using namespace Qt::StringLiterals;

namespace PJ {
namespace {

struct SceneFamily {
  const char* name;
  VisualizationKind kind;
  sdk::BuiltinObjectType object_type;
};

void PrintTo(const SceneFamily& family, std::ostream* os) {
  *os << family.name;
}

class MainWindowScenePanelTest : public ::testing::TestWithParam<SceneFamily> {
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
  }

  [[nodiscard]] AppSession& app() const {
    return PresetTestPeer::session(*window_);
  }

  // The panel page of the parameter's family, and its layer list.
  [[nodiscard]] QWidget* page() const {
#ifdef PJ_WITH_SCENE2D
    if (GetParam().kind == VisualizationKind::kScene2D) {
      return window_->findChild<Scene2DConfigPanel*>();
    }
#endif
#ifdef PJ_WITH_SCENE3D
    if (GetParam().kind == VisualizationKind::kScene3D) {
      return window_->findChild<Scene3DConfigPanel*>();
    }
#endif
    return nullptr;
  }

  [[nodiscard]] LayerListView* rows() const {
    QWidget* shown = page();
    return shown != nullptr ? shown->findChild<LayerListView*>() : nullptr;
  }

  // An empty view of the parameter's family in the first dock, focused so the side panel shows its page.
  [[nodiscard]] SceneDockWidget* focusedScene() {
    emit docker_->objectFamilyRequested(dock_, GetParam().kind);
    IDataWidget* widget = dock_->objectWidget();
    auto* scene = widget != nullptr ? qobject_cast<SceneDockWidget*>(widget->widget()) : nullptr;
    if (scene != nullptr) {
      emit docker_->dockFocused(dock_);
    }
    return scene;
  }

  // The dataset of a stream that advertised `topics` and sent nothing for them yet.
  [[nodiscard]] DatasetId advertisingStream(const QStringList& topics) {
    const DatasetId dataset = pj_test::createDataset(app(), "stream", /*own_time_domain=*/true);
    EXPECT_NE(dataset, 0U);
    std::vector<AdvertisedTopic> advertised;
    for (const QString& topic : topics) {
      advertised.push_back(AdvertisedTopic{topic, GetParam().object_type});
    }
    app().catalogModel().setAdvertisedTopics(dataset, advertised);
    return dataset;
  }

  // The stream's first message on `topic`.
  void firstDataOn(DatasetId dataset, const std::string& topic) {
    const auto metadata = sdk::ObjectTopicMetadataBuilder().builtinObjectType(GetParam().object_type).build();
    ASSERT_TRUE(metadata.has_value());
    const auto registered = app().sessionManager().objectStore().registerTopic(
        ObjectTopicDescriptor{.dataset_id = dataset, .topic_name = topic, .metadata_json = *metadata});
    ASSERT_TRUE(registered.has_value()) << registered.error();
    app().catalogModel().rebuildFromDatastore();
    QApplication::processEvents();
  }

  [[nodiscard]] static std::vector<qint64> drawOrder(const SceneDockWidget& scene) {
    std::vector<qint64> ids;
    for (const SceneLayerInfo& info : scene.layers()) {
      ids.push_back(info.topic_id.id);
    }
    return ids;
  }

  QTemporaryDir extensions_dir_;
  std::unique_ptr<MainWindow> window_;
  PlotDocker* docker_ = nullptr;
  DockWidget* dock_ = nullptr;
};

// /a is dropped before /b, but /b sends first: the page lists /a above /b, as the view draws them. A row order that
// differs from the draw order also sends the stale order back to the view at the user's next drag.
TEST_P(MainWindowScenePanelTest, RowsFollowTheDrawOrderWhenAnEarlierDropBindsLater) {
  const DatasetId stream = advertisingStream({u"/a"_s, u"/b"_s});
  ASSERT_NE(stream, 0U);
  QPointer<SceneDockWidget> scene = focusedScene();
  ASSERT_FALSE(scene.isNull());
  ASSERT_NE(rows(), nullptr);
  for (const QString& topic : {u"/a"_s, u"/b"_s}) {
    emit dock_->placeholderTopicDropped(dock_, stream, topic, GetParam().object_type);
  }
  ASSERT_TRUE(scene->hasPendingRestoreDemands());

  firstDataOn(stream, "/b");
  ASSERT_EQ(scene->layers().size(), 1U);
  firstDataOn(stream, "/a");
  ASSERT_EQ(scene->layers().size(), 2U);
  ASSERT_EQ(scene->layers().front().display_name, u"/a"_s) << "the view draws the layers in drop order";

  EXPECT_EQ(rows()->order(), drawOrder(*scene));
}

// The user is editing the selected layer's settings when another layer binds: the settings stay the same widget.
TEST_P(MainWindowScenePanelTest, ALayerBindingKeepsTheSelectedLayersSettings) {
  const DatasetId stream = advertisingStream({u"/a"_s, u"/b"_s});
  ASSERT_NE(stream, 0U);
  QPointer<SceneDockWidget> scene = focusedScene();
  ASSERT_FALSE(scene.isNull());
  for (const QString& topic : {u"/a"_s, u"/b"_s}) {
    emit dock_->placeholderTopicDropped(dock_, stream, topic, GetParam().object_type);
  }
  firstDataOn(stream, "/b");
  ASSERT_NE(rows(), nullptr);
  ASSERT_TRUE(rows()->currentId().has_value());
  const qint64 selected = *rows()->currentId();
  auto* host = page()->findChild<ConfigPanelHost*>();
  ASSERT_NE(host, nullptr);
  QPointer<QWidget> settings = host->findChild<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
  ASSERT_FALSE(settings.isNull());

  firstDataOn(stream, "/a");
  ASSERT_EQ(scene->layers().size(), 2U);
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);  // the host deletes a replaced widget later
  EXPECT_EQ(rows()->currentId(), selected);
  EXPECT_FALSE(settings.isNull()) << "the selected layer's settings were rebuilt under the user's hand";
}

// "Clear" in the focused view's menu deletes the view; its page must not keep listing the deleted layers or showing
// the settings of one, whose layer is gone.
TEST_P(MainWindowScenePanelTest, ClearingTheFocusedViewEmptiesItsPage) {
  const DatasetId stream = advertisingStream({u"/a"_s});
  ASSERT_NE(stream, 0U);
  QPointer<SceneDockWidget> scene = focusedScene();
  ASSERT_FALSE(scene.isNull());
  emit dock_->placeholderTopicDropped(dock_, stream, u"/a"_s, GetParam().object_type);
  firstDataOn(stream, "/a");
  ASSERT_EQ(scene->layers().size(), 1U);
  ASSERT_NE(rows(), nullptr);
  ASSERT_EQ(rows()->order().size(), 1U);

  dock_->clearToPlaceholder();
  QApplication::processEvents();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  ASSERT_TRUE(scene.isNull());
  EXPECT_TRUE(rows()->order().empty()) << "the page still lists the layers of a deleted view";
  auto* host = page()->findChild<ConfigPanelHost*>();
  ASSERT_NE(host, nullptr);
  EXPECT_EQ(host->findChild<QWidget*>(QString(), Qt::FindDirectChildrenOnly), nullptr)
      << "the page still shows the settings of a deleted layer";
}

std::vector<SceneFamily> families() {
  std::vector<SceneFamily> out;
#ifdef PJ_WITH_SCENE2D
  out.push_back({"Scene2D", VisualizationKind::kScene2D, sdk::BuiltinObjectType::kImageAnnotations});
#endif
#ifdef PJ_WITH_SCENE3D
  out.push_back({"Scene3D", VisualizationKind::kScene3D, sdk::BuiltinObjectType::kPointCloud});
#endif
  return out;
}

INSTANTIATE_TEST_SUITE_P(
    Families, MainWindowScenePanelTest, ::testing::ValuesIn(families()),
    [](const ::testing::TestParamInfo<SceneFamily>& param_info) { return std::string(param_info.param.name); });
GTEST_ALLOW_UNINSTANTIATED_PARAMETERIZED_TEST(MainWindowScenePanelTest);

}  // namespace
}  // namespace PJ
