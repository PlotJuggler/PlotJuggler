// SPDX-License-Identifier: MPL-2.0

// Zoomed far in, the sample just outside the view can map billions of pixels off the canvas. With the curve
// attributes PlotWidgetBase sets, Qwt rounds every mapped point to int on the raster canvas (qwtMapPointsQuad), which
// is undefined past INT_MAX and on x86 saturates to INT_MIN: the line into the view then left at the wrong slope.

#include <gtest/gtest.h>
#include <qwt_scale_map.h>

#include <QImage>
#include <QPainter>

#include "pj_plotting/PlotCurve.h"

namespace {

constexpr int kSize = 101;

// The darkest row of column `x`.
int inkRow(const QImage& image, int x) {
  int best_row = -1;
  int best_gray = 256;
  for (int y = 0; y < kSize; ++y) {
    const int gray = qGray(image.pixel(x, y));
    if (gray < best_gray) {
      best_gray = gray;
      best_row = y;
    }
  }
  return best_row;
}

// The curve as PlotWidgetBase configures it, over a 101 px canvas where pixel = value. Returns the darkest row of
// column 5.
int renderFarSampleLine(double dot_width) {
  PJ::PlotCurve curve(QStringLiteral("c"));
  curve.setDotWidth(dot_width);
  curve.setStyle(QwtPlotCurve::Lines);
  curve.setPen(Qt::black, 1.0);
  curve.setPaintAttribute(QwtPlotCurve::ClipPolygons, true);
  curve.setPaintAttribute(QwtPlotCurve::FilterPointsAggressive, true);
  curve.setRenderHint(QwtPlotItem::RenderAntialiased, true);
  // Pixel = value: the first sample maps to x = -6e9 px, past INT_MIN, and y = -1e9 px, inside it.
  curve.setSamples(QVector<QPointF>{{-6e9, 50.0 - 1e9}, {50.0, 50.0}});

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
  return inkRow(image, 5);
}

// The segment's slope is 1e9 / (6e9 + 50): at x = 5 it sits 7.5 px above the second sample.
const double kExpectedRow = 50.0 - (45.0 * 1e9 / (6e9 + 50.0));

}  // namespace

TEST(PlotCurveFarSample, ALineToASampleFarOffTheCanvasKeepsItsSlope) {
  EXPECT_NEAR(renderFarSampleLine(0.0), kExpectedRow, 1.5);
}

// The dots pass weeds through a pixel matrix that rounds to int as well; the off-canvas dot is undefined behaviour
// there (the sanitizer lane reports it) though it draws nothing.
TEST(PlotCurveFarSample, LinesAndDotsKeepTheSlopeToo) {
  EXPECT_NEAR(renderFarSampleLine(3.0), kExpectedRow, 1.5);
}
