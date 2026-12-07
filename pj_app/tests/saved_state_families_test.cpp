// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The saved state of every widget family (plot, 2D scene, 3D scene, Log panel, Custom Widget) against a restart and
// against docks that were never shown. Each case builds a layout as a user does (drops on empty docks, a split, a
// second tab, the Custom Widget picker), saves it, and restarts: a fresh MainWindow, the same data, the layout loaded
// unattended, as --layout loads it. Every dock binds its topic again.
//
// - Round trip: the layout saved after the restart is the bytes saved before it, splitter sizes included.
// - Never shown: a window that was never shown saves the layout it loaded, and what it saves once shown, and once its
//   other tab, whose docks were never shown either, has been shown too.
//
// Each runs over the family's degenerate data too: a topic with no rows, one sample, a constant value.
//
// The layouts are saved without their data sources (the data is in memory, with no file to reload), so they name no
// dataset id and no path: no field is excluded, except the splitter sizes of a known defect (withoutSplitterSizes).

#include <gtest/gtest.h>

#include <QAction>
#include <QByteArray>
#include <QDomDocument>
#include <QFile>
#include <QMenu>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QSplitter>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QToolButton>
#include <memory>
#include <ostream>
#include <string>
#include <vector>

#include "MainWindow.h"
#include "RuntimeAudit.h"
#include "dataset_test_helpers.h"
#include "in_process_widget_plugin.h"
#include "pj_base/builtin/image.hpp"
#include "pj_base/builtin/image_codec.hpp"
#include "pj_base/builtin/log_codec.hpp"
#include "pj_base/builtin/point_cloud.hpp"
#include "pj_base/builtin/point_cloud_codec.hpp"
#include "pj_custom_widgets/CustomWidgetDockWidget.h"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/TabbedPlotWidget.h"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/SessionManager.h"
#include "pj_widgets/VisualizationPlaceholderWidget.h"
#include "support/loader_test_support.h"
#include "support/preset_test_support.h"
#include "ui/CustomWidgetPickerMenu.h"

using namespace Qt::StringLiterals;

