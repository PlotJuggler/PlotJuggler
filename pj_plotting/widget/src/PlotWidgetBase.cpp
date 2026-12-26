// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_plotting/PlotWidgetBase.h"

#include <qwt_axis.h>
#include <qwt_legend_data.h>
#include <qwt_plot.h>
#include <qwt_plot_canvas.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_grid.h>
#include <qwt_plot_layout.h>
#include <qwt_plot_marker.h>
#include <qwt_scale_div.h>
#include <qwt_scale_engine.h>
#include <qwt_scale_map.h>
#include <qwt_scale_widget.h>
#include <qwt_symbol.h>
#include <qwt_text.h>

#include <QApplication>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDropEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QMouseEvent>
#include <QPalette>
#include <QPen>
#include <QSettings>
#include <QTimer>
#include <QWheelEvent>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <utility>

#include "PlotRhiQwtScene.h"
#include "pj_plotting/CurveTracker.h"
#include "pj_plotting/DatastoreCurveAdapter.h"
#include "pj_plotting/PlotCurve.h"
#include "pj_plotting/PlotLegend.h"
#include "pj_plotting/PlotMagnifier.h"
#include "pj_plotting/PlotPanner.h"
#include "pj_plotting/PlotRhiCanvas.h"
#include "pj_plotting/PlotScaleDraw.h"
#include "pj_plotting/PlotXml.h"
#include "pj_plotting/PlotZoomer.h"
#include "pj_plotting/QwtPlotView.h"
#include "pj_widgets/FrameworkTokens.h"

namespace PJ {
namespace {

[[nodiscard]] bool isUsableRect(const QRectF& rect) noexcept {
  return rect.width() >= 0.0 && rect.height() >= 0.0 && std::isfinite(rect.left()) && std::isfinite(rect.right()) &&
         std::isfinite(rect.top()) && std::isfinite(rect.bottom());
}

// A shown curve with samples whose bounds the axis-range fit can use.
[[nodiscard]] bool hasUsableBounds(const PlotWidgetBase::CurveInfo& info) {
  return info.curve != nullptr && info.curve->isVisible() && info.curve->data() != nullptr &&
         isUsableRect(info.curve->data()->boundingRect());
}

// The Data Backdrop fill for the active theme. Theme detection reads the synced application palette's Window lightness
// (Theme::syncApplicationPalette keeps it in lockstep with the theme tokens), so read this after a theme applies.
[[nodiscard]] QColor dataBackdropForCurrentTheme() {
  const bool is_light = QGuiApplication::palette().color(QPalette::Window).lightness() >= 128;
  return PJ::theme::surface(PJ::theme::Surface::DataBackdrop, PJ::theme::themeFor(is_light));
}

// The raster canvas: the non-GPU choice and the replacement for a failed GPU canvas. Its backing store also serves the
// panner's drag image.
[[nodiscard]] QwtPlotCanvas* newRasterCanvas(const QPalette& palette) {
  auto* canvas = new QwtPlotCanvas();
  canvas->setFrameStyle(QFrame::Box | QFrame::Plain);
  canvas->setLineWidth(1);
  canvas->setPalette(palette);
  canvas->setPaintAttribute(QwtPlotCanvas::BackingStore, true);
  return canvas;
}

// Session-wide override of the GPU canvas choice (PlotWidgetBase::setGpuCanvasDisabledOverride, the --disable-opengl
// flag); read once per plot at construction, written only at startup.
bool g_gpu_canvas_disabled_override = false;

}  // namespace

double lineWidthValue(LineWidth line_width) noexcept {
  constexpr std::array<double, 4> kLineWidths = {1.0, 1.5, 2.0, 3.0};
  return 1.4 * kLineWidths[static_cast<std::size_t>(line_width)];
}

double dotWidthValue(LineWidth line_width) noexcept {
  return (lineWidthValue(line_width) * 1.5) + 1.0;
}

class PlotWidgetBase::QwtPlotPimpl : public QwtPlot {
 public:
  QwtPlotPimpl(
      PlotWidgetBase* parent_widget, QWidget* canvas_widget, std::function<void(const QRectF&)> resized_callback,
      std::function<void(QEvent*)> event_callback)
      : QwtPlot(nullptr),
        resized_callback(std::move(resized_callback)),
        event_callback(std::move(event_callback)),
        parent(parent_widget) {
    setCanvas(canvas_widget);
    for (const int axis : {QwtPlot::yLeft, QwtPlot::yRight, QwtPlot::xBottom, QwtPlot::xTop}) {
      setAxisScaleDraw(axis, new PlotScaleDraw);
    }
    const auto fw_theme = theme::appTheme();
    legend = new PlotLegend(this);
    grid = new QwtPlotGrid();
    grid->enableX(false);
    grid->enableXMin(false);
    grid->enableY(false);
    grid->enableYMin(false);
    grid->setMajorPen(
        QPen(theme::outline(theme::OutlineRole::Gridline, theme::OutlineState::Rest, fw_theme), 0.0, Qt::DashLine));
    grid->setMinorPen(
        QPen(theme::outline(theme::OutlineRole::Gridline, theme::OutlineState::Rest, fw_theme), 0.0, Qt::DotLine));
    grid->attach(this);
    magnifier = new PlotMagnifier(&plot_view);
    panner1 = new PlotPanner(&plot_view);
    panner2 = new PlotPanner(&plot_view);
    zoomer = new PlotZoomer(&plot_view);

    zoomer->setRubberBandPen(
        QPen(theme::outline(theme::OutlineRole::Interactive, theme::OutlineState::Focused, fw_theme), 1, Qt::DotLine));
    zoomer->setMousePattern(PlotZoomer::MouseSelect1, Qt::LeftButton, Qt::NoModifier);

    // Plots default to time-series (xy_mode_ == false): enable the >= 2 ns X zoom floor up front so a plot that never
    // calls setModeXY is still clamped.
    magnifier->setTimeXAxis(true);
    magnifier->setZoomInKey(Qt::Key_Plus, Qt::ControlModifier);
    magnifier->setZoomOutKey(Qt::Key_Minus, Qt::ControlModifier);

    panner1->setMouseButton(Qt::LeftButton, Qt::ControlModifier);
    panner2->setMouseButton(Qt::MiddleButton, Qt::NoModifier);

    connect(zoomer, &PlotZoomer::zoomed, this, [this](const QRectF& rect) { this->resized_callback(rect); });
    // No replot here: PlotMagnifier::rescale() replots before emitting, so the canvas maps are committed when this
    // callback runs.
    connect(magnifier, &PlotMagnifier::rescaled, this, [this](const QRectF& rect) { this->resized_callback(rect); });
    connect(panner1, &PlotPanner::rescaled, this, [this](const QRectF& rect) { this->resized_callback(rect); });
    connect(panner2, &PlotPanner::rescaled, this, [this](const QRectF& rect) { this->resized_callback(rect); });

    axisWidget(QwtPlot::xBottom)->installEventFilter(parent);
    axisWidget(QwtPlot::yLeft)->installEventFilter(parent);
    canvas()->installEventFilter(parent);
  }

