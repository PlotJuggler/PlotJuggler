#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// What a restart leaves, and so what every route that removes every dataset leaves: no data in the stores or the
// pause buffer, no stream, nothing waiting for data that is gone, and an undo history holding only its first state.
// The tabs, docks and panels stay.

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QDomDocument>
#include <QDomElement>
#include <QStringList>

#include "MainWindow.h"
#include "StreamingSourceManager.h"
#include "pj_custom_widgets/CustomWidgetDockWidget.h"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"
#include "pj_scene_common/scene_dock_widget.h"
#include "preset_test_support.h"

namespace PJ {

inline void expectWhatARestartLeaves(MainWindow& window) {
  AppSession& session = PresetTestPeer::session(window);
  StreamingSourceManager& streams = PresetTestPeer::streams(window);
  EXPECT_TRUE(session.sessionManager().dataEngine().listDatasets().empty()) << "datasets in the engine";
  EXPECT_TRUE(session.sessionManager().objectStore().listTopics().empty()) << "object topics";
  EXPECT_TRUE(session.catalogModel().datasets().empty()) << "datasets in the catalog";
  EXPECT_TRUE(streams.secondaryEngineForTests().listDatasets().empty()) << "paused rows";
  EXPECT_TRUE(streams.secondaryStoreForTests().listTopics().empty()) << "paused object entries";
  EXPECT_FALSE(streams.hasActiveSession()) << "a stream still runs";
  EXPECT_FALSE(streams.hasPendingStart()) << "a stream start waits at its dialog";
  const auto* pause = window.findChild<QAbstractButton*>(QStringLiteral("buttonStreamingPause"));
  EXPECT_TRUE(pause == nullptr || !pause->isChecked()) << "streaming stays paused";
  EXPECT_EQ(PresetTestPeer::pendingBindings(window), 0) << "curve drops or wires wait in the binder";
  EXPECT_FALSE(PresetTestPeer::keepsDerivedEntries(window)) << "derived entries a layout kept wait for their input";
  EXPECT_EQ(PresetTestPeer::undoStates(window), 1U) << "undo steps from before";
  EXPECT_EQ(PresetTestPeer::redoStates(window), 0U) << "redo steps from before";
  for (PlotWidget* plot : window.findChildren<PlotWidget*>()) {
    EXPECT_EQ(plot->pendingCurveIntentCount(), 0U) << "a plot waits to bind a curve drop";
    // With no dataset left, a hidden <marker_scope> a plot still saves is one waiting for its file to load.
    QDomDocument doc;
    EXPECT_TRUE(plot->xmlSaveState(doc).firstChildElement(QStringLiteral("marker_scope")).isNull())
        << "a plot waits to hide a file's markers";
  }
  for (const SceneDockWidget* scene : window.findChildren<SceneDockWidget*>()) {
    EXPECT_FALSE(scene->hasPendingRestoreDemands()) << "a scene waits for its data";
  }
  for (const DockWidget* dock : window.findChildren<DockWidget*>()) {
    EXPECT_EQ(dock->unresolvedRestores(), QStringList{}) << "a panel waits for its data";
  }
  for (const CustomWidgetDockWidget* panel : window.findChildren<CustomWidgetDockWidget*>()) {
    EXPECT_TRUE(panel->pendingDemands().empty()) << "a Custom Widget wire waits for its data";
  }
}

}  // namespace PJ
