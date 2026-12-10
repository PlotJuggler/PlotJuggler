// SPDX-License-Identifier: MPL-2.0
#include "pj_plotting/PlotCurve.h"

#include <qwt_legend_data.h>
#include <qwt_painter.h>
#include <qwt_point_mapper.h>
#include <qwt_scale_map.h>
#include <qwt_text.h>

#include <QPainter>
#include <cmath>
#include <limits>

namespace PJ {

namespace {

// Whether every sample of `curve` maps inside the int range. Qwt rounds mapped points to int on an aligned (raster)
// painter under FilterPointsAggressive and in the pixel-weeded points path, undefined past INT_MAX: a sample far off a
// deep zoom maps there, and x86 saturates it to INT_MIN, bending the line into the view.
bool mapsInsideIntRange(const QwtPlotCurve& curve, const QwtScaleMap& x_map, const QwtScaleMap& y_map) {
  const QRectF bounds = curve.boundingRect();
  if (!bounds.isValid()) {
    return true;  // no finite sample: nothing is mapped
  }
  constexpr double kLimit = std::numeric_limits<int>::max() / 2.0;  // headroom for the pen and the canvas offset
  for (const double pixel :
       {x_map.transform(bounds.left()), x_map.transform(bounds.right()), y_map.transform(bounds.top()),
        y_map.transform(bounds.bottom())}) {
    if (!(std::abs(pixel) < kLimit)) {
      return false;
    }
  }
  return true;
}

}  // namespace

PlotCurve::PlotCurve(const QString& title) : QwtPlotCurve(title) {}

void PlotCurve::setDotWidth(double width) {
  if (dot_width_ != width) {
    dot_width_ = width;
    itemChanged();
  }
}

double PlotCurve::dotWidth() const {
  return dot_width_;
}

bool PlotCurve::setLegendSuffix(const QString& suffix) {
  if (legend_suffix_ == suffix) {
    return false;
  }
  legend_suffix_ = suffix;
  legendChanged();
  return true;
}

QList<QwtLegendData> PlotCurve::legendData() const {
  QList<QwtLegendData> data = QwtPlotCurve::legendData();
  if (!legend_suffix_.isEmpty()) {
    for (QwtLegendData& entry : data) {
      QwtText title = entry.title();
      title.setText(QStringLiteral("%1 (%2)").arg(title.text(), legend_suffix_));
      entry.setValue(QwtLegendData::TitleRole, QVariant::fromValue(title));
    }
  }
  return data;
}

void PlotCurve::drawCurve(
    QPainter* painter, int style, const QwtScaleMap& x_map, const QwtScaleMap& y_map, const QRectF& canvas_rect,
    int from, int to) const {
  // ponytail: one Qwt draw call per finite run, so a series alternating finite and NaN samples costs a call per sample;
  // batch the runs into one path if such data shows up on the raster canvas.
  const bool int_safe = mapsInsideIntRange(*this, x_map, y_map);
  int run_begin = -1;
  for (int index = from; index <= to; ++index) {
    const QPointF point = sample(static_cast<size_t>(index));
    if (std::isfinite(point.x()) && std::isfinite(point.y())) {
      if (run_begin < 0) {
        run_begin = index;
      }
    } else if (run_begin >= 0) {
      drawFiniteRun(painter, style, x_map, y_map, canvas_rect, run_begin, index - 1, int_safe);
      run_begin = -1;
    }
  }
  if (run_begin >= 0) {
    drawFiniteRun(painter, style, x_map, y_map, canvas_rect, run_begin, to, int_safe);
  }
}

void PlotCurve::drawFiniteRun(
    QPainter* painter, int style, const QwtScaleMap& x_map, const QwtScaleMap& y_map, const QRectF& canvas_rect,
    int from, int to, bool int_safe) const {
  if (int_safe || !testPaintAttribute(FilterPointsAggressive)) {
    QwtPlotCurve::drawCurve(painter, style, x_map, y_map, canvas_rect, from, to);
  } else {
    // Without it Qwt maps the line through the double-rounding path; set back before the next paint reads it.
    auto* self = const_cast<PlotCurve*>(this);
    self->setPaintAttribute(FilterPointsAggressive, false);
    QwtPlotCurve::drawCurve(painter, style, x_map, y_map, canvas_rect, from, to);
    self->setPaintAttribute(FilterPointsAggressive, true);
  }
  if (style != QwtPlotCurve::Lines || dot_width_ <= 0.0) {
    return;
  }
  // SquareCap keeps the batched points on the cheap quad-stroking path; RoundCap
  // would turn every zero-length segment back into per-point arc geometry, and
  // FlatCap draws nothing at all for zero-length segments.
  const QPen line_pen = painter->pen();
  QPen dot_pen = line_pen;
  dot_pen.setWidthF(dot_width_);
  dot_pen.setCapStyle(Qt::SquareCap);
  painter->setPen(dot_pen);
  // One drawPoints() batch over pixel-weeded points, not per-sample symbols.
  // QwtPlotCurve::drawDots would not weed: it skips weeding whenever
  // antialiasing is on, as it is on every PJ4 curve. It would then paint one
  // antialiased square per sample, and samples sharing a pixel overdraw the
  // partially covered edge pixels of the same square, darkening the antialiased
  // edges. RoundPoints + WeedOutPoints with a valid bounding rect selects the
  // pixel-matrix path: one dot per covered pixel, which also paints fewer squares.
  QwtPointMapper mapper;
  mapper.setBoundingRect(canvas_rect);
  mapper.setFlag(QwtPointMapper::RoundPoints, true);
  // The pixel-matrix weeding rounds to int; past the int range the points are clipped to the canvas unweeded.
  mapper.setFlag(QwtPointMapper::WeedOutPoints, int_safe);
  const QPolygonF points = mapper.toPointsF(x_map, y_map, data(), from, to);
  QwtPainter::drawPoints(painter, points);
  painter->setPen(line_pen);
}

}  // namespace PJ
