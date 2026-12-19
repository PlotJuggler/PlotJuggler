// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#include "ui/PlotConfigPanel.h"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QLayout>
#include <QSignalBlocker>
#include <array>
#include <span>
#include <utility>

#include "pj_plotting/CurveEditor.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_plotting/PlotYRangePanel.h"
#include "pj_widgets/FlowLayout.h"
#include "pj_widgets/FrameworkTokens.h"
#include "pj_widgets/SectionHeaderBand.h"
#include "pj_widgets/SvgButton.h"
#include "ui_PlotConfigPanel.h"

namespace PJ {

namespace {

struct ButtonSpec {
  const char* object_name;
  const char* icon_path;
  const char* tooltip;
  int id;  // the button group id: the LineWidth value, or the CurveStyle value
};

constexpr std::array<ButtonSpec, 4> kWidthButtons{{
    {"globalWidth1_0", ":/resources/svg/line_width_1_0.svg", QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Line width 1.0"),
     int(LineWidth::kPoints10)},
    {"globalWidth1_5", ":/resources/svg/line_width_1_5.svg", QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Line width 1.5"),
     int(LineWidth::kPoints15)},
    {"globalWidth2_0", ":/resources/svg/line_width_2_0.svg", QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Line width 2.0"),
     int(LineWidth::kPoints20)},
    {"globalWidth3_0", ":/resources/svg/line_width_3_0.svg", QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Line width 3.0"),
     int(LineWidth::kPoints30)},
}};
constexpr std::array<ButtonSpec, 6> kStyleButtons{{
    {"globalStyleLines", ":/resources/svg/style_lines.svg", QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Lines"),
     PlotWidgetBase::kLines},
    {"globalStyleDots", ":/resources/svg/style_dots.svg", QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Dots"),
     PlotWidgetBase::kDots},
    {"globalStyleLinesAndDots", ":/resources/svg/style_lines_and_dots.svg",
     QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Lines and Dots"), PlotWidgetBase::kLinesAndDots},
    {"globalStyleSticks", ":/resources/svg/style_sticks.svg", QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Sticks"),
     PlotWidgetBase::kSticks},
    {"globalStyleSteps", ":/resources/svg/style_steps.svg", QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Steps (pre)"),
     PlotWidgetBase::kSteps},
    {"globalStyleStepsInverted", ":/resources/svg/style_steps_inverted.svg",
     QT_TRANSLATE_NOOP("PJ::PlotConfigPanel", "Steps (post)"), PlotWidgetBase::kStepsInverted},
}};

// One exclusive, checkable button per spec in `strip`, in a FlowLayout: the strip wraps when the panel is narrow.
// Height-for-width lets the strip grow when it wraps; without it the parent asks for one row and clips the rest.
QButtonGroup* buildStrip(QWidget* strip, std::span<const ButtonSpec> specs) {
  QSizePolicy policy(QSizePolicy::Preferred, QSizePolicy::Minimum);
  policy.setHeightForWidth(true);
  strip->setSizePolicy(policy);
  const int none = PJ::theme::space(theme::Space::None);
  auto* flow = new FlowLayout(strip, /*margin=*/none, /*h_spacing=*/none, /*v_spacing=*/none);
  auto* group = new QButtonGroup(strip);
  group->setExclusive(true);
  for (const ButtonSpec& spec : specs) {
    auto* button = new SvgButton(strip);
    button->setObjectName(QString::fromLatin1(spec.object_name));
    button->setIconPath(QString::fromLatin1(spec.icon_path));
    button->setToolTip(PlotConfigPanel::tr(spec.tooltip));
    button->setCheckable(true);
    button->setChecked(&spec == specs.data());
    button->setEnabled(false);
    flow->addWidget(button);
    group->addButton(button, spec.id);
  }
  return group;
}

// Checks without emitting: a passive resync must not refresh the preview panels.
void checkSilently(QButtonGroup* group, int id) {
  if (auto* button = group->button(id)) {
    const QSignalBlocker blocker(group);
    button->setChecked(true);
  }
}

}  // namespace

PlotConfigPanel::PlotConfigPanel(QWidget* parent) : QWidget(parent), ui_(std::make_unique<Ui::PlotConfigPanel>()) {
  ui_->setupUi(this);
  width_group_ = buildStrip(ui_->curveWidthStrip, kWidthButtons);
  style_group_ = buildStrip(ui_->curveStyleStrip, kStyleButtons);

  connect(width_group_, &QButtonGroup::idClicked, this, [this](int id) {
    if (PlotWidget* bound = plot()) {
      bound->setLineWidth(static_cast<LineWidth>(id));
      emit bound->undoableChange();
    }
    emit curveDefaultsChosen();
  });
  connect(style_group_, &QButtonGroup::idClicked, this, [this](int style) {
    if (PlotWidget* bound = plot()) {
      bound->setDefaultStyle(static_cast<PlotWidgetBase::CurveStyle>(style));
      emit bound->undoableChange();
    }
    emit curveDefaultsChosen();
  });
}

PlotConfigPanel::~PlotConfigPanel() = default;

void PlotConfigPanel::bindPlot(PlotWidget* plot) {
  // setPlot ignores the plot the editor already holds, so a re-bind refreshes its rows instead.
  if (plot != nullptr && ui_->curveEditor->plot() == plot) {
    ui_->curveEditor->refresh();
  } else {
    ui_->curveEditor->setPlot(plot);
  }
  ui_->yRangePanel->setPlot(plot);
  for (QButtonGroup* group : {width_group_, style_group_}) {
    for (QAbstractButton* button : group->buttons()) {
      button->setEnabled(plot != nullptr);
    }
  }
  if (plot != nullptr) {
    checkSilently(width_group_, static_cast<int>(plot->lineWidth()));
    checkSilently(style_group_, static_cast<int>(plot->defaultCurveStyle()));
  }
}

PlotWidget* PlotConfigPanel::plot() const {
  return ui_->curveEditor->plot();
}

std::optional<LineWidth> PlotConfigPanel::checkedLineWidth() const {
  const int id = width_group_->checkedId();
  return id >= 0 ? std::optional(static_cast<LineWidth>(id)) : std::nullopt;
}

std::optional<PlotWidgetBase::CurveStyle> PlotConfigPanel::checkedCurveStyle() const {
  const int id = style_group_->checkedId();
  return id >= 0 ? std::optional(static_cast<PlotWidgetBase::CurveStyle>(id)) : std::nullopt;
}

void PlotConfigPanel::showLineWidth(LineWidth width) {
  checkSilently(width_group_, static_cast<int>(width));
}

void PlotConfigPanel::showCurveStyle(PlotWidgetBase::CurveStyle style) {
  checkSilently(style_group_, static_cast<int>(style));
}

void PlotConfigPanel::onStylesheetChanged(QString theme) {
  ui_->yRangePanel->onStylesheetChanged(theme);
  ui_->curveEditor->onStylesheetChanged(std::move(theme));
}

void PlotConfigPanel::onChromeMetricsChanged(const ChromeMetrics& metrics) {
  const int button_extent = metrics.icon_size + metrics.icon_padding;
  // The Curve Width and Curve Style bands are exactly one button row tall, padded like the rest of the panel.
  const int band_extent = button_extent + (2 * metrics.layout_padding);
  const QMargins band_margins(
      metrics.layout_padding, metrics.layout_padding, metrics.layout_padding, metrics.layout_padding);
  for (SectionHeaderBand* band : {ui_->widgetLabelCurveWidth, ui_->widgetLabelCurveStyle}) {
    band->onChromeMetricsChanged(metrics);
    band->setFixedHeight(band_extent);
    if (QLayout* layout = band->layout()) {
      layout->setContentsMargins(band_margins);
      layout->setSpacing(metrics.layout_spacing);
    }
  }
  for (QButtonGroup* group : {width_group_, style_group_}) {
    for (QAbstractButton* button : group->buttons()) {
      button->setIconSize(QSize(metrics.icon_size, metrics.icon_size));
      button->setFixedSize(button_extent, button_extent);
    }
  }
  ui_->curveEditor->onChromeMetricsChanged(metrics);
  ui_->yRangePanel->onChromeMetricsChanged(metrics);
}

}  // namespace PJ