  // QwtPlot::updateAxes announces each new axis scale (scaleDivChanged) before it hands the curves their new window, so
  // a hook on that signal reads the previous window. Update the axes first: QwtPlot::replot's own pass then finds
  // nothing to change (DatastoreCurveAdapter::setRectOfInterest returns early on the same window).
  void replot() override {
    updateAxes();
    parent->reconcileZoomLimits();
    parent->beforeCanvasReplot();
    QwtPlot::replot();
  }

  // Each end of the X axis keeps the room its widest tick label would overhang there
  // (QwtScaleWidget::setMinBorderDist). Without it the aligned canvas gives up that room only while a label sits near
  // an end, so a scrolling plot shrinks and regrows its canvas at every tick step, by up to half a label. XY plots
  // reserve nothing: their X does not scroll with time, and a narrower canvas would make the keep-ratio fit widen every
  // restored view.
  void updateLayout() override {
    QwtScaleWidget* x_axis = axisWidget(QwtPlot::xBottom);
    const QwtScaleDraw* draw = x_axis->scaleDraw();
    double start = 0.0;
    double end = 0.0;
    if (!parent->isXYPlot()) {
      for (const double tick : draw->scaleDiv().ticks(QwtScaleDiv::MajorTick)) {
        const QRectF label = draw->labelRect(x_axis->font(), tick);
        start = std::max(start, -label.left());
        end = std::max(end, label.right());
      }
    }
    x_axis->setMinBorderDist(static_cast<int>(std::ceil(start)), static_cast<int>(std::ceil(end)));
    QwtPlot::updateLayout();
  }

  ~QwtPlotPimpl() override {
    axisWidget(QwtPlot::xBottom)->removeEventFilter(parent);
    axisWidget(QwtPlot::yLeft)->removeEventFilter(parent);
    canvas()->removeEventFilter(parent);
    setCanvas(nullptr);
  }

  [[nodiscard]] QRectF canvasBoundingRect() const {
    QRectF rect;
    rect.setBottom(canvasMap(QwtPlot::yLeft).s1());
    rect.setTop(canvasMap(QwtPlot::yLeft).s2());
    rect.setLeft(canvasMap(QwtPlot::xBottom).s1());
    rect.setRight(canvasMap(QwtPlot::xBottom).s2());
    return rect;
  }

  void resizeEvent(QResizeEvent* event) override {
    QwtPlot::resizeEvent(event);
    // Window geometry is not a viewport gesture and creates no history. The fit starts from the requested view, not
    // the shown one: the fit only widens, so re-fitting the shown view would compound every transient size (a layout
    // restored at startup) into a permanent zoom-out.
    if (parent->isXYPlot() && parent->keepRatioXY()) {
      parent->applyRectKeepingRatio(requested_view.value_or(canvasBoundingRect()));
      replot();
    }
  }

  void dragEnterEvent(QDragEnterEvent* event) override {
    event_callback(event);
  }
  void dragLeaveEvent(QDragLeaveEvent* event) override {
    event_callback(event);
  }
  void dropEvent(QDropEvent* event) override {
    event_callback(event);
  }

