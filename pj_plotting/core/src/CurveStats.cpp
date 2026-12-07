// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_plotting/CurveStats.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

#include "pj_base/types.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/query.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/Time.h"

namespace PJ {

std::optional<agent_tools::SeriesStats> computeCurveStats(
    SessionManager& session, const CurveDescriptor& curve, CurveStatsRange range, double x0, double x1) {
  Range<Timestamp> raw_range{
      .min = std::numeric_limits<Timestamp>::min(), .max = std::numeric_limits<Timestamp>::max()};
  if (range == CurveStatsRange::kWholeSeries) {
    // A derived series may still be replaying: a whole-series read finishes it first (pj_runtime invariant).
    session.dataEngine().awaitCompleteSeries(curve.topic_id);
  } else if (std::isfinite(x0) && std::isfinite(x1)) {
    const DisplayOffset offset = session.displayOffset(curve.dataset_id);
    const Timestamp raw_a = displaySecondsToRaw(fromAxisDouble(x0), offset);
    const Timestamp raw_b = displaySecondsToRaw(fromAxisDouble(x1), offset);
    raw_range = Range<Timestamp>{.min = std::min(raw_a, raw_b), .max = std::max(raw_a, raw_b)};
  }

  std::vector<Timestamp> timestamps;
  std::vector<double> values;
  {
    auto series_or = session.createReader().series(curve.topic_id, curve.column_index);
    if (!series_or.has_value()) {
      return std::nullopt;
    }
    auto cursor = series_or->samples(raw_range);
    cursor.forEach([&](const SeriesSample& sample) {
      timestamps.push_back(sample.timestamp);
      values.push_back(sample.value);
    });
  }
  return agent_tools::computeStats(timestamps, values);
}

}  // namespace PJ
