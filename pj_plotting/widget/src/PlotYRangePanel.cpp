// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_plotting/PlotYRangePanel.h"

#include <QPushButton>
#include <QSignalBlocker>
#include <algorithm>
#include <cmath>
#include <limits>

#include "pj_plotting/PlotWidget.h"
#include "pj_widgets/DoubleScrubber.h"
#include "pj_widgets/FrameworkTokens.h"
#include "pj_widgets/SvgUtil.h"
#include "ui_PlotYRangePanel.h"

namespace PJ {

PlotYRangePanel::PlotYRangePanel(QWidget* parent) : QWidget(parent), ui_(std::make_unique<Ui::PlotYRangePanel>()) {
  ui_->setupUi(this);
  // Same inset and spacing as the Scene3D panel's rows; theme tokens, so not in the .ui.
  ui_->yRangeGrid->setContentsMargins(
      theme::space(theme::Space::Comfortable), theme::space(theme::Space::Snug),
      theme::space(theme::Space::Comfortable), theme::space(theme::Space::Snug));
  ui_->yRangeGrid->setHorizontalSpacing(theme::space(theme::Space::Comfortable));
  ui_->yRangeGrid->setVerticalSpacing(theme::space(theme::Space::Snug));
  for (DoubleScrubber* scrubber : {ui_->scrubYMax, ui_->scrubYMin}) {
    // Any finite value: a plotted series can hold epoch nanoseconds.
    scrubber->setRange(std::numeric_limits<double>::lowest(), std::numeric_limits<double>::max());
    // Live on every drag tick; an inverted pair waits for the edit to settle, then swaps.
    connect(scrubber, &DoubleScrubber::valueChanged, this, [this]() { static_cast<void>(apply(/*settled=*/false)); });
    connect(scrubber, &DoubleScrubber::editingFinished, this, [this]() {
      static_cast<void>(apply(/*settled=*/true));
      // The drag ticks already applied the limits: the step covers them (the history skips an unchanged state).
      if (plot_ != nullptr) {
        emit plot_->undoableChange();
      }
    });
  }
  for (QCheckBox* check : {ui_->checkYMax, ui_->checkYMin}) {
    connect(check, &QCheckBox::toggled, this, [this]() {
      if (apply(/*settled=*/true) && plot_ != nullptr) {
        emit plot_->undoableChange();
      }
    });
  }
  // PJ3's "Default Limits": both edges follow the data again.
  ui_->yRangeHeader->trailingButton()->setToolTip(tr("Default limits: Max and Min follow the data"));
  connect(ui_->yRangeHeader->trailingButton(), &QPushButton::clicked, this, [this]() {
    if (plot_ != nullptr && plot_->yLimits() != PlotWidgetBase::YLimits{} && plot_->setYLimits({})) {
      emit plot_->undoableChange();
    }
    syncFromPlot();
  });
  setEnabled(false);
}

PlotYRangePanel::~PlotYRangePanel() = default;

void PlotYRangePanel::setPlot(PlotWidget* plot) {
  // A layout restore re-binds the plot it kept, with new limits: always re-read.
  if (plot_ != plot) {
    disconnect(axis_connection_);
    plot_ = plot;
    if (plot_ != nullptr) {
      axis_connection_ = connect(plot_, &PlotWidget::visibleYRangeChanged, this, &PlotYRangePanel::syncFromPlot);
    }
  }
  setEnabled(plot_ != nullptr);
  syncFromPlot();
}

void PlotYRangePanel::onChromeMetricsChanged(const ChromeMetrics& metrics) {
  ui_->yRangeHeader->onChromeMetricsChanged(metrics);
}

void PlotYRangePanel::onStylesheetChanged(const QString& theme) {
  ui_->yRangeHeader->trailingButton()->setIcon(loadSvg(ui_->yRangeHeader->trailingButtonIcon(), theme));
}

void PlotYRangePanel::syncFromPlot() {
  const QSignalBlocker block_max_check(ui_->checkYMax);
  const QSignalBlocker block_min_check(ui_->checkYMin);
  const QSignalBlocker block_max(ui_->scrubYMax);
  const QSignalBlocker block_min(ui_->scrubYMin);
  const PlotWidgetBase::YLimits limits = plot_ != nullptr ? plot_->yLimits() : PlotWidgetBase::YLimits{};
  ui_->checkYMax->setChecked(limits.max.has_value());
  ui_->checkYMin->setChecked(limits.min.has_value());
  ui_->scrubYMax->setEnabled(limits.max.has_value());
  ui_->scrubYMin->setEnabled(limits.min.has_value());
  if (plot_ == nullptr) {
    return;
  }
  // Qwt's view rect is y-up: top() is the axis maximum.
  const QRectF view = plot_->currentBoundingRect();
  const double span = std::abs(view.top() - view.bottom());
  // Enough decimals to read a small span (and to survive an Enter on the shown text); a drag step of 1% of it.
  const int decimals = span > 0.0 ? std::clamp(2 - static_cast<int>(std::floor(std::log10(span))), 3, 12) : 3;
  for (DoubleScrubber* scrubber : {ui_->scrubYMax, ui_->scrubYMin}) {
    scrubber->setDecimals(decimals);
    // ponytail: the step follows the span, so a drag that widens the span speeds up; freeze it per drag if it irks.
    scrubber->setSingleStep(span > 0.0 ? span / 100.0 : 0.1);
  }
  ui_->scrubYMax->setValue(limits.max.value_or(view.top()));
  ui_->scrubYMin->setValue(limits.min.value_or(view.bottom()));
}

bool PlotYRangePanel::apply(bool settled) {
  if (plot_ == nullptr) {
    return false;
  }
  if (ui_->checkYMax->isChecked() && ui_->checkYMin->isChecked() && ui_->scrubYMin->value() > ui_->scrubYMax->value()) {
    if (!settled) {
      return false;
    }
    // PJ3's rule: Min above Max swaps the two.
    const double min = ui_->scrubYMin->value();
    const QSignalBlocker block_max(ui_->scrubYMax);
    const QSignalBlocker block_min(ui_->scrubYMin);
    ui_->scrubYMin->setValue(ui_->scrubYMax->value());
    ui_->scrubYMax->setValue(min);
  }
  PlotWidgetBase::YLimits limits;
  if (ui_->checkYMax->isChecked()) {
    limits.max = ui_->scrubYMax->value();
  }
  if (ui_->checkYMin->isChecked()) {
    limits.min = ui_->scrubYMin->value();
  }
  const bool accepted = limits != plot_->yLimits() && plot_->setYLimits(limits);
  // Shows what the plot kept: a refused pair (Min equal to Max) reverts.
  syncFromPlot();
  return accepted;
}

}  // namespace PJ
