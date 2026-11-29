// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MIT
//
// Private to pj_agent_tools (not installed): the helpers and types the tool executor translation units share, plus the
// executors tool_registry.cpp registers. Everything used by only one file stays in that file's anonymous namespace.
#pragma once

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <nlohmann/json.hpp>
#include <optional>
#include <pj_base/type_tree.hpp>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "pj_runtime/agent_tools/derived_recipes.hpp"
#include "pj_runtime/agent_tools/series_stats.hpp"
#include "pj_runtime/agent_tools/tool_context.hpp"

namespace PJ::agent_tools::detail {

using nlohmann::json;

// How a multi-input transform would fare BEFORE anything is installed. Unless its class declares join = "hold", PJ4
// joins the inputs of a multi-input transform on EXACT timestamp equality (pj_datastore runMimoIncremental), so inputs
// sharing no timestamps produce a zero-point series: created "successfully", drawn as nothing, with no error. Not a
// rare corner: two recordings of the same robot are exactly that. This measures the real intersection rather than
// guessing from sample rates (two 100 Hz series offset by half a sample share nothing, which a rate comparison would
// call compatible).
struct JoinForecast {
  bool checked = false;            // false when an input could not be read; draw no conclusion
  std::size_t shared = 0;          // rows the join yields: timestamps common to every input (see forecastJoin for hold)
  std::size_t smallest = 0;        // the ceiling for `shared`: rows in the shortest input (first input under hold)
  std::vector<std::string> rates;  // "path (100.0 Hz, 200 samples)" per input, for the message
};

// Reads every input and counts the timestamps they all share. checked=false
// when any input fails to resolve or read. With `hold` it counts what a join = "hold" class yields instead: the samples
// of the first input from the moment every other input has one.
JoinForecast forecastJoin(
    const ToolContext& ctx, const PJ::sdk::CatalogSnapshot& catalog, const std::vector<std::string>& inputs,
    bool hold = false);

// Canonicalized paths from `args[key]`, a bare string or an array of strings (non-strings are skipped).
std::vector<std::string> requestedPaths(const json& args, const char* key);

// Read one series into timestamps + doubles, or return why not. Shared by both
// modes so a batch entry and a single read fail with the same wording.
struct SeriesRead {
  bool ok = false;
  std::string error;
  std::string path;     // the resolved path, which may differ from what was asked
  std::string topic;    // the owning topic — the key display-time conversion wants
  std::string dataset;  // dataset name; empty when at most one dataset is loaded
  std::vector<std::int64_t> ts;
  std::vector<double> vals;
  // Present only when a t_start_s/t_end_s window was requested and applied; echoed on the entry so a later turn knows
  // count/rate_hz/duration_s and the bucket time axis are the WINDOW's, not the whole series'.
  json window;
  // Computed by readOne on the full, unwindowed ts/vals (see FlatRunSummary for why it stays whole-series even when a
  // window narrows everything else here).
  FlatRunSummary flat;
  // display(ts) = ts*1e-9 + *display_offset_s: set by applyDisplayWindow when a window was applied (its anchor sample's
  // own ns->display conversion), so renderRawSamples derives t0_display_s from it instead of re-running the conversion
  // for the first sample. Absent when no window was requested.
  std::optional<double> display_offset_s;
};

// statsToJson plus best-effort display-time anchor (t_start_display_s) and the
// whole-series flat-run facts, each with its fixed interpretation note.
json statsWithDisplayStart(
    const SeriesStats& stats, ToolContext& ctx, const std::string& topic, const FlatRunSummary& flat);

// Resolves and reads `want` in full (no window); failure is reported in the
// result's ok/error, never thrown.
SeriesRead readOne(
    const PJ::sdk::CatalogSnapshot& catalog, ToolContext& ctx, const std::string& want,
    const TopicDatasetMap& topic_dataset);

// `base` with a "buckets" array attached, coarsened until the payload fits the
// response cap (plus a "note" when even the coarsest resolution does not fit).
json withCoarsenedBuckets(
    json base, std::span<const std::int64_t> ts, std::span<const double> vals, std::size_t max_points);

// The comparisons a threshold argument takes (create_markers' template, wait_for).
[[nodiscard]] inline bool isComparison(std::string_view op) {
  return op == ">" || op == "<" || op == ">=" || op == "<=";
}
inline constexpr const char* kComparisonError = "'comparison' must be one of >, <, >=, <=";

// The bounds and defaults the executors apply, which tool_registry.cpp's schemas advertise.
inline constexpr int kDefaultTopicLimit = 100;  // list_topics limit
inline constexpr int kMaxTopicLimit = 500;
inline constexpr int kDefaultMaxPoints = 200;  // read_series max_points
inline constexpr int kMaxPoints = 500;         // read_series max_points, evaluate buckets
inline constexpr double kDefaultWaitForTimeoutS = 60.0;
inline constexpr double kMaxWaitForTimeoutS = 3600.0;
inline constexpr std::int64_t kDefaultBudgetMs = 1000;  // evaluate budget_ms
inline constexpr std::int64_t kDefaultBudgetEvaluations = 50;

// Tool executors (registered by tool_registry.cpp): each a pure function of (args, host views) reporting every failure
// as data (ok=false); none throws on its own, and ToolRegistry::execute catches a throwing JSON getter on
// model-supplied arguments.

// read_series.cpp
ToolResult readSeriesTool(const json& args, ToolContext& ctx);
// Deferred: its continuation ends with the first sample of one series, arriving
// after the call, that satisfies a comparison, or fails at its timeout.
ToolResult waitForTool(const json& args, ToolContext& ctx);

// view_tools.cpp
ToolResult listTopics(const json& args, ToolContext& ctx);
ToolResult describeTopic(const json& args, ToolContext& ctx);
ToolResult playbackTool(const json& args, ToolContext& ctx);
ToolResult plotTabTool(const json& args, ToolContext& ctx);
ToolResult sceneViewTool(const json& args, ToolContext& ctx);
ToolResult reportStatus(const json& args, ToolContext& ctx);

// derived_tools.cpp
ToolResult createDerivedSeries(const json& args, ToolContext& ctx);
ToolResult evaluateSeries(const json& args, ToolContext& ctx);
ToolResult createDerivedObject(const json& args, ToolContext& ctx);
ToolResult createMarkers(const json& args, ToolContext& ctx);
ToolResult removeMarkers(const json& args, ToolContext& ctx);
ToolResult listCreated(const json& args, ToolContext& ctx);
ToolResult removeDerivedSeries(const json& args, ToolContext& ctx);

}  // namespace PJ::agent_tools::detail
