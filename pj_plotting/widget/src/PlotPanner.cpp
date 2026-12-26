// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_plotting/PlotPanner.h"

#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <QPixmap>
#include <utility>

#include "pj_plotting/PlotRhiCanvas.h"
#include "pj_widgets/SvgUtil.h"

namespace PJ {

QPixmap PlotPanner::grab() const {
  auto* rhi_canvas = qobject_cast<PlotRhiCanvas*>(canvas());
  if (rhi_canvas != nullptr) {
    const QImage image = rhi_canvas->grabFramebuffer();
    if (!image.isNull()) {
      QPixmap pixmap = QPixmap::fromImage(image);
      pixmap.setDevicePixelRatio(image.devicePixelRatio());
      return pixmap;
    }
  }
  return Panner::grab();
}

void PlotPanner::moveCanvas(int dx, int dy) {
  if (dx == 0 && dy == 0) {
    return;
  }

  const auto moved = [this](splot::PlotView::Axis axis, int shift) {
    const splot::ScaleMap map = view()->scaleMap(axis);
    return std::pair(
        map.invTransform(map.transform(map.s1()) - shift), map.invTransform(map.transform(map.s2()) - shift));
  };
  const auto [x1, x2] = moved(splot::PlotView::X_AXIS, dx);
  const auto [y1, y2] = moved(splot::PlotView::Y_AXIS, dy);
  setRanges(x1, x2, y1, y2);

  QRectF new_rect;
  new_rect.setLeft(x1);
  new_rect.setRight(x2);
  new_rect.setBottom(y1);
  new_rect.setTop(y2);
  // Synchronous history consumers serialize from this signal: setRanges() has
  // replotted, so they capture the gesture that just committed.
  emit rescaled(new_rect);
}

void PlotPanner::widgetMousePressEvent(QMouseEvent* event) {
  Qt::MouseButton button;
  Qt::KeyboardModifiers modifiers;
  getMouseButton(button, modifiers);

  if (event->button() == button && event->modifiers() == modifiers) {
    const QPixmap& pixmap = loadSvg(":/resources/svg/move_view.svg", currentTheme());
    QApplication::setOverrideCursor(QCursor(pixmap.scaled(24, 24)));
    cursor_overridden_ = true;
  }
  Panner::widgetMousePressEvent(event);
}

void PlotPanner::widgetMouseReleaseEvent(QMouseEvent* event) {
  if (cursor_overridden_) {
    QApplication::restoreOverrideCursor();
    cursor_overridden_ = false;
  }
  Panner::widgetMouseReleaseEvent(event);
}

}  // namespace PJ