  PlotLegend* legend = nullptr;
  QwtPlotGrid* grid = nullptr;
  QwtPlotView plot_view{this};  // of the tools, which the destructor deletes with the canvas
  PlotMagnifier* magnifier = nullptr;
  PlotPanner* panner1 = nullptr;
  PlotPanner* panner2 = nullptr;
  PlotZoomer* zoomer = nullptr;
  std::function<void(const QRectF&)> resized_callback;
  std::function<void(QEvent*)> event_callback;
  PlotWidgetBase* parent = nullptr;
  std::list<CurveInfo> curve_list;
  std::optional<CurveStyle> overridden_curve_style;
  // The view last asked of the axes, before the keep-ratio fit widened it to the canvas shape.
  std::optional<QRectF> requested_view;
  CurveStyle default_curve_style = kLines;
  bool zoom_enabled = true;
};

QString PlotWidgetBase::CurveInfo::title() const {
  return curve->title().text();
}

void PlotWidgetBase::CurveInfo::setTitle(const QString& title) {
  curve->setTitle(title);
}

QString PlotWidgetBase::CurveInfo::legendText() const {
  return curve->legendData().first().title().text();
}

QPen PlotWidgetBase::CurveInfo::pen() const {
  return curve->pen();
}

void PlotWidgetBase::CurveInfo::setPen(const QPen& pen) {
  curve->setPen(pen);
}

std::optional<PlotWidgetBase::CurveStyle> PlotWidgetBase::CurveInfo::style() const {
  switch (curve->style()) {
    case QwtPlotCurve::Dots:
      return kDots;
    case QwtPlotCurve::Sticks:
      return kSticks;
    case QwtPlotCurve::Steps:
      return curve->testCurveAttribute(QwtPlotCurve::Inverted) ? kStepsInverted : kSteps;
    case QwtPlotCurve::Lines:
      return curve->dotWidth() > 0.0 ? kLinesAndDots : kLines;
    default:
      return std::nullopt;
  }
}

bool PlotWidgetBase::CurveInfo::isVisible() const {
  return curve->isVisible();
}

void PlotWidgetBase::CurveInfo::setVisible(bool visible) {
  curve->setVisible(visible);
}

PlotSeries* PlotWidgetBase::CurveInfo::series() const {
  return curve->data();
}

void PlotWidgetBase::CurveInfo::setSeries(PlotSeries* series) {
  if (series != nullptr) {
    curve->setData(series);
  }
}

std::optional<QPointF> PlotWidgetBase::CurveInfo::trackerDotPosition() const {
  return marker_->isVisible() ? std::optional(marker_->value()) : std::nullopt;
}

QColor PlotWidgetBase::CurveInfo::trackerDotColor() const {
  return marker_->symbol()->brush().color();
}

PlotWidgetBase::PlotWidgetBase(QWidget* parent) : QWidget(parent) {
  auto on_view_resized = [this](const QRectF& rect) { emit viewResized(rect); };
  auto on_event = [this](QEvent* event) {
    if (auto* drag_enter = dynamic_cast<QDragEnterEvent*>(event)) {
      emit dragEnterSignal(drag_enter);
    } else if (auto* drag_leave = dynamic_cast<QDragLeaveEvent*>(event)) {
      emit dragLeaveSignal(drag_leave);
    } else if (auto* drop = dynamic_cast<QDropEvent*>(event)) {
      emit dropSignal(drop);
    }
  };

  // QwtPlotCanvas paints through a backing store that ignores QSS background rules, so the canvas needs a solid
  // palette colour: the Main Plot is the Data Backdrop surface, read from the framework for the current theme.
  // changeEvent() re-applies it when the theme is applied after construction or toggled at run time.
  const QColor canvas_bg = dataBackdropForCurrentTheme();

  const bool gpu_canvas = gpuCanvasEnabled();
  PlotRhiCanvas* rhi_canvas = nullptr;
  QWidget* canvas = nullptr;
  if (gpu_canvas) {
    rhi_canvas = new PlotRhiCanvas();
    rhi_canvas->setPalette(canvas_bg);
    canvas = rhi_canvas;
  } else {
    canvas = newRasterCanvas(canvas_bg);
  }
  canvas->setObjectName("qwtCanvas");

  plot_ = new QwtPlotPimpl(this, canvas, on_view_resized, on_event);
  // The canvas is constructed before the plot exists (QwtPlot adopts its canvas during its own ctor): bind the source
  // plot now instead of resolving it from parentWidget() on every frame.
  if (rhi_canvas != nullptr) {
    rhi_canvas->setSceneSource(plot_rhi::qwtSceneSource(plot_));
#ifndef PJ_TARGET_WASM
    // A plot must stay usable: on a GPU failure the desktop falls back to the raster canvas (the browser keeps the
    // canvas's banner). Queued: the canvas can emit from inside its render(), and the swap deletes it.
    connect(rhi_canvas, &QRhiWidget::renderFailed, this, &PlotWidgetBase::fallBackToRasterCanvas, Qt::QueuedConnection);
#endif
  }

  auto* layout = new QHBoxLayout(this);
  layout->setContentsMargins(
      PJ::theme::space(theme::Space::None), PJ::theme::space(theme::Space::None), PJ::theme::space(theme::Space::None),
      PJ::theme::space(theme::Space::None));
  layout->addWidget(plot_);

  // Charts fill their container edge to edge; breathing room lives inside the chart. QwtPlot lays out within
  // contentsRect() and the QSS `QwtPlot` rule paints the Data Backdrop across the full widget rect, so this margin
  // reads as chart surface, never as the dock backdrop ringing the plot.
  const int chart_pad = PJ::theme::space(theme::Space::Comfortable);
  plot_->setContentsMargins(chart_pad, chart_pad, chart_pad, chart_pad);

  plot_->setMinimumSize(100, 100);
  plot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  plot_->canvas()->setMouseTracking(true);
  // Opaque background: a transparent canvas forces a per-paint alpha composite of the whole canvas (slow in software
  // raster) instead of a fast opaque blit. canvas_bg matches the palette set above.
  plot_->setCanvasBackground(canvas_bg);
  plot_->setAxisAutoScale(QwtPlot::yLeft, true);
  plot_->setAxisAutoScale(QwtPlot::xBottom, true);
  plot_->axisScaleEngine(QwtPlot::xBottom)->setAttribute(QwtScaleEngine::Floating, true);
  plot_->plotLayout()->setAlignCanvasToScales(true);
  plot_->setAxisScale(QwtPlot::xBottom, 0.0, 1.0);
  plot_->setAxisScale(QwtPlot::yLeft, 0.0, 1.0);
}

PlotWidgetBase::~PlotWidgetBase() {
  delete plot_;
  plot_ = nullptr;
}

void PlotWidgetBase::fallBackToRasterCanvas() {
  QWidget* failed = plot_->canvas();
  // QRhiWidget reports "No QRhi" on every paint attempt: swap once.
  if (failed == nullptr || qobject_cast<QwtPlotCanvas*>(failed) != nullptr) {
    return;
  }
  // setCanvas() deletes the failed canvas. A context menu or modal dialog opened from one of its events runs a nested
  // loop that still owns that event, so wait until it closes; the banner shows meanwhile.
  // ponytail: a QDrag::exec loop is not detected; poll it too if drags from the canvas ever block.
  if (QApplication::activePopupWidget() != nullptr || QApplication::activeModalWidget() != nullptr) {
    // One retry chain, however many failures arrive meanwhile.
    if (!std::exchange(fallback_retry_pending_, true)) {
      QTimer::singleShot(100, this, [this] {
        fallback_retry_pending_ = false;
        fallBackToRasterCanvas();
      });
    }
    return;
  }
  static bool logged = false;
  if (!std::exchange(logged, true)) {
    qWarning("PlotWidgetBase: the GPU plot canvas failed; falling back to the raster canvas");
  }
  QwtPlotCanvas* canvas = newRasterCanvas(failed->palette());
  canvas->setObjectName(failed->objectName());
  canvas->setMouseTracking(failed->hasMouseTracking());
  canvas->setAcceptDrops(failed->acceptDrops());
  canvas->setFocusPolicy(failed->focusPolicy());
  // The interaction tools are children of the canvas and setCanvas() deletes the old one: move them over disabled, then
  // enable them on the new one.
  const auto move_disabled = [canvas](auto* tool) {
    const bool enabled = tool->isEnabled();
    tool->setEnabled(false);
    tool->setParent(canvas);
    return enabled;
  };
  const bool magnifier_enabled = move_disabled(plot_->magnifier);
  const bool panner1_enabled = move_disabled(plot_->panner1);
  const bool panner2_enabled = move_disabled(plot_->panner2);
  const bool zoomer_enabled = move_disabled(plot_->zoomer);
  plot_->setCanvas(canvas);
  plot_->magnifier->setEnabled(magnifier_enabled);
  plot_->panner1->setEnabled(panner1_enabled);
  plot_->panner2->setEnabled(panner2_enabled);
  plot_->zoomer->setEnabled(zoomer_enabled);
  installCanvasFilters();
  plot_->updateLayout();
  plot_->replot();
}

void PlotWidgetBase::installCanvasFilters() {
  QWidget* canvas = plot_->canvas();
  canvas->installEventFilter(this);
  for (const QPointer<QObject>& filter : hover_filters_) {
    if (filter != nullptr) {
      canvas->installEventFilter(filter);
    }
  }
  // A tracker installs its own filter at its first position; until then it ignores the events.
  for (CurveTracker* tracker : plot_->findChildren<CurveTracker*>(Qt::FindDirectChildrenOnly)) {
    canvas->installEventFilter(tracker);
  }
}

void PlotWidgetBase::refreshCanvasBackground() {
  QwtPlot* plot = qwtPlot();
  QWidget* canvas = (plot != nullptr) ? plot->canvas() : nullptr;
  if (canvas == nullptr) {
    return;
  }
  canvas->setPalette(dataBackdropForCurrentTheme());
  canvas->update();
}

void PlotWidgetBase::changeEvent(QEvent* event) {
  QWidget::changeEvent(event);
  // QGuiApplication::setPalette (Theme::syncApplicationPalette) delivers ApplicationPaletteChange to every widget;
  // re-derive the Data Backdrop then.
  if (event->type() == QEvent::ApplicationPaletteChange || event->type() == QEvent::PaletteChange) {
    refreshCanvasBackground();
  }
}

PlotWidgetBase::CurveInfo* PlotWidgetBase::addCurve(
    const QString& name, PlotSeries* series, QColor color, const QString& display_name) {
  if (series == nullptr || curveFromTitle(name) != nullptr) {
    delete series;
    return nullptr;
  }

  auto* curve = new PlotCurve(display_name.isEmpty() ? name : display_name);
  curve->setPaintAttribute(QwtPlotCurve::ClipPolygons, true);
  curve->setPaintAttribute(QwtPlotCurve::FilterPointsAggressive, true);
  curve->setData(series);
  curve->setPen(color == Qt::transparent ? nextColor() : color);
  setStyle(curve, curveStyle());
  curve->setRenderHint(QwtPlotItem::RenderAntialiased, true);
  curve->attach(qwtPlot());

  // Per-curve tracker marker: the dot that rides an XY curve at the playback cursor (PlotWidget's XY tracker moves and
  // shows it); hidden until the XY tracker reveals it.
  auto* marker = new QwtPlotMarker;
  marker->attach(qwtPlot());
  marker->setVisible(false);

  CurveInfo& info = plot_->curve_list.emplace_back();
  info.source_name = name;
  info.curve = curve;
  info.marker_ = marker;
  syncMarkerColor(info);
  emit curveListChanged();
  return &info;
}

void PlotWidgetBase::removeCurve(const QString& title) {
  // The source_name is the curve's identity, so it wins over another curve's title spelled the same, as in
  // curveFromTitle.
  auto it = std::find_if(plot_->curve_list.begin(), plot_->curve_list.end(), [&title](const CurveInfo& info) {
    return info.curve != nullptr && info.source_name == title;
  });
  if (it == plot_->curve_list.end()) {
    it = std::find_if(plot_->curve_list.begin(), plot_->curve_list.end(), [&title](const CurveInfo& info) {
      return info.curve != nullptr && info.curve->title().text() == title;
    });
  }
  if (it == plot_->curve_list.end()) {
    return;
  }

  it->curve->detach();
  delete it->curve;
  it->marker_->detach();
  delete it->marker_;
  plot_->curve_list.erase(it);
  emit curveListChanged();
}

bool PlotWidgetBase::reorderCurves(const QStringList& source_names) {
  std::list<CurveInfo>& curves = plot_->curve_list;
  auto next = curves.begin();
  bool changed = false;
  for (const QString& name : source_names) {
    if (name.isEmpty()) {
      continue;  // a slot whose curve has not bound
    }
    const auto it =
        std::find_if(next, curves.end(), [&name](const CurveInfo& info) { return info.source_name == name; });
    if (it == curves.end()) {
      continue;
    }
    if (it == next) {
      ++next;
    } else {
      curves.splice(next, curves, it);  // list nodes stay put: CurveInfo pointers held elsewhere remain valid
      changed = true;
    }
  }
  if (!changed) {
    return false;
  }
  for (const CurveInfo& info : curves) {
    info.curve->detach();
    info.marker_->detach();
  }
  for (const CurveInfo& info : curves) {
    info.curve->attach(qwtPlot());
    info.marker_->attach(qwtPlot());
  }
  emit curveListChanged();
  return true;
}

void PlotWidgetBase::setCurveVisible(const QString& curve_name, bool visible) {
  CurveInfo* info = curveFromTitle(curve_name);
  if (info == nullptr || info->curve == nullptr) {
    return;
  }
  info->curve->setVisible(visible);
  replot();
}

const std::list<PlotWidgetBase::CurveInfo>& PlotWidgetBase::curveList() const noexcept {
  return plot_->curve_list;
}

std::list<PlotWidgetBase::CurveInfo>& PlotWidgetBase::curveList() noexcept {
  return plot_->curve_list;
}

bool PlotWidgetBase::isEmpty() const noexcept {
  return plot_->curve_list.empty();
}

QStringList PlotWidgetBase::curvePaintOrder() const {
  QStringList order;
  for (const QwtPlotItem* item : plot_->itemList(QwtPlotItem::Rtti_PlotCurve)) {
    const auto it = std::find_if(
        curveList().begin(), curveList().end(), [item](const CurveInfo& info) { return info.curve == item; });
    order.push_back(it != curveList().end() ? it->source_name : QString());
  }
  return order;
}

std::map<QString, QColor> PlotWidgetBase::curveColors() const {
  std::map<QString, QColor> colors;
  for (const auto& info : plot_->curve_list) {
    // Key by source_name (the catalog key), not the display title, so consumers can match CurveDescriptor::name.
    colors.insert({info.source_name, info.curve->pen().color()});
  }
  return colors;
}

PlotWidgetBase::CurveInfo* PlotWidgetBase::curveFromTitle(const QString& title) {
  // The source_name is the curve's identity, so it wins over another curve's title spelled the same.
  for (auto& info : plot_->curve_list) {
    if (info.source_name == title) {
      return &info;
    }
  }
  for (auto& info : plot_->curve_list) {
    if (info.curve->title().text() == title) {
      return &info;
    }
  }
  return nullptr;
}

void PlotWidgetBase::syncMarkerColor(const CurveInfo& info) {
  const QColor fill = info.curve->pen().color();
  if (const QwtSymbol* symbol = info.marker_->symbol(); symbol != nullptr && symbol->brush().color() == fill) {
    return;
  }
  // The fill matches the curve so multi-curve XY plots stay legible (all markers show at once; a shared colour would
  // make them unattributable). The outline uses the data-backdrop ink so the dot separates from the identically
  // coloured curve underneath.
  const auto fw_theme = theme::appTheme();
  info.marker_->setSymbol(new QwtSymbol(
      QwtSymbol::Ellipse, fill,
      QPen(theme::onSurface(theme::Surface::DataBackdrop, theme::Emphasis::Default, fw_theme)), QSize(8, 8)));
}

void PlotWidgetBase::resetZoom() {
  applyRectToAxes(maxZoomRect());
  replot();
}

void PlotWidgetBase::applyRectToAxes(const QRectF& rect, double x_step, double y_step) {
  plot_->requested_view = rect;
  plot_->setAxisScale(QwtPlot::yLeft, std::min(rect.bottom(), rect.top()), std::max(rect.bottom(), rect.top()), y_step);
  plot_->setAxisScale(
      QwtPlot::xBottom, std::min(rect.left(), rect.right()), std::max(rect.left(), rect.right()), x_step);
  plot_->updateAxes();
}

Range<double> PlotWidgetBase::getVisualizationRangeX() const {
  double left = std::numeric_limits<double>::max();
  double right = std::numeric_limits<double>::lowest();

  for (const auto& info : curveList()) {
    if (!hasUsableBounds(info)) {
      continue;
    }
    const QRectF rect = info.curve->data()->boundingRect();
    left = std::min(left, rect.left());
    right = std::max(right, rect.right());
  }

  if (left > right) {
    // No data yet: zero width, so xmlSaveState writes no <range> and a reload fits once the data arrives.
    return Range<double>{.min = 0.0, .max = 0.0};
  }
  // One instant (a single sample, or every curve at one X) would collapse the axis to zero width, which shows nothing
  // and saves no <range>: a time axis gets 1 s around it, as the State Transitions strip, an XY value axis the +-0.1 a
  // flat Y gets.
  if (left == right) {
    const double half_width = isXYPlot() ? 0.1 : 0.5;
    return Range<double>{.min = left - half_width, .max = right + half_width};
  }

  if (isXYPlot() && std::abs(right - left) > std::numeric_limits<double>::epsilon()) {
    const double margin = (right - left) * 0.025;
    left -= margin;
    right += margin;
  }
  return Range<double>{.min = left, .max = right};
}

Range<double> PlotWidgetBase::getVisualizationRangeY(Range<double> range_x) const {
  if (y_limits_.min.has_value() && y_limits_.max.has_value()) {
    return Range<double>{.min = *y_limits_.min, .max = *y_limits_.max};
  }
  double bottom = std::numeric_limits<double>::max();
  double top = std::numeric_limits<double>::lowest();

  for (const auto& info : curveList()) {
    if (info.curve == nullptr || !info.curve->isVisible() || info.curve->data() == nullptr) {
      continue;
    }

    if (const auto* adapter = dynamic_cast<const DatastoreCurveAdapter*>(info.curve->data())) {
      const auto y_range = adapter->visibleYRange(range_x);
      if (y_range.has_value()) {
        bottom = std::min(bottom, y_range->min);
        top = std::max(top, y_range->max);
      }
      continue;
    }

    const QRectF rect = info.curve->data()->boundingRect();
    if (!isUsableRect(rect)) {
      continue;
    }
    bottom = std::min(bottom, rect.top());
    top = std::max(top, rect.bottom());
  }

  if (bottom > top) {
    bottom = -1.0;
    top = 1.0;
  }

  // A curve (or set) whose samples all share one value collapses to a zero-height range, which Qwt renders as an
  // unreadable flat axis; the 2.5% proportional margin is 0 then, so fall back to a fixed +-0.1 pad that centers the
  // constant value with headroom.
  double margin = (top - bottom) * 0.025;
  if (margin == 0.0) {
    margin = 0.1;
  }
  bottom -= margin;
  top += margin;
  // A fixed edge wins. The free edge stays clear of it: on or past it (all the data beyond the fixed edge) the range
  // would have zero height, which Qwt draws as an empty scale.
  const auto clearance = [margin](double edge) { return std::max(margin, std::abs(edge) * 0.025); };
  if (y_limits_.min.has_value()) {
    bottom = *y_limits_.min;
    if (top <= bottom) {
      top = bottom + clearance(bottom);
    }
  }
  if (y_limits_.max.has_value()) {
    top = *y_limits_.max;
    if (bottom >= top) {
      bottom = top - clearance(top);
    }
  }
  return Range<double>{.min = bottom, .max = top};
}

bool PlotWidgetBase::setYLimits(YLimits limits) {
  const auto finite = [](const std::optional<double>& edge) { return !edge.has_value() || std::isfinite(*edge); };
  if (!finite(limits.min) || !finite(limits.max) ||
      (limits.min.has_value() && limits.max.has_value() && *limits.min >= *limits.max)) {
    return false;
  }
  y_limits_ = limits;
  return true;
}

void PlotWidgetBase::setModeXY(bool enable) {
  // XY (scatter) plots use the plot-level curve style like any plot (the Curve Style toolbar controls it); the mode is
  // not tied to a forced style.
  xy_mode_ = enable;
  // A time-series plot's X is absolute time: enable the magnifier's >= 2 ns zoom floor. An XY plot's X is a data value
  // with no ns quantization, so no clamp.
  if (plot_ != nullptr && plot_->magnifier != nullptr) {
    plot_->magnifier->setTimeXAxis(!enable);
  }
  applyTimeAxisFormat();
}

void PlotWidgetBase::setTimeLabelFormat(TimeLabelFormat format) {
  time_label_format_ = format;
  applyTimeAxisFormat();
}

void PlotWidgetBase::applyTimeAxisFormat() {
  const TimeLabelFormat format = xy_mode_ ? TimeLabelFormat::kSeconds : time_label_format_;
  if (plot_ == nullptr || format == applied_time_format_) {
    return;
  }
  applied_time_format_ = format;
  QwtScaleEngine* engine = nullptr;
  if (format == TimeLabelFormat::kSeconds) {
    engine = new QwtLinearScaleEngine;
    plot_->setAxisScaleDraw(QwtPlot::xBottom, new PlotScaleDraw);
  } else {
    engine = new PlotTimeScaleEngine(format);
    plot_->setAxisScaleDraw(QwtPlot::xBottom, new PlotTimeScaleDraw(format));
  }
  // The visible interval stays as last set by setAxisScale: Qwt keeps the axis min/max across an engine swap and only
  // re-divides the ticks.
  engine->setAttribute(QwtScaleEngine::Floating, true);
  plot_->setAxisScaleEngine(QwtPlot::xBottom, engine);
  replot();
}

bool PlotWidgetBase::isXYPlot() const noexcept {
  return xy_mode_;
}

void PlotWidgetBase::setLegendSize(int size) {
  QFont font = plot_->legend->font();
  font.setPointSize(size);
  plot_->legend->setFont(font);
  replot();
}

int PlotWidgetBase::legendSize() const {
  return plot_->legend->font().pointSize();
}

QRect PlotWidgetBase::legendEntryRect(const CurveInfo& info) const {
  const QList<QRect> entries = plot_->legend->legendGeometries(info.curve);
  return entries.isEmpty() ? QRect() : entries.first();
}

void PlotWidgetBase::setLegendAlignment(Qt::Alignment alignment) {
  plot_->legend->setAlignmentInCanvas(alignment);
  // The retained QRhi buffers need an explicit dirty signal after the item mutation.
  replot();
}

void PlotWidgetBase::setLegendVisible(bool visible) {
  plot_->legend->setVisible(visible);
  replot();
}

bool PlotWidgetBase::legendVisible() const noexcept {
  return plot_->legend->isVisible();
}

void PlotWidgetBase::setGridVisible(bool visible) {
  plot_->grid->enableX(visible);
  plot_->grid->enableXMin(visible);
  plot_->grid->enableY(visible);
  plot_->grid->enableYMin(visible);
  replot();
}

bool PlotWidgetBase::gridVisible() const noexcept {
  return plot_->grid->xEnabled();
}

void PlotWidgetBase::setCanvasAlignedToScales(bool aligned) {
  plot_->plotLayout()->setAlignCanvasToScales(aligned);
  // The internal chart padding belongs to the default (dock-hosted) mode; embedded charts sit flush against the
  // surrounding chrome.
  setChartPadding(theme::space(aligned ? theme::Space::Comfortable : theme::Space::None));
  plot_->updateLayout();
}

void PlotWidgetBase::setChartPadding(int pixels) {
  plot_->setContentsMargins(pixels, pixels, pixels, pixels);
}

void PlotWidgetBase::setZoomEnabled(bool enabled) {
  plot_->zoom_enabled = enabled;
  plot_->zoomer->setEnabled(enabled);
  plot_->magnifier->setEnabled(enabled);
  plot_->panner1->setEnabled(enabled);
  plot_->panner2->setEnabled(enabled);
  installCanvasFilters();
}

bool PlotWidgetBase::isZoomEnabled() const noexcept {
  return plot_->zoom_enabled;
}

void PlotWidgetBase::setSwapZoomPan(bool swapped) {
  if (swapped) {
    plot_->zoomer->setMousePattern(PlotZoomer::MouseSelect1, Qt::LeftButton, Qt::ControlModifier);
    plot_->panner1->setMouseButton(Qt::LeftButton, Qt::NoModifier);
  } else {
    plot_->zoomer->setMousePattern(PlotZoomer::MouseSelect1, Qt::LeftButton, Qt::NoModifier);
    plot_->panner1->setMouseButton(Qt::LeftButton, Qt::ControlModifier);
  }
}

QRectF PlotWidgetBase::currentBoundingRect() const {
  return plot_->canvasBoundingRect();
}

splot::ScaleMap PlotWidgetBase::scaleMap(splot::PlotView::Axis axis) const {
  return plot_->plot_view.scaleMap(axis);
}

QWidget* PlotWidgetBase::axisWidget(splot::PlotView::Axis axis) const {
  return plot_->axisWidget(axis == splot::PlotView::X_AXIS ? QwtPlot::xBottom : QwtPlot::yLeft);
}

QRectF PlotWidgetBase::requestedView() const {
  if (!isXYPlot() || !keep_aspect_ratio_ || !plot_->requested_view.has_value()) {
    return currentBoundingRect();
  }
  // Same orientation as currentBoundingRect(): bottom() is the lower Y bound, top() the upper.
  const QRectF normalized = plot_->requested_view->normalized();
  QRectF view;
  view.setLeft(normalized.left());
  view.setRight(normalized.right());
  view.setBottom(normalized.top());
  view.setTop(normalized.bottom());
  return view;
}

QRectF PlotWidgetBase::maxZoomRect() {
  reconcileZoomLimits();
  return max_zoom_rect_;
}

void PlotWidgetBase::reconcileZoomLimits() {
  std::vector<std::uint64_t> inputs = zoomLimitInputs();
  if (inputs != zoom_limit_inputs_) {
    zoom_limit_inputs_ = std::move(inputs);
    updateMaximumZoomArea();
  }
}

std::vector<std::uint64_t> PlotWidgetBase::zoomLimitInputs() const {
  std::vector<std::uint64_t> inputs;
  inputs.reserve(4 + (7 * curveList().size()));
  const bool fit_canvas = isXYPlot() && keep_aspect_ratio_;
  inputs.push_back((isXYPlot() ? 1U : 0U) | (fit_canvas ? 2U : 0U));
  for (const std::optional<double>& edge : {y_limits_.min, y_limits_.max}) {
    inputs.push_back(edge.has_value() ? std::bit_cast<std::uint64_t>(*edge) : ~std::uint64_t{0});
  }
  if (fit_canvas) {
    const QSize canvas = plot_->canvas()->contentsRect().size();
    inputs.push_back(
        (std::uint64_t{static_cast<std::uint32_t>(canvas.width())} << 32U) |
        static_cast<std::uint32_t>(canvas.height()));
  }
  for (const auto& info : curveList()) {
    const bool visible = info.curve != nullptr && info.curve->isVisible() && info.curve->data() != nullptr;
    inputs.push_back(reinterpret_cast<std::uintptr_t>(info.curve));
    inputs.push_back(visible ? 1U : 0U);
    if (visible) {
      const QRectF rect = info.curve->data()->boundingRect();
      for (const double value : {rect.left(), rect.top(), rect.width(), rect.height()}) {
        inputs.push_back(std::bit_cast<std::uint64_t>(value));
      }
    }
  }
  return inputs;
}

bool PlotWidgetBase::keepRatioXY() const noexcept {
  return keep_aspect_ratio_;
}

void PlotWidgetBase::setKeepRatioXY(bool active) {
  const bool was_active = keep_aspect_ratio_;
  keep_aspect_ratio_ = active;
  plot_->zoomer->keepAspectRatio(isXYPlot() && active);
  // The shell re-applies the toggle after every layout load: reshaping again would re-anchor the requested view to the
  // axes just fitted to a transient canvas size.
  if (!isXYPlot() || active == was_active) {
    return;
  }
  // Reshape the current view; otherwise the toggle takes effect only on the next drag-zoom. OFF re-fits to the data
  // bounds (loses zoom by design).
  if (active) {
    applyRectKeepingRatio(currentBoundingRect());
    replot();
  } else {
    resetZoom();
  }
}

void PlotWidgetBase::applyRectKeepingRatio(QRectF rect) {
  applyRectToAxes(rect);
  if (isXYPlot() && keep_aspect_ratio_) {
    // The fitted range's tick labels resize the axes and so the canvas the fit was measured on: fit again until the
    // canvas settles. Starting from the requested view's labels, not the ones shown, makes the result depend on `rect`
    // and the widget size only: near a tick-step boundary two settled states can exist, and the last labels shown
    // would pick between them, so a resize round trip could land on the other one.
    plot_->updateLayout();
    const auto fit_to_canvas = [this, &rect](double x_step, double y_step) {
      QRectF fitted = rect;
      plot_->zoomer->applyKeepAspectRatio(fitted);
      applyRectToAxes(fitted, x_step, y_step);
      plot_->updateLayout();
    };
    const auto fit_until_settled = [this, &fit_to_canvas](double x_step, double y_step) {
      constexpr int kMaxFitPasses = 4;
      for (int pass = 0; pass < kMaxFitPasses; ++pass) {
        const QSize canvas = plot_->canvas()->contentsRect().size();
        fit_to_canvas(x_step, y_step);
        if (plot_->canvas()->contentsRect().size() == canvas) {
          return true;
        }
      }
      return false;
    };
    if (!fit_until_settled(0.0, 0.0)) {
      // No fixed point: each fit's labels flip the range across the step boundary. Holding the tick steps of the
      // labels now laid out keeps their width; only the end labels' overhang still moves the canvas, a pixel or two.
      const auto major_step = [this](int axis) {
        const QList<double> ticks = plot_->axisScaleDiv(axis).ticks(QwtScaleDiv::MajorTick);
        return ticks.size() >= 2 ? ticks[1] - ticks[0] : 0.0;
      };
      fit_until_settled(major_step(QwtPlot::xBottom), major_step(QwtPlot::yLeft));
    }
  }
  plot_->requested_view = rect;
}

void PlotWidgetBase::setAcceptDrops(bool accept) {
  plot_->setAcceptDrops(accept);
  plot_->canvas()->setAcceptDrops(accept);
}

void PlotWidgetBase::overrideCurvesStyle(std::optional<CurveStyle> style) {
  if (plot_->overridden_curve_style == style) {
    return;
  }
  plot_->overridden_curve_style = style;
  updateCurvesStyle();
}

std::optional<PlotWidgetBase::CurveStyle> PlotWidgetBase::overriddenCurvesStyle() const noexcept {
  return plot_->overridden_curve_style;
}

void PlotWidgetBase::setDefaultStyle(CurveStyle default_style) {
  plot_->default_curve_style = default_style;
  updateCurvesStyle();
}

PlotWidgetBase::CurveStyle PlotWidgetBase::defaultCurveStyle() const noexcept {
  return plot_->default_curve_style;
}

PlotWidgetBase::CurveStyle PlotWidgetBase::curveStyle() const noexcept {
  return plot_->overridden_curve_style.value_or(plot_->default_curve_style);
}

void PlotWidgetBase::updateCurvesStyle() {
  for (auto& info : plot_->curve_list) {
    setStyle(info.curve, curveStyle());
  }
  replot();
}

void PlotWidgetBase::setLineWidth(LineWidth width) {
  line_width_ = width;
  // Re-apply the current style at the new width so every curve gets the style-correct pen (Lines use lineWidthValue,
  // Dots the larger dotWidthValue, Lines+Dots dot widths follow), as addCurve() gives a new curve; a plain pen-width
  // loop would miss that.
  updateCurvesStyle();
}

void PlotWidgetBase::replot() {
  if (plot_->zoomer != nullptr) {
    plot_->zoomer->setZoomBase(false);
  }
  plot_->replot();
}

void PlotWidgetBase::replotOverlays() {
  if (auto* canvas = qobject_cast<PlotRhiCanvas*>(plot_->canvas()); canvas != nullptr) {
    canvas->setOverlayOnlyReplot(true);
    replot();
    canvas->setOverlayOnlyReplot(false);
    return;
  }
  replot();
}

void PlotWidgetBase::removeAllCurves() {
  for (auto& info : plot_->curve_list) {
    info.curve->detach();
    delete info.curve;
    info.marker_->detach();
    delete info.marker_;
  }
  plot_->curve_list.clear();
  emit curveListChanged();
  replot();
}

void PlotWidgetBase::setStyle(PlotCurve* curve, CurveStyle style) {
  const double width = style == kDots ? dotWidthValue(lineWidth()) : lineWidthValue(lineWidth());
  curve->setPen(curve->pen().color(), width);
  applyStyleToCurve(curve, style);
}

void PlotWidgetBase::applyStyleToCurve(PlotCurve* curve, CurveStyle style) {
  // kLinesAndDots draws plain Lines plus dots at each sample: PlotCurve's batched drawDots pass on the QPainter
  // canvases, square dot geometry of the same width in PlotRhiCanvas.
  curve->setDotWidth(0.0);
  switch (style) {
    case kLines:
      curve->setStyle(QwtPlotCurve::Lines);
      curve->setSymbol(nullptr);
      break;
    case kLinesAndDots: {
      curve->setStyle(QwtPlotCurve::Lines);
      curve->setDotWidth(dotWidthValue(lineWidth()));
      curve->setSymbol(nullptr);
      break;
    }
    case kDots:
      curve->setStyle(QwtPlotCurve::Dots);
      curve->setSymbol(nullptr);
      break;
    case kSticks:
      curve->setStyle(QwtPlotCurve::Sticks);
      curve->setSymbol(nullptr);
      break;
    case kSteps:
      curve->setStyle(QwtPlotCurve::Steps);
      curve->setCurveAttribute(QwtPlotCurve::Inverted, false);
      curve->setSymbol(nullptr);
      break;
    case kStepsInverted:
      curve->setStyle(QwtPlotCurve::Steps);
      curve->setCurveAttribute(QwtPlotCurve::Inverted, true);
      curve->setSymbol(nullptr);
      break;
  }
}

QColor PlotWidgetBase::nextColor() {
  return plot_xml::paletteColor(freePaletteIndex([this] { return next_color_index_++; }));
}

int PlotWidgetBase::freePaletteIndex(const std::function<int()>& next_index) const {
  std::vector<QRgb> worn;
  worn.reserve(plot_->curve_list.size());
  for (const CurveInfo& info : plot_->curve_list) {
    if (info.curve != nullptr) {
      worn.push_back(info.curve->pen().color().rgb());
    }
  }
  return plot_xml::freePaletteIndex(next_index, worn);
}

QColor PlotWidgetBase::paletteColor(int index) {
  return plot_xml::paletteColor(index);
}

void PlotWidgetBase::setGpuCanvasDisabledOverride(bool disabled) {
  g_gpu_canvas_disabled_override = disabled;
}

bool PlotWidgetBase::gpuCanvasEnabled() {
  // The browser has no raster canvas; on desktop the "GPU canvas" preference and --disable-opengl select it.
#ifdef PJ_TARGET_WASM
  return true;
#else
  return !g_gpu_canvas_disabled_override && QSettings().value("Preferences::use_opengl", true).toBool();
#endif
}

QWidget* PlotWidgetBase::canvasWidget() const {
  return plot_ != nullptr ? plot_->canvas() : nullptr;
}

QwtPlot* PlotWidgetBase::qwtPlot() {
  return plot_;
}

void PlotWidgetBase::installHoverFilter(QObject* filter) {
  // A restore re-announces a reused plot to its docker: install once.
  if (filter == nullptr || plot_ == nullptr ||
      std::find(hover_filters_.begin(), hover_filters_.end(), filter) != hover_filters_.end()) {
    return;
  }
  hover_filters_.emplace_back(filter);
  if (QWidget* canvas = plot_->canvas(); canvas != nullptr) {
    canvas->installEventFilter(filter);
  }
  for (int axis : {QwtAxis::YLeft, QwtAxis::YRight, QwtAxis::XBottom, QwtAxis::XTop}) {
    if (plot_->isAxisVisible(axis)) {
      if (auto* widget = plot_->axisWidget(axis); widget != nullptr) {
        widget->installEventFilter(filter);
      }
    }
  }
}

const QwtPlot* PlotWidgetBase::qwtPlot() const {
  return plot_;
}

PlotLegend* PlotWidgetBase::legend() {
  return plot_->legend;
}

PlotZoomer* PlotWidgetBase::zoomer() {
  return plot_->zoomer;
}

PlotMagnifier* PlotWidgetBase::magnifier() {
  return plot_->magnifier;
}

PlotPanner* PlotWidgetBase::panner1() {
  return plot_->panner1;
}

PlotPanner* PlotWidgetBase::panner2() {
  return plot_->panner2;
}

bool PlotWidgetBase::hasUsableCurveData() const {
  return std::any_of(curveList().begin(), curveList().end(), hasUsableBounds);
}

void PlotWidgetBase::updateMaximumZoomArea() {
  QRectF max_rect;
  const Range<double> range_x = getVisualizationRangeX();
  max_rect.setLeft(range_x.min);
  max_rect.setRight(range_x.max);

  const Range<double> range_y = getVisualizationRangeY(range_x);
  max_rect.setBottom(range_y.min);
  max_rect.setTop(range_y.max);

  if (isXYPlot() && keep_aspect_ratio_) {
    const QRectF canvas_rect = plot_->canvas()->contentsRect();
    const double canvas_ratio = std::abs(canvas_rect.width() / canvas_rect.height());
    const double data_ratio = std::abs(max_rect.width() / max_rect.height());
    if (data_ratio < canvas_ratio) {
      const double new_width = std::abs(max_rect.height() * canvas_ratio);
      const double increment = new_width - max_rect.width();
      max_rect.setWidth(new_width);
      max_rect.moveLeft(max_rect.left() - 0.5 * increment);
    } else {
      const double new_height = -(max_rect.width() / canvas_ratio);
      const double increment = std::abs(new_height - max_rect.height());
      max_rect.setHeight(new_height);
      max_rect.moveTop(max_rect.top() + 0.5 * increment);
    }
  }

  // Without data the rect is a placeholder frame, not a bound: the wheel stays free.
  if (hasUsableCurveData()) {
    magnifier()->setAxisLimits(splot::PlotView::X_AXIS, max_rect.left(), max_rect.right());
    magnifier()->setAxisLimits(splot::PlotView::Y_AXIS, max_rect.bottom(), max_rect.top());
  } else {
    for (const auto axis : {splot::PlotView::X_AXIS, splot::PlotView::Y_AXIS}) {
      magnifier()->setAxisLimits(axis, std::numeric_limits<double>::lowest(), std::numeric_limits<double>::max());
    }
  }
  zoomer()->keepAspectRatio(isXYPlot() && keep_aspect_ratio_);
  max_zoom_rect_ = max_rect;
}

bool PlotWidgetBase::eventFilter(QObject* obj, QEvent* event) {
  if (event->type() == QEvent::Destroy) {
    return false;
  }

  QwtScaleWidget* bottom_axis = plot_->axisWidget(QwtPlot::xBottom);
  QwtScaleWidget* left_axis = plot_->axisWidget(QwtPlot::yLeft);

  if ((obj == bottom_axis || obj == left_axis) && !(isXYPlot() && keepRatioXY()) && event->type() == QEvent::Wheel) {
    auto* wheel_event = static_cast<QWheelEvent*>(event);
    magnifier()->setDefaultMode(obj == bottom_axis ? PlotMagnifier::kXAxis : PlotMagnifier::kYAxis);
    magnifier()->widgetWheelEvent(wheel_event);
  }

  if (obj != plot_->canvas()) {
    return false;
  }

  if (event->type() == QEvent::DragEnter) {
    emit dragEnterSignal(static_cast<QDragEnterEvent*>(event));
    return false;
  }

  if (event->type() == QEvent::DragLeave) {
    emit dragLeaveSignal(static_cast<QDragLeaveEvent*>(event));
    return false;
  }

  if (event->type() == QEvent::Drop) {
    emit dropSignal(static_cast<QDropEvent*>(event));
    return false;
  }

  if (event->type() == QEvent::Wheel) {
    auto* wheel_event = static_cast<QWheelEvent*>(event);
    magnifier()->setDefaultMode(PlotMagnifier::kBothAxes);

    const bool ctrl_modifier = wheel_event->modifiers() == Qt::ControlModifier;
    const QRectF legend_rect = legend()->geometry(plot_->canvas()->rect());
    if (ctrl_modifier && legend()->isVisible() && legend_rect.contains(wheel_event->position())) {
      const int previous_size = legend()->font().pointSize();
      int new_size = previous_size;
      if (wheel_event->angleDelta().y() > 0) {
        new_size = std::min(13, previous_size + 1);
      } else if (wheel_event->angleDelta().y() < 0) {
        new_size = std::max(7, previous_size - 1);
      }
      if (new_size != previous_size) {
        setLegendSize(new_size);
        emit legendSizeChanged(new_size);
      }
      return true;
    }
    return false;
  }

  if (event->type() == QEvent::MouseButtonPress) {
    auto* mouse_event = static_cast<QMouseEvent*>(event);
    if (mouse_event->button() == Qt::LeftButton && mouse_event->modifiers() == Qt::NoModifier) {
      const QwtPlotItem* clicked_item = legend()->processMousePressEvent(mouse_event);
      if (clicked_item == nullptr) {
        return false;
      }
      for (auto& info : curveList()) {
        if (clicked_item == info.curve) {
          setCurveVisible(info.source_name, !info.curve->isVisible());
          return true;
        }
      }
    }
  }

  return false;
}

}  // namespace PJ
