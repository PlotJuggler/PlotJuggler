// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "PlotRhiQwtScene.h"

#include <qwt_plot.h>
#include <qwt_plot_curve.h>
#include <qwt_plot_grid.h>
#include <qwt_plot_item.h>
#include <qwt_plot_marker.h>
#include <qwt_scale_div.h>
#include <qwt_scale_map.h>
#include <qwt_series_data.h>
#include <qwt_symbol.h>
#include <qwt_text.h>
#include <qwt_transform.h>

#include <QFont>
#include <QPainter>
#include <QPointer>
#include <QTransform>
#include <QWidget>
#include <algorithm>
#include <cstdint>
#include <memory>
#include <typeinfo>
#include <utility>
#include <vector>

#include "PlotRhiGeometry.h"
#include "pj_plotting/PlotCurve.h"
#include "pj_plotting/PlotLegend.h"
#include "pj_plotting/RevisionedSeries.h"

namespace PJ::plot_rhi {
namespace {

class QwtSeries : public splot::SeriesData {
 public:
  explicit QwtSeries(const QwtSeriesData<QPointF>& data) : data_(data) {}

  [[nodiscard]] std::size_t size() const final {
    return data_.size();
  }
  [[nodiscard]] QPointF sample(std::size_t index) const override {
    return data_.sample(index);
  }
  [[nodiscard]] QRectF boundingRect() const override {
    return data_.boundingRect();
  }
  [[nodiscard]] std::optional<std::uint64_t> contentRevision() const final {
    const auto* revisioned = dynamic_cast<const RevisionedSeries*>(&data_);
    return revisioned != nullptr ? std::optional(revisioned->contentRevision()) : std::nullopt;
  }
  [[nodiscard]] const void* identity() const final {
    return &data_;
  }

 private:
  const QwtSeriesData<QPointF>& data_;
};

// One axis of the plot. Its transformation (null: linear) takes data values to the scene's scale units.
struct Axis {
  explicit Axis(const QwtPlot& plot, QwtAxisId id) : map(plot.canvasMap(id)), division(plot.axisScaleDiv(id)) {
    if (const QwtTransform* source = map.transformation();
        source != nullptr && typeid(*source) != typeid(QwtNullTransform)) {
      transformation.reset(source->copy());
    }
  }

  [[nodiscard]] double toScene(double value) const {
    return transformation != nullptr ? transformation->transform(value) : value;
  }

  [[nodiscard]] splot::ScaleMap sceneMap() const {
    splot::ScaleMap result;
    result.setScaleInterval(toScene(map.s1()), toScene(map.s2()));
    result.setPaintInterval(map.p1(), map.p2());
    return result;
  }

  [[nodiscard]] splot::ScaleDiv sceneDiv() const {
    const auto ticks = [this](int type) {
      const QList<double> source = division.ticks(type);
      std::vector<double> result(source.begin(), source.end());
      for (double& tick : result) {
        tick = toScene(tick);
      }
      return result;
    };
    return {
        .lower = toScene(division.lowerBound()),
        .upper = toScene(division.upperBound()),
        .minor = ticks(QwtScaleDiv::MinorTick),
        .medium = ticks(QwtScaleDiv::MediumTick),
        .major = ticks(QwtScaleDiv::MajorTick),
    };
  }

  QwtScaleMap map;
  const QwtScaleDiv& division;
  std::shared_ptr<const QwtTransform> transformation;
};

// A series on a log or power axis.
class TransformedQwtSeries final : public QwtSeries {
 public:
  TransformedQwtSeries(const QwtSeriesData<QPointF>& data, const Axis& x_axis, const Axis& y_axis)
      : QwtSeries(data), x_(x_axis.transformation), y_(y_axis.transformation) {}

  [[nodiscard]] QPointF sample(std::size_t index) const override {
    return toScene(QwtSeries::sample(index));
  }
  [[nodiscard]] QRectF boundingRect() const override {
    const QRectF rect = QwtSeries::boundingRect();
    return {toScene(rect.topLeft()), toScene(rect.bottomRight())};
  }

 private:
  [[nodiscard]] QPointF toScene(const QPointF& point) const {
    return {x_ != nullptr ? x_->transform(point.x()) : point.x(), y_ != nullptr ? y_->transform(point.y()) : point.y()};
  }

