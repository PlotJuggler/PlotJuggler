// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#include "ui/StateTransitionsConfigPanel.h"

#include <utility>

#include "pj_plotting/CurveEditor.h"
#include "pj_plotting/StateTransitionsDockWidget.h"
#include "ui_StateTransitionsConfigPanel.h"

namespace PJ {

StateTransitionsConfigPanel::StateTransitionsConfigPanel(QWidget* parent)
    : QWidget(parent), ui_(std::make_unique<Ui::StateTransitionsConfigPanel>()) {
  ui_->setupUi(this);
}

StateTransitionsConfigPanel::~StateTransitionsConfigPanel() = default;

void StateTransitionsConfigPanel::bindDock(StateTransitionsDockWidget* dock) {
  ui_->curveEditor->setStateTransitions(dock != nullptr ? dock->controller() : nullptr);
}

void StateTransitionsConfigPanel::onStylesheetChanged(QString theme) {
  ui_->curveEditor->onStylesheetChanged(std::move(theme));
}

void StateTransitionsConfigPanel::onChromeMetricsChanged(const ChromeMetrics& metrics) {
  ui_->curveEditor->onChromeMetricsChanged(metrics);
}

}  // namespace PJ
