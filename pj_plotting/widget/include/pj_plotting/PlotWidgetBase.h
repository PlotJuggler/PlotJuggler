#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QColor>
#include <QPen>
#include <QPointF>
#include <QPointer>
#include <QRect>
#include <QRectF>
#include <QStringList>
#include <QWidget>
#include <cstdint>
#include <functional>
#include <list>
#include <map>
#include <optional>
#include <vector>

#include "pj_base/types.hpp"
#include "pj_plotting/PlotSeries.h"
#include "pj_widgets/TimeFormat.h"
#include "splot/interaction/plot_view.h"

class QDragEnterEvent;
class QDragLeaveEvent;
class QDropEvent;
class QwtPlot;
class QwtPlotMarker;

namespace PJ {

class PlotCurve;
class PlotLegend;
class PlotMagnifier;
class PlotPanner;
class PlotWidget;
class PlotZoomer;

enum class LineWidth { kPoints10 = 0, kPoints15 = 1, kPoints20 = 2, kPoints30 = 3 };

[[nodiscard]] double lineWidthValue(LineWidth line_width) noexcept;
[[nodiscard]] double dotWidthValue(LineWidth line_width) noexcept;

class PlotWidgetBase : public QWidget {
  Q_OBJECT
 public:
  enum CurveStyle { kLines, kDots, kLinesAndDots, kSticks, kSteps, kStepsInverted };

  struct CurveInfo {
    QString source_name;
    // The plot item that draws the curve, never null: for the plot widget family. Others use the accessors below.
    PlotCurve* curve = nullptr;
    // Whether this curve contributes its own per-series marker set to the overlay. A dataset's Dataset and Global
    // marker scopes are separate, gated only by PlotWidget::setDatasetMarkerScopeVisible (the CurveEditor's
    // pseudo-rows), never by a curve's flag. Toggled per row in CurveEditor.
    bool show_markers = true;

    // The setters below only change what the next replot draws. The plot's own setters replot and signal too:
    // PlotWidget::setCurveVisible also records an undo step, PlotWidget::onChangeCurveColor leaves it to its caller.
    [[nodiscard]] QString title() const;
    void setTitle(const QString& title);
    // The title with the suffix PlotWidget::setSeriesStatus adds.
    [[nodiscard]] QString legendText() const;
    [[nodiscard]] QPen pen() const;
    void setPen(const QPen& pen);
    // nullopt when the curve draws in a way no CurveStyle produces (nothing at all, for one).
    [[nodiscard]] std::optional<CurveStyle> style() const;
    [[nodiscard]] bool isVisible() const;
    void setVisible(bool visible);
    // Never null; owned by the curve.
    [[nodiscard]] PlotSeries* series() const;
    // Takes ownership and deletes the previous series; a null is refused and the curve keeps its series.
    void setSeries(PlotSeries* series);

    // The dot that rides an XY curve at the playback cursor: its position, nullopt while hidden, and its fill.
    [[nodiscard]] std::optional<QPointF> trackerDotPosition() const;
    [[nodiscard]] QColor trackerDotColor() const;

   private:
    friend class PlotWidgetBase;
    friend class PlotWidget;
    QwtPlotMarker* marker_ = nullptr;
  };

  explicit PlotWidgetBase(QWidget* parent = nullptr);
  ~PlotWidgetBase() override;

  virtual CurveInfo* addCurve(
      const QString& name, PlotSeries* series, QColor color = Qt::transparent, const QString& display_name = {});
  virtual void removeCurve(const QString& title);
  // Moves the curves `source_names` names to the front, in that order; the others follow in their current order and
  // names not plotted are skipped. The curves and their markers are re-attached in the new order, since Qwt draws and
  // lists the legend in attach order. Emits curveListChanged once, only when the order changed, and does not replot.
  bool reorderCurves(const QStringList& source_names);
  // Shows or hides the curve `curve_name` names (source_name or title, as curveFromTitle) and replots. The one path of
  // every visibility change, the legend click included: PlotWidget extends it with what depends on the visible set
  // (trackers, undo, curve editor).
  virtual void setCurveVisible(const QString& curve_name, bool visible);

