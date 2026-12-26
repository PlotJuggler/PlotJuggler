// SPDX-License-Identifier: MPL-2.0

#include <gtest/gtest.h>
#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_grid.h>

#include <QByteArray>
#include <QPen>
#include <QTransform>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <set>
#include <vector>

#include "PlotRhiGeometry.h"
#include "PlotRhiQwtScene.h"

namespace {

using PJ::plot_rhi::Vertex;

// At a fractional dpr the render target is rounded to whole device pixels, so x and y scale differently (here a
// 544x549 canvas at dpr 0.75 gets a 408x412 target: x scales by 0.75, y by 0.7505). A vertical grid line snapped with
// the y scale lands off its device pixel centre, by more the further right it is, and blurs across two columns.
TEST(PlotRhiGeometryTest, VerticalGridLinesSitOnDevicePixelCentresWhenTheAxesScaleDifferently) {
  QwtPlot plot;
  plot.setAxisScale(QwtPlot::xBottom, 0.0, 4.0, 1.0);
  plot.setAxisScale(QwtPlot::yLeft, 0.0, 5.0, 1.0);
  auto* grid = new QwtPlotGrid();
  grid->setMajorPen(QPen(Qt::gray, 0.0, Qt::DashLine));
  grid->enableY(false);
  grid->enableXMin(false);
  grid->attach(&plot);
  plot.resize(600, 600);
  plot.updateAxes();  // the scale divisions setAxisScale asked for
  plot.updateLayout();
  ASSERT_GT(plot.canvas()->width(), 400);

  const QSize logical(544, 549);
  const QSize target(408, 412);  // the 544x549 canvas the browser test hit at dpr 0.75, as QRhiWidget sizes it
  // Positions come out in device pixels, so a line's quad is symmetric about its device column centre.
  const QTransform to_device = QTransform::fromScale(
      static_cast<qreal>(target.width()) / logical.width(), static_cast<qreal>(target.height()) / logical.height());

  QByteArray vertices;
  QByteArray indices;
  const QColor frame(Qt::black);
  static_cast<void>(PJ::plot_rhi::buildCurveLayer(
      vertices, indices, PJ::plot_rhi::sceneFromQwt(plot), logical, target, static_cast<std::size_t>(target.width()),
      to_device, nullptr, frame));

  // Every grid quad's vertices lie at its centre ± a half width; the frame sits within two device pixels of an edge.
  std::set<long long> xs;
  const auto count = static_cast<std::size_t>(vertices.size()) / sizeof(Vertex);
  for (std::size_t index = 0; index < count; ++index) {
    Vertex vertex;
    std::memcpy(&vertex, vertices.constData() + index * sizeof(Vertex), sizeof(Vertex));
    if (vertex.x > 2.0F && vertex.x < static_cast<float>(target.width()) - 2.0F) {
      xs.insert(std::llround(vertex.x * 1000.0));
    }
  }
  const std::vector<long long> sorted(xs.begin(), xs.end());
  ASSERT_GE(sorted.size(), 4U);
  ASSERT_EQ(sorted.size() % 2, 0U) << "expected two vertex columns per vertical line";
  for (std::size_t index = 0; index < sorted.size(); index += 2) {
    const double centre = (sorted[index] + sorted[index + 1]) / 2000.0;
    EXPECT_NEAR(centre - std::floor(centre), 0.5, 1e-3) << "a vertical grid line centred at device x " << centre;
  }
}

// Every frame takes a new scene, with new series wrappers: the structure key must stand while the plot is unchanged (or
// every frame rebuilds the curve layer) and see a curve's data object replaced by one of the same size.
TEST(PlotRhiGeometryTest, CurveKeysFollowTheQwtObjectsAcrossScenes) {
  QwtPlot plot;
  auto* curve = new QwtPlotCurve();
  curve->setSamples(QVector<QPointF>{{0.0, 1.0}, {1.0, 2.0}});
  curve->attach(&plot);
  const auto keys = [&plot] { return PJ::plot_rhi::computeCurveKeys(PJ::plot_rhi::sceneFromQwt(plot)); };

  const splot::Scene held = PJ::plot_rhi::sceneFromQwt(plot);  // keeps its wrappers' addresses taken
  const std::uint64_t structure = PJ::plot_rhi::computeCurveKeys(held).structure;
  EXPECT_EQ(keys().structure, structure);
  EXPECT_FALSE(keys().content.has_value()) << "plain Qwt data has no revision";

  auto* replacement = new QwtPointSeriesData(QVector<QPointF>{{0.0, 3.0}, {1.0, 4.0}});  // while the old one lives
  curve->setData(replacement);
  EXPECT_NE(keys().structure, structure);
}

}  // namespace
