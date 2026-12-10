// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "pj_base/expected.hpp"
#include "pj_base/span.hpp"
#include "pj_base/types.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_runtime/GridRunner.h"
#include "pj_runtime/MaterializeQueue.h"
#include "pj_runtime/RecipeGraph.h"

namespace PJ {

/// Sole owner and background materializer for all `on_demand` `kFrameTransforms` outputs — both unpinned timeline
/// trajectories (evaluated in chunks of `kInstantsPerChunk` instants) and pinned findings (evaluated at their single
/// `*pinned_t` instant, e.g. `/tf_static` mounts). Shares `MaterializeQueue` with `SeriesRunner` so background
/// materialization obeys a single session-wide `kMaxRunningChunks` cap.
///
/// Registers, clears, parks (across restores) and retires its `kFrameTransforms` topics in `ObjectStore` directly
/// (`ResultHistory` never manages `kFrameTransforms` topics), and notifies `TransformService` (`transforms_published` /
/// `transforms_rebuilt`) so 3D views and downstream scripts see the live TF tree immediately with no ghost frames or
/// stale reparent conflicts across edits, removals, restores, reruns, and dataset suspends.
///
/// THREADING: GUI thread only; script evaluation and serialization run on `EnginePool` inside `GridRunner`. The store,
/// graph, runner and shared queue must outlive this object, whose destruction cancels its chunks.
class TfRunner {
 public:
  static constexpr std::size_t kInstantsPerChunk = 256;
  /// Minimum wall-clock gap between intermediate `transforms_published` notifications during multi-chunk replay;
  /// the first chunk and the final chunk always publish immediately.
  static constexpr std::chrono::milliseconds kPublishInterval{200};

  struct State {
    uint64_t entries = 0;  ///< instants with at least one serialized TF written since last reset
    bool complete = false;
  };

  using DatasetCallback = std::function<void(DatasetId)>;
  using LiveEdge = std::function<std::optional<Timestamp>(const RecipeGraph::Node& node)>;

  struct Hooks {
    DatasetCallback transforms_published;  ///< new TF entries written into ObjectStore -> publishDatasetTransforms
    DatasetCallback transforms_rebuilt;    ///< derived TF topic emptied/removed -> rebuildDatasetTransforms
    LiveEdge live_edge;                    ///< live-dataset cap (oldest newest sample across raw inputs)
  };

  /// `queue` is shared with `SeriesRunner` (`OnDemandService` owns it).
  TfRunner(ObjectStore& store, const RecipeGraph& graph, GridRunner& runner, Hooks hooks, MaterializeQueue& queue);
  ~TfRunner();

  TfRunner(const TfRunner&) = delete;
  TfRunner& operator=(const TfRunner&) = delete;

  /// True when `node` declares at least one `kFrameTransforms` output (pinned or unpinned).
  [[nodiscard]] static bool hasTransforms(const RecipeGraph::Node& node);

  /// Pre-flight name collision check before mutating `ObjectStore` or `ResultHistory` (ignoring topics already owned
  /// by this node or listed in `sibling_topics`, which the caller retires before `install`).
  [[nodiscard]] Status check(const RecipeGraph::Node& node, Span<const ObjectTopicId> sibling_topics = {}) const;
  /// Retires any `kFrameTransforms` topic currently owned by `node`'s key (active or parked) whose name is claimed by
  /// a non-TF object output in `node`, so `ResultHistory::install` can register the retyped output without colliding.
  std::vector<ObjectTopicId> retireConflicting(const RecipeGraph::Node& node);

  /// Installs or replaces `node`'s `kFrameTransforms` topics (reusing matching topic ids from the previous or parked
  /// entry, clearing their entries, and retiring any dropped topics). Returns retired topic ids.
  [[nodiscard]] Expected<std::vector<ObjectTopicId>> install(const RecipeGraph::Node& node);
  /// Node removed: cancels in-flight chunk, retires its TF topics and rebuilds TF. Returns retired topic ids.
  std::vector<ObjectTopicId> remove(std::string_view key);
  /// Restore removed the node and may reinstall it: cancels its chunk and keeps its topic ids for `install`.
  void park(std::string_view key);
  /// Retires parked topics no `install` reclaimed and rebuilds affected datasets' TF. Returns retired topic ids.
  std::vector<ObjectTopicId> sweepParked();

