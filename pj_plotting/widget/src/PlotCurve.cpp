// SPDX-License-Identifier: MPL-2.0
#include "pj_plotting/PlotCurve.h"

#include <qwt_legend_data.h>
#include <qwt_painter.h>
#include <qwt_point_mapper.h>
#include <qwt_scale_map.h>
#include <qwt_text.h>

#include <QPainter>
#include <algorithm>
#include <cmath>
#include <limits>

namespace PJ {

namespace {

// Qwt 6.3 rounds mapped coordinates to int on an aligned (raster) painter: in Lines under FilterPointsAggressive, in
// Steps and Sticks, and in the pixel-weeded points path. Past the int range that is undefined, and x86 yields INT_MIN
// for either sign, so a line, step or stick to a sample far off a deep zoom leaves the view in the wrong direction or
// vanishes.
constexpr double kIntSafePixel = std::numeric_limits<int>::max() / 2.0;  // headroom for the pen and the canvas offset

// A run's extremes in plot coordinates; a range starts empty.
struct Extent {
  double min = std::numeric_limits<double>::infinity();
  double max = -std::numeric_limits<double>::infinity();
  void add(double value) {
    min = std::min(min, value);
    max = std::max(max, value);
  }
  // Both ends map inside the int range (a scale map is monotonic); a NaN pixel fails the comparison.
  [[nodiscard]] bool mapsInsideInt(const QwtScaleMap& map) const {
    return std::abs(map.transform(min)) < kIntSafePixel && std::abs(map.transform(max)) < kIntSafePixel;
  }
};

// QwtPainter's rounding alignment is a process-wide flag: raster painting runs on the GUI thread only, and the guard
// restores it even when the draw throws.
class RoundingAlignmentOff {
 public:
  RoundingAlignmentOff() : was_on_(QwtPainter::roundingAlignment()) {
    QwtPainter::setRoundingAlignment(false);
  }
  ~RoundingAlignmentOff() {
    QwtPainter::setRoundingAlignment(was_on_);
  }
  RoundingAlignmentOff(const RoundingAlignmentOff&) = delete;
  RoundingAlignmentOff& operator=(const RoundingAlignmentOff&) = delete;

 private:
  bool was_on_;
};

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
  int run_begin = -1;
  Extent run_x;
  Extent run_y;
  // Sticks also draw to the baseline, which Qwt maps and rounds on both axes.
  const auto int_safe = [&]() {
    if (style == QwtPlotCurve::Sticks) {
      run_x.add(baseline());
      run_y.add(baseline());
    }
    return run_x.mapsInsideInt(x_map) && run_y.mapsInsideInt(y_map);
  };
  for (int index = from; index <= to; ++index) {
    const QPointF point = sample(static_cast<size_t>(index));
    if (std::isfinite(point.x()) && std::isfinite(point.y())) {
      if (run_begin < 0) {
        run_begin = index;
        run_x = {};
        run_y = {};
      }
      run_x.add(point.x());
      run_y.add(point.y());
    } else if (run_begin >= 0) {
      drawFiniteRun(painter, style, x_map, y_map, canvas_rect, run_begin, index - 1, int_safe());
      run_begin = -1;
    }
  }
  if (run_begin >= 0) {
    drawFiniteRun(painter, style, x_map, y_map, canvas_rect, run_begin, to, int_safe());
  }
}

void PlotCurve::drawFiniteRun(
    QPainter* painter, int style, const QwtScaleMap& x_map, const QwtScaleMap& y_map, const QRectF& canvas_rect,
    int from, int to, bool int_safe) const {
  if (int_safe) {
    QwtPlotCurve::drawCurve(painter, style, x_map, y_map, canvas_rect, from, to);
  } else if (style == QwtPlotCurve::Lines && testPaintAttribute(FilterPointsAggressive)) {
    // Without it, aligned Lines round in double and still drop consecutive points on the same pixel, so a dense run
    // stays weeded. Qwt has no per-call override; paint runs on the GUI thread only, so the flip cannot be observed.
    auto* self = const_cast<PlotCurve*>(this);
    self->setPaintAttribute(FilterPointsAggressive, false);
    try {
      QwtPlotCurve::drawCurve(painter, style, x_map, y_map, canvas_rect, from, to);
    } catch (...) {
      self->setPaintAttribute(FilterPointsAggressive, true);
      throw;
    }
    self->setPaintAttribute(FilterPointsAggressive, true);
  } else {
    // Unaligned, Qwt keeps Steps and Sticks in double.
    const RoundingAlignmentOff unaligned;
    QwtPlotCurve::drawCurve(painter, style, x_map, y_map, canvas_rect, from, to);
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
  // Past the int range the points are clipped to the canvas and rounded in double, unweeded.
  mapper.setFlag(QwtPointMapper::WeedOutPoints, int_safe);
  const QPolygonF points = mapper.toPointsF(x_map, y_map, data(), from, to);
  QwtPainter::drawPoints(painter, points);
  painter->setPen(line_pen);
}

}  // namespace PJ