  [[nodiscard]] const std::list<CurveInfo>& curveList() const noexcept;
  [[nodiscard]] std::list<CurveInfo>& curveList() noexcept;
  [[nodiscard]] bool isEmpty() const noexcept;
  // The source names of the curves attached to the plot, in the order they are painted and listed in the legend. An
  // attached curve that is not in curveList() is reported as an empty name.
  [[nodiscard]] QStringList curvePaintOrder() const;
  // Keyed by each curve's stable source_name (the catalog key, == CurveDescriptor::name), not its display title, so a
  // caller can match a plotted curve's colour to a descriptor (the Filter Editor matches its sources to plot colours).
  [[nodiscard]] std::map<QString, QColor> curveColors() const;
  // The curve whose source_name is `title`, else the first whose title is: a source_name outranks another curve's
  // alias.
  [[nodiscard]] CurveInfo* curveFromTitle(const QString& title);

  // plot_xml::paletteColor, for callers that own a shared colour counter (a session-wide CurveColorRegistry) and must
  // not depend on this widget's nextColor().
  [[nodiscard]] static QColor paletteColor(int index);

  // Session-wide override of the GPU-canvas choice: when true (the --disable-opengl flag in main.cpp), every plot
  // constructed afterwards uses the software raster canvas whatever Preferences::use_opengl says, without changing the
  // saved preference. Inactive by default; set once at startup, before any plot exists.
  static void setGpuCanvasDisabledOverride(bool disabled);

  /// Whether a plot constructed now gets the QRhi canvas: always in the browser; on desktop Preferences::use_opengl
  /// unless the override above is set.
  [[nodiscard]] static bool gpuCanvasEnabled();

  virtual void resetZoom();
  [[nodiscard]] virtual Range<double> getVisualizationRangeX() const;
  [[nodiscard]] virtual Range<double> getVisualizationRangeY(Range<double> range_x) const;

  /// Fixed Y edges for every auto-fit (zoom out, vertical auto-zoom, the zoom-out extent and so the wheel-out clamp): a
  /// set edge replaces the data's edge in getVisualizationRangeY; an unset one follows the data, kept a margin clear of
  /// the fixed edge. Box zoom and pan stay free.
  struct YLimits {
    std::optional<double> min;
    std::optional<double> max;
    friend bool operator==(const YLimits&, const YLimits&) = default;
  };
  [[nodiscard]] const YLimits& yLimits() const noexcept {
    return y_limits_;
  }
  /// Refuses (false, limits kept) a non-finite edge or min >= max: either would give Qwt an empty Y scale.
  virtual bool setYLimits(YLimits limits);

  virtual void setModeXY(bool enable);
  [[nodiscard]] bool isXYPlot() const noexcept;

  /// Labeling of the time (X) axis: kSeconds keeps PlotScaleDraw; a clock format installs PlotTimeScaleEngine and
  /// PlotTimeScaleDraw (clock-aligned ticks). An XY plot's X is a data value and keeps plain numbers until it leaves XY
  /// mode.
  void setTimeLabelFormat(TimeLabelFormat format);

  void setLegendSize(int size);
  [[nodiscard]] int legendSize() const;
  void setLegendAlignment(Qt::Alignment alignment);
  void setLegendVisible(bool visible);
  [[nodiscard]] bool legendVisible() const noexcept;
  // The legend entry of `info`, in canvas coordinates; empty until the legend was painted.
  [[nodiscard]] QRect legendEntryRect(const CurveInfo& info) const;

  void setGridVisible(bool visible);
  [[nodiscard]] bool gridVisible() const noexcept;

  // When true (the default), Qwt aligns the canvas to the axis scales, reserving a small margin above it for the top
  // axis label, and the chart keeps its internal padding. False makes the canvas fill to the widget's top edge with no
  // padding, for embedded charts that sit flush against surrounding chrome (a toolbox banner).
  void setCanvasAlignedToScales(bool aligned);
  // The padding between the widget's edge and the axes, painted as chart surface; setCanvasAlignedToScales() resets it.
  void setChartPadding(int pixels);

  void setZoomEnabled(bool enabled);
  [[nodiscard]] bool isZoomEnabled() const noexcept;
  void setSwapZoomPan(bool swapped);

