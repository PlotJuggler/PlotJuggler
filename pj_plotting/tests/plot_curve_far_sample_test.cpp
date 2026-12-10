// SPDX-License-Identifier: MPL-2.0

// Zoomed far in, the samples around the view can map billions of pixels off the canvas. Each curve style must still
// draw what is inside the view.

#include <gtest/gtest.h>
#include <qwt_scale_map.h>

#include <QImage>
#include <QPainter>

#include "pj_plotting/PlotCurve.h"

namespace {

constexpr int kSize = 101;

// The curve as PlotWidgetBase configures it, over a 101 px canvas where pixel = value.
QImage render(const QVector<QPointF>& samples, QwtPlotCurve::CurveStyle style, double dot_width = 0.0) {
  PJ::PlotCurve curve(QStringLiteral("c"));
  curve.setDotWidth(dot_width);
  curve.setStyle(style);
  curve.setPen(Qt::black, 1.0);
  curve.setPaintAttribute(QwtPlotCurve::ClipPolygons, true);
  curve.setPaintAttribute(QwtPlotCurve::FilterPointsAggressive, true);
  curve.setRenderHint(QwtPlotItem::RenderAntialiased, true);
  curve.setSamples(samples);

  QwtScaleMap x_map;
  x_map.setScaleInterval(0.0, kSize - 1);
  x_map.setPaintInterval(0.0, kSize - 1);
  QwtScaleMap y_map;
  y_map.setScaleInterval(0.0, kSize - 1);
  y_map.setPaintInterval(0.0, kSize - 1);

  QImage image(kSize, kSize, QImage::Format_ARGB32);
  image.fill(Qt::white);
  QPainter painter(&image);
  curve.draw(&painter, x_map, y_map, QRectF(0, 0, kSize, kSize));
  painter.end();
  return image;
}

// The darkest row of column `x`; -1 when the column holds no ink.
int inkRow(const QImage& image, int x) {
  int best_row = -1;
  int best_gray = 200;
  for (int y = 0; y < kSize; ++y) {
    const int gray = qGray(image.pixel(x, y));
    if (gray < best_gray) {
      best_gray = gray;
      best_row = y;
    }
  }
  return best_row;
}

// A line from (-6e9, 50 - 1e9) to (50, 50): its slope 1e9 / (6e9 + 50) puts it 7.5 px above the second sample at
// x = 5. The first sample's x is past INT_MIN, its y inside the int range.
constexpr double kFarX = -6e9;
constexpr double kFarDy = 1e9;
const QVector<QPointF> kSlopedLine{{kFarX, 50.0 - kFarDy}, {50.0, 50.0}};
const double kSlopedRowAt5 = 50.0 - (45.0 * kFarDy / (50.0 - kFarX));

}  // namespace

TEST(PlotCurveFarSample, ALineToASampleFarOffTheCanvasKeepsItsSlope) {
  EXPECT_NEAR(inkRow(render(kSlopedLine, QwtPlotCurve::Lines), 5), kSlopedRowAt5, 1.5);
}

// The dots pass weeds through a pixel matrix that rounds to int too. The off-canvas dot draws nothing, so only the
// sanitizer lane sees that path's undefined behaviour.
TEST(PlotCurveFarSample, LinesAndDotsKeepTheSlopeToo) {
  EXPECT_NEAR(inkRow(render(kSlopedLine, QwtPlotCurve::Lines, 3.0), 5), kSlopedRowAt5, 1.5);
}

// A flat curve has a zero-height bounding rect: both samples far off either side, the line still crosses the view.
TEST(PlotCurveFarSample, AFlatLineBetweenTwoFarSamplesCrossesTheView) {
  const QImage image = render({{-6e9, 50.0}, {6e9, 50.0}}, QwtPlotCurve::Lines);
  EXPECT_EQ(inkRow(image, 5), 50);
  EXPECT_EQ(inkRow(image, 95), 50);
}

// Steps (pre), the default orientation, jump at the earlier sample: from x = 50 to the right edge at y = 70.
TEST(PlotCurveFarSample, AStepToASampleFarOffTheCanvasHoldsItsValue) {
  const QImage image = render({{50.0, 50.0}, {6e9, 70.0}}, QwtPlotCurve::Steps);
  EXPECT_EQ(inkRow(image, 90), 70);
}

// A stick drops from each sample to the baseline (0), whose x Qwt also maps and rounds: far off an x view near 1e10.
// A vertical stick never draws that x, so only the sanitizer lane sees the undefined rounding.
TEST(PlotCurveFarSample, SticksFarFromTheBaselineStillDraw) {
  PJ::PlotCurve curve(QStringLiteral("c"));
  curve.setStyle(QwtPlotCurve::Sticks);
  curve.setPen(Qt::black, 1.0);
  curve.setSamples(QVector<QPointF>{{1e10 + 50.0, 50.0}});
  QwtScaleMap x_map;
  x_map.setScaleInterval(1e10, 1e10 + kSize - 1);
  x_map.setPaintInterval(0.0, kSize - 1);
  QwtScaleMap y_map;
  y_map.setScaleInterval(0.0, kSize - 1);
  y_map.setPaintInterval(0.0, kSize - 1);
  QImage image(kSize, kSize, QImage::Format_ARGB32);
  image.fill(Qt::white);
  QPainter painter(&image);
  curve.draw(&painter, x_map, y_map, QRectF(0, 0, kSize, kSize));
  painter.end();
  EXPECT_LT(qGray(image.pixel(50, 25)), 128) << "the stick from y = 50 down to the baseline is missing";
}
