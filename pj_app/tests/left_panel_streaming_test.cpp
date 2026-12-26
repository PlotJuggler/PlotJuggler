// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Start starts the source the combo shows, whoever set it (a user, a repopulation, a layout), and only a user's pick
// becomes the remembered default. A restored streaming buffer reaches the streams through streamingBufferChanged.
// Which buffer a layout brings is MainWindow's decision, covered in streaming_preset_test.cpp. The recent popup of the
// same panel names files as they are on disk.

#include <gtest/gtest.h>

#include <QAction>
#include <QComboBox>
#include <QDir>
#include <QDomDocument>
#include <QFile>
#include <QMenu>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStringList>
#include <QTemporaryDir>
#include <optional>

#include "pj_widgets/IntScrubber.h"
#include "ui/LeftPanel.h"

using namespace Qt::StringLiterals;

namespace {

QDomElement leftPanelState(QDomDocument& doc, const QString& source) {
  QDomElement element = doc.createElement(u"left_panel_state"_s);
  element.setAttribute(u"sources_tab"_s, u"stream"_s);
  element.setAttribute(u"streaming_source"_s, source);
  return element;
}

QString startedSource(PJ::LeftPanel& panel) {
  QSignalSpy start_spy(&panel, &PJ::LeftPanel::streamingStartRequested);
  auto* start = panel.findChild<QPushButton*>(u"buttonStreamingOptions"_s);
  if (start == nullptr) {
    return u"<no Start button>"_s;
  }
  start->click();
  return start_spy.count() == 1 ? start_spy.first().at(0).toString() : u"<no start>"_s;
}

int spinBoxValue(const PJ::LeftPanel& panel) {
  const auto* spin = panel.findChild<PJ::IntScrubber*>(u"streamingSpinBox"_s);
  return spin != nullptr ? spin->value() : -1;
}

}  // namespace

TEST(LeftPanelStreamingTest, StartStartsTheRestoredSource) {
  QSettings().clear();
  PJ::LeftPanel panel;
  panel.setStreamingSources({u"Dummy Streamer"_s, u"UDP Server"_s});
  ASSERT_EQ(startedSource(panel), u"Dummy Streamer"_s);

  QDomDocument doc;
  panel.restoreSourcesState(leftPanelState(doc, u"UDP Server"_s), std::nullopt);
  EXPECT_EQ(startedSource(panel), u"UDP Server"_s);
  EXPECT_FALSE(QSettings().contains(u"MainWindow.streamingSource"_s)) << "a layout must not change the defaults";

  panel.restoreSourcesState(leftPanelState(doc, u"Not Installed"_s), std::nullopt);
  EXPECT_EQ(startedSource(panel), u"UDP Server"_s);
}

TEST(LeftPanelStreamingTest, OnlyAUserPickBecomesTheDefault) {
  QSettings().clear();
  PJ::LeftPanel panel;
  panel.setStreamingSources({u"Dummy Streamer"_s, u"UDP Server"_s});
  EXPECT_FALSE(QSettings().contains(u"MainWindow.streamingSource"_s));

  auto* combo = panel.findChild<QComboBox*>(u"comboStreaming"_s);
  ASSERT_NE(combo, nullptr);
  combo->setCurrentIndex(1);
  emit combo->textActivated(combo->currentText());  // what QComboBox emits for a user's pick
  EXPECT_EQ(QSettings().value(u"MainWindow.streamingSource"_s).toString(), u"UDP Server"_s);
}

TEST(LeftPanelStreamingTest, RestoredBufferReachesTheStreams) {
  QSettings().clear();
  PJ::LeftPanel panel;
  const int before = spinBoxValue(panel);

  QSignalSpy buffer_spy(&panel, &PJ::LeftPanel::streamingBufferChanged);
  QDomDocument doc;
  panel.restoreSourcesState(leftPanelState(doc, u"Dummy Streamer"_s), std::nullopt);
  EXPECT_EQ(buffer_spy.count(), 0);
  EXPECT_EQ(spinBoxValue(panel), before);

  panel.restoreSourcesState(leftPanelState(doc, u"Dummy Streamer"_s), 20);
  EXPECT_EQ(spinBoxValue(panel), 20);
  ASSERT_EQ(buffer_spy.count(), 1);
  EXPECT_EQ(buffer_spy.takeFirst().at(0).toInt(), 20);

  EXPECT_FALSE(panel.saveSourcesState(doc, /*stream_bound=*/false).hasAttribute(u"streaming_buffer"_s));
  EXPECT_EQ(panel.saveSourcesState(doc, /*stream_bound=*/true).attribute(u"streaming_buffer"_s), u"20"_s);
}

TEST(LeftPanelStreamingTest, ClearButtonFollowsStreamingActiveAndEmits) {
  PJ::LeftPanel panel;
  auto* clear = panel.findChild<QPushButton*>(u"buttonStreamingClear"_s);
  ASSERT_NE(clear, nullptr);
  EXPECT_FALSE(clear->isEnabled());

  QSignalSpy spy(&panel, &PJ::LeftPanel::streamingClearRequested);
  clear->click();
  EXPECT_EQ(spy.count(), 0);

  panel.setStreamingActive(true);
  EXPECT_TRUE(clear->isEnabled());
  clear->click();
  EXPECT_EQ(spy.count(), 1);

  panel.setStreamingActive(false);
  EXPECT_FALSE(clear->isEnabled());
}

#ifndef PJ_TARGET_WASM
TEST(LeftPanelRecentMenuTest, AnAmpersandInAFileNameIsShown) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString data_path = QDir(dir.path()).filePath(u"R&D run.csv"_s);
  const QString layout_path = QDir(dir.path()).filePath(u"pitch&roll.xml"_s);
  for (const QString& path : {data_path, layout_path}) {
    ASSERT_TRUE(QFile(path).open(QIODevice::WriteOnly));
  }
  QSettings().clear();
  QSettings().setValue(u"File/recent"_s, QStringList{data_path});
  QSettings().setValue(u"Layout/recent"_s, QStringList{layout_path});

  PJ::LeftPanel panel;
  auto* menu = panel.findChild<QMenu*>(u"PJMenu"_s);
  ASSERT_NE(menu, nullptr);
  emit menu->aboutToShow();

  // In an action's text "&&" shows as '&', and a single one underlines the letter after it instead of showing.
  QAction* file_action = nullptr;
  QStringList texts;
  for (QAction* action : menu->actions()) {
    texts.append(action->text());
    if (action->toolTip() == data_path) {
      file_action = action;
    }
  }
  EXPECT_TRUE(texts.contains(u"R&&D run.csv"_s)) << texts.join(u" | "_s).toStdString();
  EXPECT_TRUE(texts.contains(u"pitch&&roll.xml"_s)) << texts.join(u" | "_s).toStdString();

  ASSERT_NE(file_action, nullptr);
  QSignalSpy selected(&panel, &PJ::LeftPanel::recentFileSelected);
  file_action->trigger();
  ASSERT_EQ(selected.count(), 1);
  EXPECT_EQ(selected.first().at(0).toString(), data_path);
}
#endif
