#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QPixmap>
#include <QRectF>

#include "splot/interaction/panner.h"

namespace PJ {

class PlotPanner : public splot::Panner {
  Q_OBJECT
 public:
  explicit PlotPanner(splot::PlotView* view) : Panner(view) {}

  void moveCanvas(int dx, int dy) override;

 signals:
  void rescaled(QRectF rect);

 protected:
  // QWidget::render() does not capture QRhiWidget content. Read back the
  // authoritative QRhi framebuffer once when a pan begins so its transient drag
  // image contains the rendered plot instead of black pixels.
  [[nodiscard]] QPixmap grab() const override;
  void widgetMousePressEvent(QMouseEvent* event) override;
  void widgetMouseReleaseEvent(QMouseEvent* event) override;

 private:
  bool cursor_overridden_ = false;
};

}  // namespace PJ
