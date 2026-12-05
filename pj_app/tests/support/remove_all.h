#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// "Remove all Datasets" as a user runs it: the request, then an answer to the question it asks first. Also the State
// Transitions strip the removal tests restore for a file that is not loaded.

#include <gtest/gtest.h>

#include <QDomDocument>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <QWidget>
#include <functional>

#include "event_pump_test_utils.h"
#include "modal_answerer.h"
#include "pj_plotting/DockWidget.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/StateTransitionsDockWidget.h"
#include "pj_widgets/VisualizationKind.h"
#include "ui/CurveListPanel.h"

namespace pj_app_test {

// Runs `request` (the Datasets menu's "Remove all Datasets", or trash covering every curve) and clicks
// `button` in the question it asks: "Remove all" removes everything, "Cancel" nothing. Expects exactly one question.
inline void answerRemoveAll(
    const std::function<void()>& request, const QString& button = QStringLiteral("Remove all")) {
  ModalAnswerer answerer;
  int questions = 0;
  answerer.next(messageBoxWithButton({QStringLiteral("Remove all")}), [&questions, &button](QWidget* box) {
    ++questions;
    clickMessageBoxButton(box, {button});
  });
  request();
  PJ::test::pumpUntil([&questions] { return questions > 0; });
  EXPECT_EQ(questions, 1) << "\"Remove all Datasets\" did not ask first";
}

// The Datasets menu's "Remove all Datasets", confirmed.
inline void removeAllFromTheMenu(PJ::CurveListPanel& panel) {
  answerRemoveAll([&panel] { emit panel.clearAllCurvesRequested(); });
}

// Trash covering every curve, confirmed.
inline void trashEveryDataset(PJ::CurveListPanel& panel) {
  answerRemoveAll([&panel] { emit panel.trashRequested({}, /*covers_all=*/true); });
}

// Turns `dock` into a State Transitions strip holding a series a layout restored for robot.csv, which is not loaded.
// Null when the strip could not be made.
[[nodiscard]] inline QPointer<PJ::StateTransitionsDockWidget> stripWaitingForRobotCsv(
    PJ::PlotDocker& docker, PJ::DockWidget& dock) {
  emit docker.objectFamilyRequested(&dock, PJ::VisualizationKind::kStateTransitions);
  PJ::IDataWidget* widget = dock.objectWidget();
  QPointer<PJ::StateTransitionsDockWidget> strip =
      widget != nullptr ? qobject_cast<PJ::StateTransitionsDockWidget*>(widget->widget()) : nullptr;
  EXPECT_FALSE(strip.isNull());
  if (strip.isNull()) {
    return strip;
  }
  QDomDocument doc;
  EXPECT_TRUE(doc.setContent(QStringLiteral(
      "<state_transitions><series dataset_id=\"999\" dataset_source=\"robot.csv\" topic=\"/mode\" field=\"value\"/>"
      "</state_transitions>")));
  EXPECT_TRUE(strip->xmlLoadState(doc.documentElement()));
  EXPECT_EQ(strip->unresolvedRestores(), QStringList{QStringLiteral("/mode/value")});
  return strip;
}

}  // namespace pj_app_test
