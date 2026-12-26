#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <qwt_point_data.h>
#include <qwt_series_data.h>

#include <QPointF>

namespace PJ {

/// The samples of one plot curve: size(), sample(), boundingRect(), and setRectOfInterest(), which announces the
/// visible window. Code outside the plot widget family names series through these aliases, never through Qwt.
using PlotSeries = QwtSeriesData<QPointF>;

/// A PlotSeries over a QList<QPointF> (constructor or setSamples()).
using PlotPointSeries = QwtPointSeriesData;

}  // namespace PJ
