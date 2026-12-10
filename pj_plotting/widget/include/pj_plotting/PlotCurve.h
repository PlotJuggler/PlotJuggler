// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <qwt_plot_curve.h>

namespace PJ {

/// QwtPlotCurve with an optional dots pass over the Lines style, so "Lines and Dots" needs no Qwt patch. drawCurve()
/// paints it only on the QPainter canvases (the raster QwtPlotCanvas: GPU canvas disabled, or the fallback after a GPU
/// failure); PlotRhiCanvas never calls drawCurve(): it reads dotWidth() and builds the same square dots as geometry.
/// drawCurve() also leaves a gap at NaN and infinite samples, as PlotRhiCanvas does, where Qwt would draw a line to
/// the canvas edge, and draws a run that maps past the int range (a sample far off a deep zoom) without Qwt's int
/// rounding.
class PlotCurve : public QwtPlotCurve {
 public:
  explicit PlotCurve(const QString& title);

  /// Pen width of the dots pass, in the curve pen's units; <= 0 disables it (plain Lines). Drawn only when style() is
  /// Lines.
  void setDotWidth(double width);
  [[nodiscard]] double dotWidth() const;

  /// Text shown in parentheses after the title in the legend only: the title stays the curve's identity. Empty: none.
  /// Returns whether it changed.
  bool setLegendSuffix(const QString& suffix);
  [[nodiscard]] QList<QwtLegendData> legendData() const override;

 protected:
  void drawCurve(
      QPainter* painter, int style, const QwtScaleMap& x_map, const QwtScaleMap& y_map, const QRectF& canvas_rect,
      int from, int to) const override;

 private:
  // One run of finite samples, [from, to]. `int_safe`: every sample of the run maps inside the int range, so Qwt's
  // int-rounding paths are defined; otherwise the run is drawn without them.
  void drawFiniteRun(
      QPainter* painter, int style, const QwtScaleMap& x_map, const QwtScaleMap& y_map, const QRectF& canvas_rect,
      int from, int to, bool int_safe) const;

  double dot_width_ = 0.0;
  QString legend_suffix_;
};

}  // namespace PJ
