// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_plotting/PlotYRangePanel.h"

#include <QSignalBlocker>
#include <cmath>

#include "pj_plotting/PlotWidget.h"
#include "pj_widgets/DoubleScrubber.h"
#include "pj_widgets/FrameworkTokens.h"
#include "ui_PlotYRangePanel.h"

namespace PJ {

namespace {
// The scrubber needs finite bounds; any plotted value fits.
constexpr double kScrubberBound = 1e15;
}  // namespace

PlotYRangePanel::PlotYRangePanel(QWidget* parent) : QWidget(parent), ui_(std::make_unique<Ui::PlotYRangePanel>()) {
  ui_->setupUi(this);
  // Same inset and spacing as the Scene3D panel's rows.
  ui_->yRangeGrid->setContentsMargins(
      theme::space(theme::Space::Comfortable), theme::space(theme::Space::Snug),
      theme::space(theme::Space::Comfortable), theme::space(theme::Space::Snug));
  ui_->yRangeGrid->setHorizontalSpacing(theme::space(theme::Space::Comfortable));
  ui_->yRangeGrid->setVerticalSpacing(theme::space(theme::Space::Snug));
  ui_->yRangeGrid->setColumnStretch(1, 1);
  for (DoubleScrubber* scrubber : {ui_->scrubYMax, ui_->scrubYMin}) {
    scrubber->setRange(-kScrubberBound, kScrubberBound);
    scrubber->setDecimals(3);
    connect(scrubber, &DoubleScrubber::valueChanged, this, &PlotYRangePanel::apply);
    connect(scrubber, &DoubleScrubber::editingFinished, this, &PlotYRangePanel::limitsCommitted);
  }
  for (QCheckBox* check : {ui_->checkYMax, ui_->checkYMin}) {
    connect(check, &QCheckBox::toggled, this, [this]() {
      apply();
      emit limitsCommitted();
    });
  }
  setEnabled(false);
}

PlotYRangePanel::~PlotYRangePanel() = default;

void PlotYRangePanel::setPlot(PlotWidget* plot) {
  // A layout restore re-binds the plot it kept, with a new view and limits but no rectChanged: always re-read.
  if (plot_ != plot) {
    disconnect(rect_connection_);
    plot_ = plot;
    if (plot_ != nullptr) {
      rect_connection_ = connect(plot_, &PlotWidget::rectChanged, this, [this]() { syncFromPlot(); });
    }
  }
  setEnabled(plot_ != nullptr);
  syncFromPlot();
}

void PlotYRangePanel::onChromeMetricsChanged(const ChromeMetrics& metrics) {
  ui_->yRangeHeader->onChromeMetricsChanged(metrics);
}

void PlotYRangePanel::syncFromPlot() {
  const QSignalBlocker block_max_check(ui_->checkYMax);
  const QSignalBlocker block_min_check(ui_->checkYMin);
  const QSignalBlocker block_max(ui_->scrubYMax);
  const QSignalBlocker block_min(ui_->scrubYMin);
  if (plot_ == nullptr) {
    ui_->checkYMax->setChecked(false);
    ui_->checkYMin->setChecked(false);
    return;
  }
  const PlotWidgetBase::YLimits& limits = plot_->yLimits();
  // Qwt's view rect is y-up: top() is the axis maximum.
  const QRectF view = plot_->currentBoundingRect();
  const double axis_max = view.top();
  const double axis_min = view.bottom();
  ui_->checkYMax->setChecked(limits.max.has_value());
  ui_->checkYMin->setChecked(limits.min.has_value());
  ui_->scrubYMax->setEnabled(limits.max.has_value());
  ui_->scrubYMin->setEnabled(limits.min.has_value());
  ui_->scrubYMax->setValue(limits.max.value_or(axis_max));
  ui_->scrubYMin->setValue(limits.min.value_or(axis_min));
  // A drag step of 1% of the visible span suits any magnitude.
  const double step = std::abs(axis_max - axis_min) / 100.0;
  for (DoubleScrubber* scrubber : {ui_->scrubYMax, ui_->scrubYMin}) {
    scrubber->setSingleStep(step > 0.0 ? step : 0.1);
  }
}

void PlotYRangePanel::apply() {
  ui_->scrubYMax->setEnabled(ui_->checkYMax->isChecked());
  ui_->scrubYMin->setEnabled(ui_->checkYMin->isChecked());
  if (plot_ == nullptr) {
    return;
  }
  PlotWidgetBase::YLimits limits;
  if (ui_->checkYMax->isChecked()) {
    limits.max = ui_->scrubYMax->value();
  }
  if (ui_->checkYMin->isChecked()) {
    limits.min = ui_->scrubYMin->value();
  }
  // ponytail: an inverted pair is ignored, not swapped; the fields keep what the user typed.
  if (limits.min.has_value() && limits.max.has_value() && *limits.min >= *limits.max) {
    return;
  }
  plot_->setYLimits(limits);
  plot_->onZoomOutVerticalTriggered(false);
  syncFromPlot();
}

}  // namespace PJ
