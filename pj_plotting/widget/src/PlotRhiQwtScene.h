#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Private to pj_plotting: the only code that reads Qwt objects for PlotRhiCanvas.

#include <splot/scene/scene.h>

#include <functional>
#include <optional>

class QwtPlot;

namespace PJ::plot_rhi {

// The scene `plot` shows now: its visible items, bottom X axis and left Y axis. Item ids are the QwtPlotItem addresses.
// A log or power axis is linear in the scene: its bounds, ticks, samples and positions are transformed here. The
// scene reads the plot's series and items when drawn, so it is valid until the plot changes.
[[nodiscard]] splot::Scene sceneFromQwt(const QwtPlot& plot);

// The PlotRhiCanvas::SceneSource of `plot`; it gives no scene once the plot is destroyed.
[[nodiscard]] std::function<std::optional<splot::Scene>()> qwtSceneSource(QwtPlot* plot);

}  // namespace PJ::plot_rhi