  std::shared_ptr<const QwtTransform> x_;
  std::shared_ptr<const QwtTransform> y_;
};

// Hashes a scale map's transformation by identity: exact type plus parameters.
// False for a transformation of any other type (a subclass included), whose
// mapping cannot be fingerprinted reliably.
[[nodiscard]] bool hashTransformation(std::uint64_t& key, const QwtTransform* transformation) {
  if (transformation == nullptr || typeid(*transformation) == typeid(QwtNullTransform)) {
    hashUInt(key, 0U);
    return true;
  }
  if (typeid(*transformation) == typeid(QwtLogTransform)) {
    hashUInt(key, 1U);
    return true;
  }
  if (typeid(*transformation) == typeid(QwtPowerTransform)) {
    // The exponent is private; 2^exponent is strictly monotonic in it.
    hashUInt(key, 2U);
    hashDouble(key, transformation->transform(2.0));
    return true;
  }
  return false;
}

[[nodiscard]] splot::SceneSymbol::Style sceneSymbolStyle(QwtSymbol::Style style) {
  using Style = splot::SceneSymbol::Style;
  switch (style) {
    case QwtSymbol::NoSymbol:
      return Style::None;
    case QwtSymbol::Ellipse:
      return Style::Ellipse;
    case QwtSymbol::Rect:
      return Style::Rect;
    case QwtSymbol::Diamond:
      return Style::Diamond;
    case QwtSymbol::Triangle:
    case QwtSymbol::UTriangle:
      return Style::UpTriangle;
    case QwtSymbol::DTriangle:
      return Style::DownTriangle;
    case QwtSymbol::LTriangle:
      return Style::LeftTriangle;
    case QwtSymbol::RTriangle:
      return Style::RightTriangle;
    case QwtSymbol::Hexagon:
      return Style::Hexagon;
    case QwtSymbol::Cross:
      return Style::Cross;
    case QwtSymbol::XCross:
      return Style::XCross;
    case QwtSymbol::HLine:
      return Style::HLine;
    case QwtSymbol::VLine:
      return Style::VLine;
    case QwtSymbol::Star1:
      return Style::Star;
    default:
      return Style::Unsupported;
  }
}

[[nodiscard]] splot::SceneSymbol sceneSymbol(const QwtSymbol* symbol) {
  if (symbol == nullptr) {
    return {};
  }
  return {
      .style = sceneSymbolStyle(symbol->style()),
      .size = symbol->size(),
      .pen = symbol->pen(),
      .brush = symbol->brush(),
  };
}

[[nodiscard]] splot::SceneCurve::Style sceneCurveStyle(int style) {
  using Style = splot::SceneCurve::Style;
  switch (style) {
    case QwtPlotCurve::NoCurve:
      return Style::None;
    case QwtPlotCurve::Lines:
      return Style::Lines;
    case QwtPlotCurve::Sticks:
      return Style::Sticks;
    case QwtPlotCurve::Steps:
      return Style::Steps;
    case QwtPlotCurve::Dots:
      return Style::Dots;
    default:
      return Style::Unsupported;
  }
}

[[nodiscard]] splot::SceneCurve sceneCurve(const QwtPlotCurve& curve, const Axis& x_axis, const Axis& y_axis) {
  std::shared_ptr<const splot::SeriesData> series;
  if (const QwtSeriesData<QPointF>* data = curve.data(); data != nullptr) {
    if (x_axis.transformation != nullptr || y_axis.transformation != nullptr) {
      series = std::make_shared<TransformedQwtSeries>(*data, x_axis, y_axis);
    } else {
      series = std::make_shared<QwtSeries>(*data);
    }
  }
  const auto* plot_curve = dynamic_cast<const PlotCurve*>(&curve);
  return {
      .id = &curve,
      .name = curve.title().text(),
      .series = std::move(series),
      .style = sceneCurveStyle(curve.style()),
      .steps_inverted = curve.testCurveAttribute(QwtPlotCurve::Inverted),
      .orientation = curve.orientation(),
      .pen = curve.pen(),
      .baseline =
          curve.orientation() == Qt::Vertical ? y_axis.toScene(curve.baseline()) : x_axis.toScene(curve.baseline()),
      .dot_width = plot_curve != nullptr ? plot_curve->dotWidth() : 0.0,
      .symbol = sceneSymbol(curve.symbol()),
      .area_brush = curve.brush(),
      .fitted = curve.testCurveAttribute(QwtPlotCurve::Fitted),
  };
}

[[nodiscard]] splot::SceneGrid sceneGrid(const QwtPlotGrid& grid) {
  return {
      .id = &grid,
      .x_major = grid.xEnabled(),
      .y_major = grid.yEnabled(),
      .x_minor = grid.xMinEnabled(),
      .y_minor = grid.yMinEnabled(),
      .major_pen = grid.majorPen(),
      .minor_pen = grid.minorPen(),
  };
}

[[nodiscard]] splot::SceneMarker sceneMarker(const QwtPlotMarker& marker, const Axis& x_axis, const Axis& y_axis) {
  using LineStyle = splot::SceneMarker::LineStyle;
  LineStyle line_style = LineStyle::None;
  switch (marker.lineStyle()) {
    case QwtPlotMarker::NoLine:
      break;
    case QwtPlotMarker::HLine:
      line_style = LineStyle::HLine;
      break;
    case QwtPlotMarker::VLine:
      line_style = LineStyle::VLine;
      break;
    case QwtPlotMarker::Cross:
      line_style = LineStyle::Cross;
      break;
  }
  return {
      .id = &marker,
      .line_style = line_style,
      .line_pen = marker.linePen(),
      .position = QPointF(x_axis.toScene(marker.xValue()), y_axis.toScene(marker.yValue())),
      .symbol = sceneSymbol(marker.symbol()),
  };
}

// A marker that paints only its label: the geometry layers draw its line and
// symbol.
class LabelOnlyMarker final : public QwtPlotMarker {
 protected:
  void drawLines(QPainter*, const QRectF&, const QPointF&) const override {}
  void drawSymbol(QPainter*, const QRectF&, const QPointF&) const override {}
};

// Where QwtPlotMarker::drawLabel() puts `marker`'s label, in canvas pixels: the
// exact bounds hint for its recording.
[[nodiscard]] QRectF markerLabelBounds(
    const QwtPlotMarker& marker, const QwtScaleMap& x_map, const QwtScaleMap& y_map, const QRectF& canvas_rect,
    const QFont& font) {
  const QPointF position(x_map.transform(marker.xValue()), y_map.transform(marker.yValue()));
  Qt::Alignment alignment = marker.labelAlignment();
  QPointF aligned_position = position;
  QSizeF symbol_offset;

  switch (marker.lineStyle()) {
    case QwtPlotMarker::VLine:
      if (alignment & Qt::AlignTop) {
        aligned_position.setY(canvas_rect.top());
        alignment &= ~Qt::AlignTop;
        alignment |= Qt::AlignBottom;
      } else if (alignment & Qt::AlignBottom) {
        aligned_position.setY(canvas_rect.bottom() - 1.0);
        alignment &= ~Qt::AlignBottom;
        alignment |= Qt::AlignTop;
      } else {
        aligned_position.setY(canvas_rect.center().y());
      }
      break;
    case QwtPlotMarker::HLine:
      if (alignment & Qt::AlignLeft) {
        aligned_position.setX(canvas_rect.left());
        alignment &= ~Qt::AlignLeft;
        alignment |= Qt::AlignRight;
      } else if (alignment & Qt::AlignRight) {
        aligned_position.setX(canvas_rect.right() - 1.0);
        alignment &= ~Qt::AlignRight;
        alignment |= Qt::AlignLeft;
      } else {
        aligned_position.setX(canvas_rect.center().x());
      }
      break;
    default:
      if (const QwtSymbol* symbol = marker.symbol(); symbol != nullptr && symbol->style() != QwtSymbol::NoSymbol) {
        symbol_offset = (symbol->size() + QSizeF(1.0, 1.0)) / 2.0;
      }
      break;
  }

  qreal half_pen_width = marker.linePen().widthF() / 2.0;
  if (half_pen_width == 0.0) {
    half_pen_width = 0.5;
  }
  const qreal x_offset = std::max(half_pen_width, symbol_offset.width());
  const qreal y_offset = std::max(half_pen_width, symbol_offset.height());
  const QSizeF text_size = marker.label().textSize(font);
  const bool vertical = marker.labelOrientation() == Qt::Vertical;

  if (alignment & Qt::AlignLeft) {
    aligned_position.rx() -= x_offset + marker.spacing() + (vertical ? text_size.height() : text_size.width());
  } else if (alignment & Qt::AlignRight) {
    aligned_position.rx() += x_offset + marker.spacing();
  } else {
    aligned_position.rx() -= (vertical ? text_size.height() : text_size.width()) / 2.0;
  }
  if (alignment & Qt::AlignTop) {
    aligned_position.ry() -= y_offset + marker.spacing() + (vertical ? 0.0 : text_size.height());
  } else if (alignment & Qt::AlignBottom) {
    aligned_position.ry() += y_offset + marker.spacing() + (vertical ? text_size.width() : 0.0);
  } else {
    aligned_position.ry() += vertical ? text_size.width() / 2.0 : -text_size.height() / 2.0;
  }

  QTransform placement;
  placement.translate(aligned_position.x(), aligned_position.y());
  if (vertical) {
    placement.rotate(-90.0);
  }
  return placement.mapRect(QRectF(QPointF(), text_size));
}

// `item` drawn as QwtPlot::drawItems() does: with its axes' maps, in the canvas contents.
void drawItem(QPainter* painter, const QwtPlot& plot, const QwtPlotItem& item, const QwtPlotItem& axes_of) {
  item.draw(
      painter, plot.canvasMap(axes_of.xAxis()), plot.canvasMap(axes_of.yAxis()), QRectF(plot.canvas()->contentsRect()));
}

void drawMarkerLabel(QPainter* painter, const QwtPlot& plot, const QwtPlotMarker& marker) {
  LabelOnlyMarker label_marker;
  label_marker.setValue(marker.value());
  label_marker.setLineStyle(marker.lineStyle());
  label_marker.setLinePen(marker.linePen());
  label_marker.setLabel(marker.label());
  label_marker.setLabelAlignment(marker.labelAlignment());
  label_marker.setLabelOrientation(marker.labelOrientation());
  label_marker.setSpacing(marker.spacing());
  if (const QwtSymbol* source_symbol = marker.symbol();
      source_symbol != nullptr && source_symbol->style() != QwtSymbol::NoSymbol) {
    auto* placement_symbol = new QwtSymbol(source_symbol->style());
    placement_symbol->setSize(source_symbol->size());
    label_marker.setSymbol(placement_symbol);
  }
  drawItem(painter, plot, label_marker, marker);
}

}  // namespace

splot::Scene sceneFromQwt(const QwtPlot& plot) {
  using Painted = splot::ScenePaintedItem;
  const Axis x_axis(plot, QwtPlot::xBottom);
  const Axis y_axis(plot, QwtPlot::yLeft);
  splot::Scene scene{
      .contents = QRectF(plot.canvas()->contentsRect()),
      .font = plot.canvas()->font(),
      .background = plot.canvasBackground().color(),
      .x_map = x_axis.sceneMap(),
      .y_map = y_axis.sceneMap(),
      .x_div = x_axis.sceneDiv(),
      .y_div = y_axis.sceneDiv(),
      .mapping_key = std::nullopt,
      .items = {},
  };
  std::uint64_t mapping_key = PJ::kFnv1aOffsetBasis;
  if (hashTransformation(mapping_key, x_axis.map.transformation()) &&
      hashTransformation(mapping_key, y_axis.map.transformation())) {
    scene.mapping_key = mapping_key;
  }
  const QwtPlotItemList& items = plot.itemList();
  scene.items.reserve(static_cast<std::size_t>(items.size()));
  for (const QwtPlotItem* item : items) {
    if (!item->isVisible()) {
      continue;
    }
    if (const auto* curve = dynamic_cast<const QwtPlotCurve*>(item); curve != nullptr) {
      scene.items.emplace_back(sceneCurve(*curve, x_axis, y_axis));
    } else if (const auto* grid = dynamic_cast<const QwtPlotGrid*>(item); grid != nullptr) {
      scene.items.emplace_back(sceneGrid(*grid));
    } else if (const auto* marker = dynamic_cast<const QwtPlotMarker*>(item); marker != nullptr) {
      scene.items.emplace_back(sceneMarker(*marker, x_axis, y_axis));
      if (!marker->label().isEmpty()) {
        scene.items.emplace_back(
            Painted{
                .id = item,
                .kind = Painted::Kind::Marker,
                .draw = [&plot, marker](QPainter* painter) { drawMarkerLabel(painter, plot, *marker); },
                .bounds =
                    [&plot, marker] {
                      return markerLabelBounds(
                          *marker, plot.canvasMap(marker->xAxis()), plot.canvasMap(marker->yAxis()),
                          QRectF(plot.canvas()->contentsRect()), plot.canvas()->font());
                    },
            });
      }
    } else {
      const bool legend = dynamic_cast<const PlotLegend*>(item) != nullptr;
      scene.items.emplace_back(
          Painted{
              .id = item,
              .kind = legend ? Painted::Kind::Legend : Painted::Kind::Item,
              .draw = [&plot, item](QPainter* painter) { drawItem(painter, plot, *item, *item); },
              .bounds = {},
          });
    }
  }
  return scene;
}

std::function<std::optional<splot::Scene>()> qwtSceneSource(QwtPlot* plot) {
  return [plot = QPointer<QwtPlot>(plot)]() -> std::optional<splot::Scene> {
    if (plot == nullptr || plot->canvas() == nullptr) {
      return std::nullopt;
    }
    return sceneFromQwt(*plot);
  };
}

}  // namespace PJ::plot_rhi