  [[nodiscard]] QRectF currentBoundingRect() const;
  // The map of the bottom X or left Y axis between plot units and canvas coordinates; its scale interval is the range
  // currentBoundingRect() reports.
  [[nodiscard]] splot::ScaleMap scaleMap(splot::PlotView::Axis axis) const;
  // The widget that draws the bottom X or left Y axis; it receives the wheel that zooms that axis alone.
  [[nodiscard]] QWidget* axisWidget(splot::PlotView::Axis axis) const;
  // The view to persist: for an XY plot keeping its ratio, the range last asked for, before the fit widened one axis
  // to the canvas shape (saving the widened axes would widen again at every load under another window shape);
  // otherwise currentBoundingRect().
  [[nodiscard]] QRectF requestedView() const;
  // The zoom-out extent: the visible curves' data, fitted to the canvas shape for an XY plot keeping its ratio. It also
  // bounds the magnifier's wheel-out. Recomputed here and at every replot when zoomLimitInputs() moved, so no path that
  // changes data, visibility or shape has to announce it.
  [[nodiscard]] QRectF maxZoomRect();

  [[nodiscard]] bool keepRatioXY() const noexcept;
  void setKeepRatioXY(bool active);

  void setAcceptDrops(bool accept);
  void overrideCurvesStyle(std::optional<CurveStyle> style);
  [[nodiscard]] std::optional<CurveStyle> overriddenCurvesStyle() const noexcept;
  // Sets the plot-level curve style: restyles every curve and is what new curves inherit (addCurve() applies
  // curveStyle()). Style belongs to the plot, not to a curve.
  void setDefaultStyle(CurveStyle default_style);
  [[nodiscard]] CurveStyle defaultCurveStyle() const noexcept;
  [[nodiscard]] CurveStyle curveStyle() const noexcept;
  void updateCurvesStyle();

  // Sets the plot-level line width: re-pens every curve and is what new curves inherit. Width belongs to the plot, not
  // to a curve.
  void setLineWidth(LineWidth width);
  [[nodiscard]] LineWidth lineWidth() const noexcept {
    return line_width_;
  }

  // Installs `filter` on the canvas and every visible axis scale widget so the caller sees Enter/Leave across the whole
  // chart (Qt does not bubble those events to ancestors). A replacement canvas (the raster fallback after a GPU
  // failure) gets it too.
  void installHoverFilter(QObject* filter);

  // The canvas widget: the plot area proper, without axes and legend. Overlays that must stay inside the plotted
  // region (the model-tab watermark) anchor to its geometry. Not stable: a failed GPU canvas is replaced by the raster
  // one, so do not cache it.
  [[nodiscard]] QWidget* canvasWidget() const;

 public slots:
  void replot();
  // replot() after a change to markers only (the tracker, ride-along markers): the GPU canvas keeps its grid and curve
  // geometry. Any other change needs replot().
  void replotOverlays();
  virtual void removeAllCurves();

 signals:
  void curveListChanged();
  // A curve's title changed while the curve list did not (a display qualifier came or went): views listing titles
  // re-read them. Not a user edit and not a data change, so no zoom, demand or undo follows.
  void curveTitlesChanged();
  void viewResized(const QRectF& rect);
  void dragEnterSignal(QDragEnterEvent* event);
  void dragLeaveSignal(QDragLeaveEvent* event);
  void dropSignal(QDropEvent* event);
  void legendSizeChanged(int new_size);

 protected:
  // Runs inside every replot, after the curves hold the window of the new axis scales and before the canvas paints:
  // the place to re-sample overlays that read the curves.
  virtual void beforeCanvasReplot() {}
  class QwtPlotPimpl;

  void setStyle(PlotCurve* curve, CurveStyle style);
  // Maps a CurveStyle onto the Qwt style/symbol/attribute triple without touching the pen, so a caller that manages pen
  // width separately (per-curve width) can restyle a curve non-destructively.
  void applyStyleToCurve(PlotCurve* curve, CurveStyle style);
  QColor nextColor();
  // plot_xml::freePaletteIndex over this plot's curves: their own pens decide, so a colour restored from a layout or
  // picked by the user counts like an auto-assigned one. Each draw advances the caller's counter, so a session-wide
  // counter skips the colours this plot holds.
  [[nodiscard]] int freePaletteIndex(const std::function<int()>& next_index) const;
  // Fills `info`'s ride-along marker with its curve's current colour; no-op if it already has it. The marker is not a
  // tracker: nothing else follows a recolour, so a pass that shows it calls this.
  void syncMarkerColor(const CurveInfo& info);

