// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <optional>

#include "pj_runtime/CurveDescriptor.h"
#include "pj_runtime/agent_tools/series_stats.hpp"

namespace PJ {

class SessionManager;

enum class CurveStatsRange {
  kVisible,      // [x0, x1], in the display seconds of the plot's time axis
  kWholeSeries,  // every row, whatever the axis shows
};

// Statistics of one datastore series, read straight from the store: a plot's curve adapters serve only the visible
// window, so they cannot answer for the whole series. Samples are copied out under the reader and the statistics
// computed after it is released. A non-finite x0 or x1 under kVisible reads every row.
//
// kWholeSeries first waits for a derived series to finish replaying (DataEngine::awaitCompleteSeries), so call it on
// the GUI thread only. The visible window is mapped to raw time through the display offset of the curve's own dataset:
// curves of different datasets map the same window to different raw times.
//
// Null when the curve has no series to read (a vanished topic or column).
[[nodiscard]] std::optional<agent_tools::SeriesStats> computeCurveStats(
    SessionManager& session, const CurveDescriptor& curve, CurveStatsRange range, double x0 = 0.0, double x1 = 0.0);

}  // namespace PJ
