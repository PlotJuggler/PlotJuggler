// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_plotting/CurveTracker.h"

#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_marker.h>
#include <qwt_scale_map.h>
#include <qwt_symbol.h>
#include <qwt_text.h>

#include <QApplication>
#include <QEvent>
#include <QPalette>
#include <QPen>
#include <QSize>
#include <QString>
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
using namespace Qt::StringLiterals;

#include "TrackerTextEngine.h"
#include "pj_plotting/PlotScaleDraw.h"
#include "pj_widgets/AppSettings.h"
#include "pj_widgets/ColorContrast.h"
#include "pj_widgets/FrameworkTokens.h"

namespace PJ {

namespace {

// Curve palettes are tuned to draw on the plot, not to be read as text: on the dark backdrop the default red and blue
// fall under this ratio.
constexpr double kMinTextContrast = 4.5;

// Top vertical speed of the value box, and the glide tick that finishes the move once positions stop arriving.
constexpr double kLabelSpeedPxPerSec = 200.0;
constexpr int kLabelTickMs = 16;
// The glide timer waits this long after a position before ticking: longer than PlaybackEngine's tick (~33 ms), or it
// would repaint between playback positions and multiply the plot's repaint rate.
constexpr int kLabelIdleMs = 50;
// A time line moving farther than this in one position is a seek (a click on the timeline), not playback: the box
// follows it vertically at once.
constexpr double kLabelSnapJumpPx = 20.0;

// The time line reads like the X axis under it: plain seconds, or the clock format the date-time toggle installed there
// (an XY plot keeps plain seconds).
[[nodiscard]] QString trackerTimeText(const QwtPlot* plot, double seconds, int precision) {
  const auto* draw = dynamic_cast<const PlotTimeScaleDraw*>(plot->axisScaleDraw(QwtPlot::xBottom));
  if (draw != nullptr && isWallClock(draw->format())) {
    return formatTimeLabel(seconds, draw->format(), precision);
  }
  return QString::number(seconds, 'f', precision);
}

[[nodiscard]] std::optional<QPointF> referencePointAt(const QwtPlotCurve* curve, std::optional<QPointF> reference) {
  return reference.has_value() ? curvePointAt(curve->data(), reference->x()) : std::nullopt;
}

// Opt-in companion to the legend diagnostics (PJ_PLOT_TEXT_DEBUG=1): report the
// tracker readout's content/visibility/colour whenever it changes, so we can
// tell whether a vanished "time: ..." box is empty/hidden (logic) or fully
// populated yet unpainted (a canvas text-rendering failure shared with the legend).
void logTrackerText(const void* plot, bool visible, const QString& text, const QColor& text_color) {
  const QString sig =
      u"visible=%1 empty=%2 len=%3 text=%4"_s.arg(visible).arg(text.isEmpty()).arg(text.size()).arg(text_color.name());
  static std::map<const void*, QString> last_sig;
  auto it = last_sig.find(plot);
  if (it != last_sig.end() && it->second == sig) {
    return;
  }
  last_sig[plot] = sig;
  qWarning("[PJ_PLOT_TEXT_DEBUG] tracker :: %s", qUtf8Printable(sig));
}

}  // namespace

CurveTracker::CurveTracker(QwtPlot* plot, QColor color) : QObject(plot), plot_(plot) {
  line_marker_ = new QwtPlotMarker();
  line_marker_->setLinePen(QPen(color));
  line_marker_->setLineStyle(QwtPlotMarker::VLine);
  line_marker_->setValue(0.0, 0.0);
  line_marker_->attach(plot_);

  text_marker_ = new QwtPlotMarker();
  text_marker_->attach(plot_);

  connect(&label_timer_, &QTimer::timeout, this, [this]() {
    label_timer_.setInterval(kLabelTickMs);
    stepValueBox();
    emit valueBoxMoved();
  });
}

CurveTracker::~CurveTracker() {
  for (auto* marker : point_markers_) {
    marker->detach();
    delete marker;
  }
  point_markers_.clear();
  if (line_marker_ != nullptr) {
    line_marker_->detach();
    delete line_marker_;
  }
  if (text_marker_ != nullptr) {
    text_marker_->detach();
    delete text_marker_;
  }
}

void CurveTracker::setParameter(Parameter parameter) {
  if (parameter_ == parameter) {
    return;
  }
  parameter_ = parameter;
  setPosition(previous_tracker_point_);
}

void CurveTracker::setEnabled(bool enable) {
  visible_ = enable;
  if (!enable) {
    label_shown_ = false;
  }
  line_marker_->setVisible(enable);
  // Gate the box on the parameter here rather than force it visible — that is
  // what stopped a re-enabled line-only tracker (when a curve is added, or on
  // layout restore) from resurrecting a stale "time : …" box. We deliberately
  // don't route through setPosition()'s richer in-view check: callers like
  // PlotWidget::addCurve() re-enable before the view is fit, which would
  // wrongly hide a line+value box until the next scrub.
  text_marker_->setVisible(enable && valueBoxAllowed());
  for (auto* marker : point_markers_) {
    marker->setVisible(enable);
  }
}

void CurveTracker::setPosition(const QPointF& tracker_position) {
  if (plot_ == nullptr) {
    return;
  }
  if (watched_canvas_ != plot_->canvas() && plot_->canvas() != nullptr) {
    watched_canvas_ = plot_->canvas();
    watched_canvas_->installEventFilter(this);
  }
  const auto fw_theme = theme::appTheme();

  const QwtPlotItemList curves = plot_->itemList(QwtPlotItem::Rtti_PlotCurve);
  line_marker_->setValue(tracker_position);

  QRectF view_rect;
  view_rect.setBottom(plot_->canvasMap(QwtPlot::yLeft).s1());
  view_rect.setTop(plot_->canvasMap(QwtPlot::yLeft).s2());
  view_rect.setLeft(plot_->canvasMap(QwtPlot::xBottom).s1());
  view_rect.setRight(plot_->canvasMap(QwtPlot::xBottom).s2());

  while (point_markers_.size() > static_cast<std::size_t>(curves.size())) {
    point_markers_.back()->detach();
    delete point_markers_.back();
    point_markers_.pop_back();
  }
  while (point_markers_.size() < static_cast<std::size_t>(curves.size())) {
    auto* marker = new QwtPlotMarker();
    marker->attach(plot_);
    point_markers_.push_back(marker);
  }

  // The value box is the canvas colour at partial alpha, so its text reads against the canvas colour itself.
  const QColor canvas_color = plot_->canvasBackground().color();

  struct LineParts {
    QColor color;  // text ink: the curve colour, lightened on the dark theme until it reads on the box
    QString value;
    QString delta;
    QString name;
  };

  std::multimap<double, LineParts> text_lines;
  const int precision = valuePrecision();
  double min_y = std::numeric_limits<double>::max();
  double max_y = std::numeric_limits<double>::lowest();
  int visible_points = 0;

  for (int index = 0; index < curves.size(); ++index) {
    auto* curve = dynamic_cast<QwtPlotCurve*>(curves[index]);
    if (curve == nullptr || !curve->isVisible()) {
      point_markers_[static_cast<std::size_t>(index)]->setVisible(false);
      continue;
    }

    const QColor color = curve->pen().color();
    QwtPlotMarker* point_marker = point_markers_[static_cast<std::size_t>(index)];
    if (point_marker->symbol() == nullptr || point_marker->symbol()->brush().color() != color) {
      point_marker->setSymbol(new QwtSymbol(
          QwtSymbol::Ellipse, color,
          QPen(theme::outline(theme::OutlineRole::Default, theme::OutlineState::Rest, fw_theme)), QSize(5, 5)));
    }

    const auto maybe_point = curvePointAt(curve->data(), tracker_position.x());
    if (!maybe_point.has_value()) {
      point_marker->setVisible(false);
      continue;
    }

    const QPointF point = *maybe_point;
    point_marker->setValue(point);
    if (!view_rect.contains(point) || !visible_) {
      point_marker->setVisible(false);
      continue;
    }

    const auto maybe_reference = referencePointAt(curve, reference_pos_);
    LineParts parts;
    parts.color = fw_theme == theme::Theme::Dark ? inkWithContrast(color, canvas_color, kMinTextContrast) : color;
    parts.value = QString::number(point.y(), 'f', precision);
    parts.name = curve->title().text();
    if (maybe_reference.has_value()) {
      parts.delta = u" (Δ %1)"_s.arg(QString::number(point.y() - maybe_reference->y(), 'f', precision));
    }
    text_lines.insert({point.y(), parts});

    min_y = std::min(min_y, point.y());
    max_y = std::max(max_y, point.y());
    ++visible_points;
    point_marker->setVisible(true);
  }

  QwtText marker_text;
  const QColor text_color = plot_->palette().color(QPalette::WindowText);
  QString time_delta;
  if (reference_pos_.has_value()) {
    time_delta = u" (Δ %1)"_s.arg(QString::number(tracker_position.x() - reference_pos_->x(), 'f', precision));
  }
  value_box_rows_.clear();
  value_box_rows_.push_back(
      {.ink = text_color,
       .text = u"time : %1%2"_s.arg(trackerTimeText(plot_, tracker_position.x(), precision), time_delta)});

  if (valueBoxAllowed()) {
    // The label's rows carry cells: the values, and the deltas when a reference is set, are right-aligned columns.
    std::vector<ValueBoxRow> label_rows = value_box_rows_;
    for (auto it = text_lines.rbegin(); it != text_lines.rend(); ++it) {
      const LineParts& parts = it->second;
      const QString tail = parameter_ == kValue ? QString() : u" : "_s + parts.name;
      value_box_rows_.push_back({.ink = parts.color, .text = parts.value + parts.delta + tail});
      QString cells = parts.value + kValueBoxCellSeparator;
      if (reference_pos_.has_value()) {
        cells += parts.delta + kValueBoxCellSeparator;
      }
      // A separator inside a curve's name would open another column.
      label_rows.push_back({.ink = parts.color, .text = cells + QString(tail).replace(kValueBoxCellSeparator, u' ')});
    }
    marker_text = valueBoxLabel(label_rows);

    // Canvas colour with alpha: a white veil on the light theme, a dark one on dark, so the WindowText ink above reads
    // against it (and the curve-colour ink on the dark theme, lifted to kMinTextContrast).
    QColor background_color = canvas_color;
    background_color.setAlpha(200);
    marker_text.setBackgroundBrush(background_color);
    marker_text.setBorderPen(QPen(Qt::NoPen));
    QFont font = QApplication::font();
    font.setPointSize(9);
    marker_text.setFont(font);
    marker_text.setRenderFlags(parameter_ == kValue ? Qt::AlignCenter : Qt::AlignLeft);
    (void)marker_text.textSize();  // measured before the copy, so the marker's label inherits the cached size
    text_marker_->setLabel(marker_text);
    text_marker_->setLabelAlignment(Qt::AlignRight);
    text_marker_->setXValue(tracker_position.x() + view_rect.width() * 0.02);
  }

  if (visible_points > 0) {
    label_value_y_ = 0.5 * (max_y + min_y);
    label_target_y_ = boxAnchorY(marker_text.textSize().height());
  }

  // The box's width in plot units, through the map the canvas draws with: the plot widget is wider than the canvas
  // by its axes, and a width taken over it places the box past the canvas edge or over the line. A right-aligned
  // label starts `spacing` pixels after its position (QwtPlotMarker::drawLabel), so the gap is part of the width.
  const QwtScaleMap x_map = plot_->canvasMap(QwtPlot::xBottom);
  const double units_per_pixel = x_map.pDist() != 0.0 ? std::abs(x_map.sDist() / x_map.pDist()) : 0.0;
  const double text_width = (marker_text.textSize().width() + text_marker_->spacing() + 1.0) * units_per_pixel;
  if ((text_marker_->boundingRect().right() + text_width) > view_rect.right()) {
    // Left of the line. A box wider than the room there starts at the canvas's left edge, so it keeps its first
    // column and loses the end of its rows.
    text_marker_->setXValue(std::max(view_rect.left(), tracker_position.x() - view_rect.width() * 0.02 - text_width));
  }

  const bool marker_visible = visible_points > 0 && visible_ && valueBoxAllowed();
  const bool seek =
      std::abs(x_map.transform(tracker_position.x()) - x_map.transform(previous_tracker_point_.x())) > kLabelSnapJumpPx;
  if (!marker_visible || !label_shown_ || seek) {
    label_timer_.stop();
    text_marker_->setYValue(label_target_y_);
  } else {
    if (label_timer_.isActive()) {
      stepValueBox();
    } else {
      label_clock_.start();
    }
    // Restarted on every position, so during playback the owner's own repaint shows each step and the timer only
    // fires once positions stop.
    if (text_marker_->yValue() != label_target_y_) {
      label_timer_.start(kLabelIdleMs);
    }
  }
  label_shown_ = marker_visible;
  text_marker_->setVisible(marker_visible);
  if (qEnvironmentVariableIsSet("PJ_PLOT_TEXT_DEBUG")) {
    logTrackerText(plot_, marker_visible, valueBoxText(), text_color);
  }
  previous_tracker_point_ = tracker_position;
}

QString CurveTracker::valueBoxText() const {
  QStringList lines;
  for (const ValueBoxRow& row : value_box_rows_) {
    lines.push_back(row.text);
  }
  return lines.join(u'\n');
}

bool CurveTracker::valueBoxVisible() const noexcept {
  return text_marker_ != nullptr && text_marker_->isVisible();
}

QRectF CurveTracker::valueBoxRect() const {
  if (!valueBoxVisible() || text_marker_->plot() != plot_) {
    return {};
  }
  // QwtPlotMarker::drawLabel starts a right-aligned label half a pixel plus `spacing` after its position and centres
  // it on the value.
  const QSizeF size = text_marker_->label().textSize();
  const double left =
      plot_->canvasMap(QwtPlot::xBottom).transform(text_marker_->xValue()) + text_marker_->spacing() + 0.5;
  const double center_y = plot_->canvasMap(QwtPlot::yLeft).transform(text_marker_->yValue());
  return {QPointF(left, center_y - 0.5 * size.height()), size};
}

QFont CurveTracker::valueBoxFont() const {
  return text_marker_->label().font();
}

double CurveTracker::valueBoxY() const {
  return text_marker_->yValue();
}

double CurveTracker::boxAnchorY(double box_height_px) const {
  // QwtPlotMarker centres the box on its value: near the top or bottom of the view, half of it would leave the canvas.
  const QwtScaleMap y_map = plot_->canvasMap(QwtPlot::yLeft);
  const double half_height_px = 0.5 * box_height_px;
  const double low_px = std::min(y_map.p1(), y_map.p2()) + half_height_px;
  const double high_px = std::max(y_map.p1(), y_map.p2()) - half_height_px;
  // Not on a canvas shorter than the box, which includes one not laid out yet, where invTransform() divides by zero.
  if (const double value_px = y_map.transform(label_value_y_);
      low_px < high_px && (value_px < low_px || value_px > high_px)) {
    return y_map.invTransform(std::clamp(value_px, low_px, high_px));
  }
  return label_value_y_;
}

bool CurveTracker::eventFilter(QObject* watched, QEvent* event) {
  // The resize arrives after QwtPlot::updateLayout placed the scales, so canvasMap() is already the new one. Not a
  // glide: the box was not moving, the canvas was.
  if (event->type() == QEvent::Resize && watched == watched_canvas_ && label_shown_) {
    label_timer_.stop();
    label_target_y_ = boxAnchorY(text_marker_->label().textSize().height());
    text_marker_->setYValue(label_target_y_);
  }
  return QObject::eventFilter(watched, event);
}

void CurveTracker::stepValueBox() {
  const double dt_sec = static_cast<double>(label_clock_.restart()) * 1e-3;
  const QwtScaleMap map = plot_->canvasMap(QwtPlot::yLeft);
  const double current_px = map.transform(text_marker_->yValue());
  const double target_px = map.transform(label_target_y_);
  const double max_step_px = kLabelSpeedPxPerSec * dt_sec;
  // A canvas not laid out yet has a zero pixel span, where invTransform() divides by zero.
  if (std::abs(map.pDist()) < 1.0 || std::abs(target_px - current_px) <= max_step_px) {
    text_marker_->setYValue(label_target_y_);
    label_timer_.stop();
    return;
  }
  text_marker_->setYValue(map.invTransform(current_px + std::copysign(max_step_px, target_px - current_px)));
}

void CurveTracker::setReferencePosition(std::optional<QPointF> reference_pos) {
  reference_pos_ = reference_pos;
  redraw();
}

std::optional<QPointF> curvePointAt(const PlotSeries* series, double x) {
  if (series == nullptr || series->size() == 0) {
    return std::nullopt;
  }
  if (series->size() == 1) {
    return series->sample(0);
  }

  std::size_t low = 0;
  std::size_t high = series->size();
  while (low < high) {
    const std::size_t mid = low + (high - low) / 2;
    if (series->sample(mid).x() <= x) {
      low = mid + 1;
    } else {
      high = mid;
    }
  }

  if (low == 0) {
    return series->sample(0);
  }
  if (low >= series->size()) {
    return series->sample(series->size() - 1);
  }

  const QPointF left = series->sample(low - 1);
  const QPointF right = series->sample(low);
  const double middle_x = (left.x() + right.x()) * 0.5;
  return x < middle_x ? left : right;
}

}  // namespace PJ