  [[nodiscard]] QwtPlot* qwtPlot();
  [[nodiscard]] const QwtPlot* qwtPlot() const;
  [[nodiscard]] PlotLegend* legend();
  [[nodiscard]] PlotZoomer* zoomer();
  [[nodiscard]] PlotMagnifier* magnifier();
  [[nodiscard]] PlotPanner* panner1();
  [[nodiscard]] PlotPanner* panner2();

  // Whether any visible curve has samples to frame: the test the X-range fit applies per curve, which frames nothing
  // when it fails for all of them.
  [[nodiscard]] bool hasUsableCurveData() const;
  bool eventFilter(QObject* obj, QEvent* event) override;

  // Re-reads the Data Backdrop surface for the active theme and re-applies it to the Qwt canvas. QwtPlotCanvas paints
  // through a backing store that ignores QSS, so the canvas background is a solid palette colour resolved from the
  // framework; reacting to ApplicationPaletteChange keeps the empty-plot backdrop right when the theme is applied after
  // construction or toggled at run time.
  void changeEvent(QEvent* event) override;

  // Corrects `rect` to the canvas aspect ratio (XY with keepRatioXY) and applies it to the axes; the caller decides
  // whether to replot. Pass the rect explicitly: after a magnifier or panner change currentBoundingRect() is stale
  // (they emit before they replot). `rect` stays the requested view: a resize re-fits it, not the widened axes.
  void applyRectKeepingRatio(QRectF rect);

  // Applies a rect to the axes (min/max-safe, so it tolerates applyKeepAspectRatio's normalized rect); the caller
  // decides whether to replot. A zero step lets the scale engine pick the major tick step.
  void applyRectToAxes(const QRectF& rect, double x_step = 0.0, double y_step = 0.0);

 private:
  void refreshCanvasBackground();
  void reconcileZoomLimits();
  // Everything updateMaximumZoomArea() reads: the XY and keep-ratio modes, the canvas size when they fit to it, the
  // fixed Y edges, and per curve its identity, visibility and data bounding rect. The Y fit reads each curve over an X
  // range that holds its whole extent, which its bounding rect already gives.
  [[nodiscard]] std::vector<std::uint64_t> zoomLimitInputs() const;
  void updateMaximumZoomArea();
  // Replaces a failed GPU canvas with the raster QwtPlotCanvas and moves the magnifier, panners, zoomer and every
  // canvas event filter over, in their original order. No-op once the canvas is the raster one. Retries later while a
  // popup or modal widget is open, since the swap deletes the canvas.
  void fallBackToRasterCanvas();
  // Puts the plot's own filter, the hover filters and the trackers' in front of the interaction tools on the canvas.
  // Call it after enabling a tool: that installs the tool's filter last, Qt runs the last installed first, and a legend
  // click in eventFilter() must not reach the zoomer.
  void installCanvasFilters();
  // Swaps the X axis engine and draw to match time_label_format_ and the XY mode; no-op when the installed pair
  // matches.
  void applyTimeAxisFormat();

  QwtPlotPimpl* plot_ = nullptr;
  bool xy_mode_ = false;
  TimeLabelFormat time_label_format_ = TimeLabelFormat::kSeconds;    // requested by the host
  TimeLabelFormat applied_time_format_ = TimeLabelFormat::kSeconds;  // installed on the X axis
  QRectF max_zoom_rect_;
  std::vector<std::uint64_t> zoom_limit_inputs_;  // zoomLimitInputs() at the last updateMaximumZoomArea()
  bool keep_aspect_ratio_ = false;
  YLimits y_limits_;
  LineWidth line_width_ = LineWidth::kPoints10;
  int next_color_index_ = 0;
  // installHoverFilter() filters, for installCanvasFilters().
  std::vector<QPointer<QObject>> hover_filters_;
  // fallBackToRasterCanvas() waits for a popup or modal window to close.
  bool fallback_retry_pending_ = false;
};

}  // namespace PJ