  /// Upstream or input meaning changed: empties the nodes' TF topics, rebuilds each dataset's TF once, and replays.
  void invalidate(const std::vector<std::string>& keys);
  /// Dataset storage about to change: cancels chunks, empties topics and rebuilds TF. Pair with `resume`.
  void suspend(DatasetId dataset);
  void resume(DatasetId dataset);

  /// Live stream tick: continues each unpinned TF node of `dataset` up to its live edge, and retries pinned TF nodes
  /// with no entry yet; a pinned node evaluates once its live edge reaches the pin.
  void appendLive(DatasetId dataset);
  /// Live stream ended: materializes any tail past the live edge, and pinned nodes the edge never reached.
  void endLive(DatasetId dataset);
  /// Bounds the TF topics of `dataset` to `budget`, as a stream bounds its own object topics; nodes installed later
  /// get it too. Without it a streamed dataset's TF topics hold every instant since the stream began.
  void setRetention(DatasetId dataset, RetentionBudget budget);

  [[nodiscard]] bool has(std::string_view key) const;
  [[nodiscard]] std::optional<State> state(std::string_view key) const;
  /// `kFrameTransforms` output topics of `key`, in declaration order.
  [[nodiscard]] std::vector<ObjectTopicId> topicsOf(std::string_view key) const;
  /// `kFrameTransforms` output topics of `key` across both active and parked entries (for pre-flight checks).
  [[nodiscard]] std::vector<ObjectTopicId> allTopicsOf(std::string_view key) const;
  /// Node key owning `topic`, or nullopt.
  [[nodiscard]] std::optional<std::string> keyOf(ObjectTopicId topic) const;

 private:
  struct Output {
    std::string name;
    ObjectTopicId topic;
  };
  struct Entry {
    DatasetId dataset = 0;
    std::optional<Timestamp> pinned_t;
    std::vector<Output> outputs;
    std::optional<Timestamp> watermark;
    SequentialUID seen;
    State state;
    std::chrono::steady_clock::time_point last_publish{};
    bool dirty = false;               ///< live update/end arrived while a chunk was in flight
    bool unpublished_writes = false;  ///< entries written to ObjectStore since last transforms_published/rebuilt
    std::shared_ptr<GridRunner::Job> chunk;
  };

  [[nodiscard]] bool wanted(const Entry& entry) const;
  void enqueue(const std::string& key);
  void pump(const std::string& key);
  bool submit(const std::string& key);
  void collect(const std::string& key, GridRunner::TransformBatch batch);
  void cancel(Entry& entry);
  /// Empties `entry`'s topics and forgets its progress, so the next chunk replays from the start.
  void reset(Entry& entry);
  /// Removes `entry`'s topics from the store, appending them to `retired` and its dataset to `rebuilt`.
  void retire(const Entry& entry, std::vector<ObjectTopicId>& retired, std::unordered_set<DatasetId>& rebuilt);
  void rebuild(const std::unordered_set<DatasetId>& datasets);
  [[nodiscard]] static std::vector<ObjectTopicId> topicIdsOf(const Entry& entry);

  ObjectStore& store_;
  const RecipeGraph& graph_;
  GridRunner& runner_;
  Hooks hooks_;
  MaterializeQueue& queue_;
  MaterializeQueue::LaneId lane_ = 0;
  std::map<std::string, Entry, std::less<>> nodes_;
  std::map<std::string, Entry, std::less<>> parked_;
  std::map<DatasetId, int> holds_;
  std::unordered_set<DatasetId> live_;
  std::unordered_map<DatasetId, RetentionBudget> retention_;
};

}  // namespace PJ
