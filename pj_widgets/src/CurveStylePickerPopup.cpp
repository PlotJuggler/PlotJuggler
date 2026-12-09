// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_widgets/CurveStylePickerPopup.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QFont>
#include <QHBoxLayout>
#include <QPushButton>
#include <QVBoxLayout>

#include "pj_widgets/FrameworkTokens.h"
#include "pj_widgets/SectionHeaderBand.h"
#include "pj_widgets/SvgButton.h"

namespace PJ {

CurveStylePickerPopup::CurveStylePickerPopup(QWidget* parent) : QDialog(parent) {
  setWindowFlags(Qt::Popup);

  // Bands and strips run edge to edge, as on the plot-config page; only the reset button sits inside a margin.
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  // Width above style, as the plot-config page's sections.
  width_ = makeSection(layout, tr("Width"));
  style_ = makeSection(layout, tr("Style"));

  reset_button_ = new QPushButton(tr("Reset"), this);
  reset_button_->setFocusPolicy(Qt::NoFocus);
  reset_button_->setAutoDefault(false);
  reset_button_->setEnabled(false);
  auto* reset_row = new QHBoxLayout();
  const int margin = theme::space(theme::Space::Tight);
  reset_row->setContentsMargins(margin, margin, margin, margin);
  reset_row->addWidget(reset_button_);
  layout->addLayout(reset_row);

  connect(style_.group, &QButtonGroup::idClicked, this, &CurveStylePickerPopup::styleChosen);
  connect(width_.group, &QButtonGroup::idClicked, this, &CurveStylePickerPopup::widthChosen);
  connect(reset_button_, &QPushButton::clicked, this, &CurveStylePickerPopup::resetRequested);
  setChromeMetrics(metrics_);
}

CurveStylePickerPopup::Section CurveStylePickerPopup::makeSection(QVBoxLayout* outer, const QString& title) {
  Section section;
  section.header = new SectionHeaderBand(title, this);
  outer->addWidget(section.header);

  auto* strip = new QWidget(this);
  section.strip = new QHBoxLayout(strip);
  section.strip->setSpacing(0);
  section.strip->addStretch(1);  // the buttons stay left, as the plot-config page's flow strips
  section.group = new QButtonGroup(this);
  section.group->setExclusive(true);
  outer->addWidget(strip);
  return section;
}

void CurveStylePickerPopup::setStyleOptions(const QList<Option>& options) {
  setOptions(style_, options);
}

void CurveStylePickerPopup::setWidthOptions(const QList<Option>& options) {
  setOptions(width_, options);
}

void CurveStylePickerPopup::setResetText(const QString& text, const QString& tooltip) {
  reset_button_->setText(text);
  reset_button_->setToolTip(tooltip);
}

void CurveStylePickerPopup::setOptions(Section& section, const QList<Option>& options) {
  for (QAbstractButton* button : section.group->buttons()) {
    section.group->removeButton(button);
    delete button;
  }
  // New buttons go before the trailing stretch.
  int position = 0;
  for (const Option& option : options) {
    auto* button = new SvgButton(option.icon_path, SvgButton::Size::kDefault, section.strip->parentWidget());
    button->setCheckable(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setToolTip(option.tooltip);
    section.strip->insertWidget(position++, button);
    section.group->addButton(button, option.id);
  }
  applyButtonMetrics(section);
}

void CurveStylePickerPopup::setChromeMetrics(const ChromeMetrics& metrics) {
  metrics_ = metrics;
  // As tall as the icon buttons above it.
  reset_button_->setFixedHeight(metrics.icon_size + metrics.icon_padding);
  for (const Section* section : {&style_, &width_}) {
    // A compact band: the band's height is a function of the metrics it is given, so hand it a copy whose icon box is
    // one text line (a title, no icons) instead of the full icon size; the strips keep the real metrics.
    ChromeMetrics band_metrics = metrics;
    band_metrics.icon_padding = 0;
    band_metrics.icon_size = section->header->fontMetrics().height();
    section->header->onChromeMetricsChanged(band_metrics);
    const int padding = metrics.layout_padding;
    section->strip->setContentsMargins(padding, padding, padding, padding);
    applyButtonMetrics(*section);
  }
}

void CurveStylePickerPopup::applyButtonMetrics(const Section& section) const {
  for (QAbstractButton* button : section.group->buttons()) {
    if (auto* svg = qobject_cast<SvgButton*>(button)) {
      svg->setExtent(metrics_.icon_size + metrics_.icon_padding, metrics_.icon_size);
    }
  }
}

void CurveStylePickerPopup::setState(int style_id, int width_id, bool overridden) {
  // An exclusive group cannot uncheck its last button, so an id the strip lacks keeps the previous check.
  if (QAbstractButton* button = style_.group->button(style_id); button != nullptr) {
    button->setChecked(true);
  }
  if (QAbstractButton* button = width_.group->button(width_id); button != nullptr) {
    button->setChecked(true);
  }
  reset_button_->setEnabled(overridden);
}

}  // namespace PJ