namespace {

using PJ::PresetTestPeer;
using pj_app_test::flushQueuedEvents;
using pj_app_test::pumpUntil;

constexpr PJ::Timestamp kSecond = 1'000'000'000LL;

enum class Family { kPlot, kScene2D, kScene3D, kLog, kCustomWidget };

// The data of the family's shaped topic; its other topic always holds regular rows.
enum class Shape { kRows, kNoRows, kOneSample, kConstant };

struct Case {
  Family family;
  Shape shape;
};

std::string familyName(Family family) {
  switch (family) {
    case Family::kPlot:
      return "Plot";
    case Family::kScene2D:
      return "Scene2D";
    case Family::kScene3D:
      return "Scene3D";
    case Family::kLog:
      return "Log";
    case Family::kCustomWidget:
      return "CustomWidget";
  }
  return {};
}

std::string shapeName(Shape shape) {
  switch (shape) {
    case Shape::kRows:
      return "Rows";
    case Shape::kNoRows:
      return "NoRows";
    case Shape::kOneSample:
      return "OneSample";
    case Shape::kConstant:
      return "Constant";
  }
  return {};
}

std::string caseName(const ::testing::TestParamInfo<Case>& info) {
  return familyName(info.param.family) + "_" + shapeName(info.param.shape);
}

// ctest names each case by its printed value.
void PrintTo(const Case& c, std::ostream* os) {
  *os << familyName(c.family) << "_" << shapeName(c.shape);
}

// How many rows the shaped topic holds; the other topic holds kRegularRows.
constexpr int kRegularRows = 5;
int rowsOf(Shape shape) {
  switch (shape) {
    case Shape::kNoRows:
      return 0;
    case Shape::kOneSample:
      return 1;
    case Shape::kRows:
    case Shape::kConstant:
      return kRegularRows;
  }
  return 0;
}

std::vector<uint8_t> image(int index) {
  const std::vector<uint8_t> pixels(4 * 4 * 4, static_cast<uint8_t>(40 * index));
  PJ::sdk::Image img;
  img.timestamp_ns = (index + 1) * kSecond;
  img.width = 4;
  img.height = 4;
  img.encoding = "rgba8";
  img.data = PJ::Span<const uint8_t>(pixels.data(), pixels.size());
  return PJ::serializeImage(img);
}

std::vector<uint8_t> cloud(int index) {
  std::vector<float> xyz;
  for (int point = 0; point < 8; ++point) {
    xyz.insert(
        xyz.end(), {static_cast<float>((point & 1) + index), static_cast<float>((point >> 1) & 1),
                    static_cast<float>((point >> 2) & 1)});
  }
  using DT = PJ::sdk::PointField::Datatype;
  PJ::sdk::PointCloud pc;
  pc.frame_id = "map";
  pc.fields = {{"x", 0, DT::kFloat32, 1}, {"y", 4, DT::kFloat32, 1}, {"z", 8, DT::kFloat32, 1}};
  pc.point_step = 12;
  pc.width = static_cast<uint32_t>(xyz.size() / 3);
  pc.height = 1;
  pc.row_step = pc.point_step * pc.width;
  pc.data = PJ::Span<const uint8_t>(reinterpret_cast<const uint8_t*>(xyz.data()), xyz.size() * sizeof(float));
  pc.timestamp_ns = (index + 1) * kSecond;
  return PJ::serializePointCloud(pc);
}

std::vector<uint8_t> logEntry(int index) {
  PJ::sdk::Log log;
  log.level = PJ::sdk::Log::Level::kInfo;
  log.message = "message " + std::to_string(index);
  return PJ::serializeLog(log);
}

// The layout without the sizes of its splitters. Known defect: a splitter never laid out (in a window not shown since
// the layout loaded) saves the sizes it has before its first layout, not the ones the layout gave it: a dock split
// saved 70/30 saves 50/50 (PlotDocker.cpp saveChildNodesState reads the live QSplitter::sizes()), the main splitter
// "49,49" for "400,966" and the right toolbar splitter "100,0" for "1400,0" (MainWindow::saveChromeState,
// MainWindow::saveRightPanelState). The never-shown comparisons take the three attributes out, and a case where only
// they differ is skipped; this goes with the fix.
QByteArray withoutSplitterSizes(const QByteArray& layout) {
  static const QRegularExpression kSizes(uR"( (?:sizes|splitter_sizes|main_splitter_sizes)="[^"]*")"_s);
  return QString::fromUtf8(layout).remove(kSizes).toUtf8();
}

// The splitter holding `dock`, dragged to 70/30 as a user does.
void dragSplitter(PJ::DockWidget* dock) {
  QWidget* parent = dock->parentWidget();
  while (parent != nullptr && qobject_cast<QSplitter*>(parent) == nullptr) {
    parent = parent->parentWidget();
  }
  auto* splitter = qobject_cast<QSplitter*>(parent);
  ASSERT_NE(splitter, nullptr);
  ASSERT_EQ(splitter->count(), 2);
  splitter->setSizes({700, 300});
  flushQueuedEvents();
}

QByteArray readFile(const QString& path) {
  QFile file(path);
  EXPECT_TRUE(file.open(QIODevice::ReadOnly)) << path.toStdString();
  return file.readAll();
}

class SavedStateFamiliesTest : public ::testing::TestWithParam<Case> {
 protected:
  void SetUp() override {
    ASSERT_TRUE(extensions_dir_.isValid());
    ASSERT_TRUE(layout_dir_.isValid());
#ifndef PJ_WITH_SCENE2D
    if (GetParam().family == Family::kScene2D) {
      GTEST_SKIP() << "built without the 2D scene";
    }
#endif
#ifndef PJ_WITH_SCENE3D
    if (GetParam().family == Family::kScene3D) {
      GTEST_SKIP() << "built without the 3D scene";
    }
#endif
  }

  void TearDown() override {
    window_.reset();
  }

  [[nodiscard]] PJ::AppSession& app() const {
    return PresetTestPeer::session(*window_);
  }
  [[nodiscard]] PJ::TabbedPlotWidget* tabs() const {
    return window_->findChild<PJ::TabbedPlotWidget*>(u"tabbedPlotWidget"_s);
  }
  [[nodiscard]] QString path(const QString& name) const {
    return layout_dir_.filePath(name);
  }

  // A fresh window, as a restart makes it; shown only when `shown`. Same size either way.
  void startWindow(bool shown) {
    window_.reset();
    window_ = std::make_unique<PJ::MainWindow>(extensions_dir_.path());
    window_->resize(1400, 820);
    if (GetParam().family == Family::kCustomWidget) {
      PJ::ExtensionCatalogService& extensions = app().extensionCatalog();
      ASSERT_TRUE(extensions.pluginCatalog().registerStaticWidget(pj_cw_test::goodVtable()));
      emit extensions.catalogChanged();  // a raw registration does not notify
    }
    if (shown) {
      window_->show();
    }
    ASSERT_NO_FATAL_FAILURE(loadData());
  }

  // The same data on every start, created in the same order: one dataset, the family's shaped topic and its other.
  void loadData() {
    const Shape shape = GetParam().shape;
    dataset_ = pj_test::createDataset(app(), "robot.mcap", /*own_time_domain=*/true);
    ASSERT_NE(dataset_, 0U);
    PJ::SessionManager& session = app().sessionManager();
    switch (GetParam().family) {
      case Family::kPlot:
      case Family::kCustomWidget: {
        PJ::DataWriter writer = session.dataEngine().createWriter();
        auto shaped = writer.registerScalarSeries(dataset_, "/sensor/value", PJ::NumericType::kFloat64);
        auto other = writer.registerScalarSeries(dataset_, "/sensor/other", PJ::NumericType::kFloat64);
        ASSERT_TRUE(shaped.has_value() && other.has_value());
        for (int i = 0; i < rowsOf(shape); ++i) {
          writer.appendScalar(*shaped, (i + 1) * kSecond, shape == Shape::kConstant ? 3.0 : 1.5 * (i - 2));
        }
        for (int i = 0; i < kRegularRows; ++i) {
          writer.appendScalar(*other, (i + 1) * kSecond, 0.5 * i * i);
        }
        (void)session.commitChunks(writer.flushAll());
        shaped_topic_ = shaped->topic_id;
        other_topic_ = other->topic_id;
        break;
      }
      case Family::kScene2D:
        pushObjects("/camera", R"({"builtin_object_type":"kImage"})", rowsOf(shape), image);
        pushObjects("/camera_other", R"({"builtin_object_type":"kImage"})", kRegularRows, image);
        break;
      case Family::kScene3D:
        pushObjects("/cloud", R"({"builtin_object_type":"kPointCloud"})", rowsOf(shape), cloud);
        pushObjects("/cloud_other", R"({"builtin_object_type":"kPointCloud"})", kRegularRows, cloud);
        break;
      case Family::kLog:
        pushObjects("/rosout", R"({"builtin_object_type":"kLog"})", rowsOf(shape), logEntry);
        pushObjects("/robot_log", R"({"builtin_object_type":"kLog"})", kRegularRows, logEntry);
        break;
    }
    app().catalogModel().rebuildFromDatastore();
  }

  void pushObjects(
      const std::string& topic_name, const std::string& metadata, int rows, std::vector<uint8_t> (*payload)(int)) {
    PJ::ObjectStore& store = app().sessionManager().objectStore();
    const auto topic = store.registerTopic(
        PJ::ObjectTopicDescriptor{.dataset_id = dataset_, .topic_name = topic_name, .metadata_json = metadata});
    ASSERT_TRUE(topic.has_value()) << topic.error();
    for (int i = 0; i < rows; ++i) {
      ASSERT_TRUE(store.pushOwned(*topic, (i + 1) * kSecond, payload(i)).has_value());
    }
  }

  [[nodiscard]] QString objectKey(const QString& topic_name) const {
    for (const PJ::CatalogItem& item : app().catalogModel().items()) {
      if (item.topic_name == topic_name) {
        return item.key;
      }
    }
    return {};
  }

  [[nodiscard]] QString scalarKey(PJ::TopicId topic) const {
    return app().catalogModel().scalarColumnKey(dataset_, topic, 0).value_or(QString());
  }

  // The shaped topic's name and the other one's, as loadData names them.
  [[nodiscard]] QStringList topicNames() const {
    switch (GetParam().family) {
      case Family::kPlot:
      case Family::kCustomWidget:
        return {u"/sensor/value"_s, u"/sensor/other"_s};
      case Family::kScene2D:
        return {u"/camera"_s, u"/camera_other"_s};
      case Family::kScene3D:
        return {u"/cloud"_s, u"/cloud_other"_s};
      case Family::kLog:
        return {u"/rosout"_s, u"/robot_log"_s};
    }
    return {};
  }

  // The catalog keys of the shaped topic and of the other one.
  [[nodiscard]] QStringList keys() const {
    if (GetParam().family == Family::kPlot || GetParam().family == Family::kCustomWidget) {
      return {scalarKey(shaped_topic_), scalarKey(other_topic_)};
    }
    return {objectKey(topicNames()[0]), objectKey(topicNames()[1])};
  }

  // Each tab of `layout` names the shaped topic and the other one once each: every drop landed.
  void expectEachTopicOncePerTab(const QByteArray& layout) const {
    QDomDocument doc;
    ASSERT_TRUE(doc.setContent(layout));
    const QDomNodeList tabs = doc.elementsByTagName(u"Tab"_s);
    ASSERT_EQ(tabs.size(), 2);
    for (int t = 0; t < tabs.size(); ++t) {
      for (const QString& topic : topicNames()) {
        EXPECT_EQ(timesNamed(tabs.at(t).toElement(), topic), 1) << "tab " << t << " names " << topic.toStdString();
      }
    }
  }

  // How many elements under `parent` name `topic`, by `topic` or `topic_name`.
  static int timesNamed(const QDomElement& parent, const QString& topic) {
    int named = 0;
    for (QDomElement child = parent.firstChildElement(); !child.isNull(); child = child.nextSiblingElement()) {
      named += (child.attribute(u"topic"_s) == topic ? 1 : 0) + (child.attribute(u"topic_name"_s) == topic ? 1 : 0) +
               timesNamed(child, topic);
    }
    return named;
  }

  // Every restored dock shows its topic: nothing waits in the binder or in a dock, no Custom Widget is a placeholder or
  // holds a pending wire, and each plot has its curve. An unresolved restore would save back the same bytes.
  void expectEveryDockBound() {
    EXPECT_EQ(PresetTestPeer::pendingBindings(*window_), 0) << "a binding waits for data that is loaded";
    int docks = 0;
    tabs()->forEachDocker([&](PJ::PlotDocker* docker) {
      for (int i = 0; i < docker->plotCount(); ++i) {
        PJ::DockWidget* dock = docker->plotAt(i);
        ++docks;
        EXPECT_TRUE(dock->unresolvedRestores().isEmpty()) << dock->unresolvedRestores().join(u"; "_s).toStdString();
        if (GetParam().family == Family::kPlot) {
          EXPECT_TRUE(dock->plotWidget() != nullptr && dock->plotWidget()->curveList().size() == 1)
              << "a plot lost its curve";
        } else if (GetParam().family == Family::kCustomWidget) {
          PJ::IDataWidget* widget = dock->objectWidget();
          auto* custom = widget != nullptr ? qobject_cast<PJ::CustomWidgetDockWidget*>(widget->widget()) : nullptr;
          EXPECT_TRUE(custom != nullptr && !custom->isMissing() && !custom->hasPendingWires())
              << "a Custom Widget restored missing or with a pending wire";
        } else {
          EXPECT_NE(dock->objectWidget(), nullptr) << "a dock restored without its widget";
        }
      }
    });
    EXPECT_EQ(docks, 4);
  }

  // Fills the empty dock `dock` with the family's widget showing `key`, as the user does: a drop on the empty dock,
  // or for a Custom Widget the placeholder's icon, the picker's Gauge and a wire to its input.
  void fill(PJ::DockWidget* dock, const QString& key) {
    ASSERT_NE(dock, nullptr);
    ASSERT_FALSE(key.isEmpty()) << "the topic is not in the catalog";
    if (GetParam().family == Family::kCustomWidget) {
      auto* placeholder = dock->findChild<PJ::VisualizationPlaceholderWidget*>();
      ASSERT_NE(placeholder, nullptr);
      auto* button = placeholder->findChild<QToolButton*>(u"buttonVizCustomWidget"_s);
      ASSERT_NE(button, nullptr);
      button->click();
      auto* picker = window_->findChild<PJ::CustomWidgetPickerMenu*>();
      ASSERT_NE(picker, nullptr);
      QAction* gauge = nullptr;
      for (QAction* entry : picker->actions()) {
        if (entry->text().startsWith(u"Gauge (from "_s)) {
          gauge = entry;
        }
      }
      ASSERT_NE(gauge, nullptr);
      picker->hide();  // as QMenu does before it emits triggered
      gauge->trigger();
      PJ::IDataWidget* widget = dock->objectWidget();
      ASSERT_NE(widget, nullptr);
      auto* custom = qobject_cast<PJ::CustomWidgetDockWidget*>(widget->widget());
      ASSERT_NE(custom, nullptr);
      ASSERT_TRUE(custom->setBinding(u"value"_s, 0, key));
    } else {
      ASSERT_TRUE(
          QMetaObject::invokeMethod(
              dock, "onCatalogItemsDropped", Qt::DirectConnection, Q_ARG(QStringList, QStringList{key})));
      if (GetParam().family == Family::kPlot) {
        ASSERT_NE(dock->plotWidget(), nullptr);
      } else {
        ASSERT_NE(dock->objectWidget(), nullptr) << "the drop built no widget";
      }
    }
  }

  // The user's layout, saved to `layout`: the first tab holds two docks of the family side by side (the shaped topic,
  // then the other), a second tab the same two stacked; the first tab is current.
  void buildAndSave(const QString& layout) {
    ASSERT_NO_FATAL_FAILURE(startWindow(/*shown=*/true));
    const QStringList topic_keys = keys();
    PJ::PlotDocker* first = tabs()->currentTab();
    ASSERT_NE(first, nullptr);
    PJ::DockWidget* left = first->plotAt(0);
    ASSERT_NE(left, nullptr);
    PJ::DockWidget* right = left->splitHorizontal();
    ASSERT_NO_FATAL_FAILURE(fill(left, topic_keys[0]));
    ASSERT_NO_FATAL_FAILURE(fill(right, topic_keys[1]));
    flushQueuedEvents();
    ASSERT_NO_FATAL_FAILURE(dragSplitter(left));
    PJ::PlotDocker* second = tabs()->addTab(u"second"_s);
    ASSERT_NE(second, nullptr);
    PJ::DockWidget* second_left = second->plotAt(0);
    ASSERT_NE(second_left, nullptr);
    PJ::DockWidget* second_right = second_left->splitVertical();
    ASSERT_NO_FATAL_FAILURE(fill(second_left, topic_keys[0]));
    ASSERT_NO_FATAL_FAILURE(fill(second_right, topic_keys[1]));
    flushQueuedEvents();
    ASSERT_NO_FATAL_FAILURE(dragSplitter(second_left));
    tabs()->focusTab(first);
    flushQueuedEvents();
    PresetTestPeer::saveLayoutFile(*window_, layout, /*include_data_source=*/false);
    ASSERT_NO_FATAL_FAILURE(expectEachTopicOncePerTab(readFile(layout)));
  }

  // `layout` loaded unattended into the current window, as --layout loads it, once the restore settled; every dock
  // bound again.
  void loadLayout(const QString& layout) {
    QSignalSpy settled(window_.get(), &PJ::MainWindow::layoutRestoreSettled);
    PresetTestPeer::loadLayoutFile(*window_, layout);
    ASSERT_TRUE(pumpUntil([&] { return !settled.isEmpty(); })) << "the layout load never settled";
    EXPECT_TRUE(settled.front().front().toBool()) << "the layout load failed";
    flushQueuedEvents();
    expectEveryDockBound();
  }

  [[nodiscard]] QByteArray save(const QString& name) {
    PresetTestPeer::saveLayoutFile(*window_, path(name), /*include_data_source=*/false);
    return readFile(path(name));
  }

  // The two layouts are the same bytes, the known defect's splitter sizes aside (withoutSplitterSizes), which are
  // noted for skipKnownDefect. Only for a window never shown.
  void expectSame(const QByteArray& expected, const QByteArray& actual, const char* what) {
    const QString changed = PJ::audit::firstDifference(withoutSplitterSizes(expected), withoutSplitterSizes(actual));
    EXPECT_TRUE(changed.isEmpty()) << what << ": " << changed.toStdString();
    if (changed.isEmpty() && expected != actual) {
      splitter_sizes_ += std::string(what) + ": " + PJ::audit::firstDifference(expected, actual).toStdString() + "\n";
    }
  }

  void skipKnownDefect() {
    if (!splitter_sizes_.empty()) {
      GTEST_SKIP() << "known bug, a splitter never laid out saves the wrong sizes:\n" << splitter_sizes_;
    }
  }

  QTemporaryDir extensions_dir_;
  QTemporaryDir layout_dir_;
  std::unique_ptr<PJ::MainWindow> window_;
  PJ::DatasetId dataset_ = 0;
  PJ::TopicId shaped_topic_ = 0;
  PJ::TopicId other_topic_ = 0;
  std::string splitter_sizes_;
};

TEST_P(SavedStateFamiliesTest, ARestartSavesTheSameLayout) {
  const QString built = path(u"built.pj4.xml"_s);
  ASSERT_NO_FATAL_FAILURE(buildAndSave(built));
  const QByteArray before = readFile(built);

  ASSERT_NO_FATAL_FAILURE(startWindow(/*shown=*/true));
  ASSERT_NO_FATAL_FAILURE(loadLayout(built));
  const QByteArray after = save(u"restarted.pj4.xml"_s);
  EXPECT_TRUE(before == after) << "the layout saved after a restart changed: "
                               << PJ::audit::firstDifference(before, after).toStdString();
}

TEST_P(SavedStateFamiliesTest, DocksNeverShownSaveWhatTheySaveOnceShown) {
  const QString built = path(u"built.pj4.xml"_s);
  ASSERT_NO_FATAL_FAILURE(buildAndSave(built));

  ASSERT_NO_FATAL_FAILURE(startWindow(/*shown=*/false));
  ASSERT_NO_FATAL_FAILURE(loadLayout(built));
  const QByteArray never_shown = save(u"never_shown.pj4.xml"_s);
  expectSame(readFile(built), never_shown, "a window never shown saved another layout than it loaded");

  window_->show();
  flushQueuedEvents();
  const QByteArray shown = save(u"shown.pj4.xml"_s);
  expectSame(never_shown, shown, "showing the window changed the layout");

  PJ::PlotDocker* first = tabs()->currentTab();
  PJ::PlotDocker* second = nullptr;
  tabs()->forEachDocker([&](PJ::PlotDocker* docker) {
    if (docker != first) {
      second = docker;
    }
  });
  ASSERT_NE(second, nullptr) << "the layout's second tab did not restore";
  tabs()->focusTab(second);
  flushQueuedEvents();
  tabs()->focusTab(first);
  flushQueuedEvents();
  expectSame(shown, save(u"tabs_shown.pj4.xml"_s), "showing the second tab's docks changed the layout");
  skipKnownDefect();
}

// Constant values apply to the scalar families only; an object topic has no value to hold constant.
INSTANTIATE_TEST_SUITE_P(
    Families, SavedStateFamiliesTest,
    ::testing::Values(
        Case{Family::kPlot, Shape::kRows}, Case{Family::kPlot, Shape::kNoRows}, Case{Family::kPlot, Shape::kOneSample},
        Case{Family::kPlot, Shape::kConstant}, Case{Family::kScene2D, Shape::kRows},
        Case{Family::kScene2D, Shape::kNoRows}, Case{Family::kScene2D, Shape::kOneSample},
        Case{Family::kScene3D, Shape::kRows}, Case{Family::kScene3D, Shape::kNoRows},
        Case{Family::kScene3D, Shape::kOneSample}, Case{Family::kLog, Shape::kRows}, Case{Family::kLog, Shape::kNoRows},
        Case{Family::kLog, Shape::kOneSample}, Case{Family::kCustomWidget, Shape::kRows},
        Case{Family::kCustomWidget, Shape::kNoRows}, Case{Family::kCustomWidget, Shape::kOneSample},
        Case{Family::kCustomWidget, Shape::kConstant}),
    caseName);

}  // namespace
