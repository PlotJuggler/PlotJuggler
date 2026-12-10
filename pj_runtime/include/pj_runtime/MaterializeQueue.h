// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QObject>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "pj_runtime/GridRunner.h"

namespace PJ {

/// Shared session-wide FIFO gate for background on-demand materialization (`SeriesRunner` and `TfRunner`):
/// enforces at most `kMaxRunningChunks` chunks running or draining on `EnginePool` across all background
/// materializers combined, outside `InFlightBudget`'s waiter line, so interactive playhead requests wait for at most
/// one chunk however many series and TF recipes are materializing.
///
/// GUI thread only. Runners must be destroyed before the queue they share (or cancel their chunks directly in their
/// destructors without rescheduling).
class MaterializeQueue {
 public:
  static constexpr std::size_t kMaxRunningChunks = 1;
  using LaneId = uint8_t;

  /// Called when a queued `(lane, key)` reaches the front and a slot is free. Returns true iff the lane actually
  /// started a `GridRunner::Job` (which then holds the slot until `onChunkFinished` or `cancelChunk`).
  using SubmitCallback = std::function<bool(const std::string& key)>;
  /// Called at the end of `schedule()` after draining ready slots (e.g. `SeriesRunner::notify`).
  using DrainedCallback = std::function<void()>;

  MaterializeQueue() = default;
  ~MaterializeQueue() = default;

  MaterializeQueue(const MaterializeQueue&) = delete;
  MaterializeQueue& operator=(const MaterializeQueue&) = delete;

  LaneId registerLane(SubmitCallback submit, DrainedCallback on_drained = {});

  /// Adds `(lane, key)` to the back of the FIFO if not already queued. Does not call `schedule()`.
  void enqueue(LaneId lane, const std::string& key);
  /// Removes `(lane, key)` from the waiting FIFO if present.
  void erase(LaneId lane, std::string_view key);
  [[nodiscard]] bool queued(LaneId lane, std::string_view key) const;

  /// Drains queued items while fewer than `kMaxRunningChunks` are running or draining, then notifies lanes.
  void schedule();
  /// Posts `schedule()` to the next event-loop turn (keeps an all-gap chunk from chaining inside the budget drain).
  void scheduleDeferred();

  /// Releases the running slot of a chunk that just delivered its result, and schedules the next turn.
  void onChunkFinished();
  /// Cancels `job` through `runner` and releases its slot (immediately if not running on the pool, else transferring
  /// the slot to `draining_` until the pool releases the run). No-op when `job` is null.
  void cancelChunk(GridRunner& runner, std::shared_ptr<GridRunner::Job>& job);

  [[nodiscard]] std::size_t activeChunks() const noexcept {
    return running_ + draining_;
  }
  /// No chunk waits, runs or drains: every queued materialization is done.
  [[nodiscard]] bool idle() const noexcept {
    return waiting_.empty() && activeChunks() == 0;
  }
  /// `sink` runs on the event-loop turn after `idle()` may have changed, once per turn: a chunk that finishes and
  /// re-queues its node within one call never reads as idle.
  void setChangedSink(std::function<void()> sink);

 private:
  struct Item {
    LaneId lane = 0;
    std::string key;
  };
  struct Lane {
    SubmitCallback submit;
    DrainedCallback on_drained;
  };

  void changed();

  std::vector<Lane> lanes_;
  std::deque<Item> waiting_;
  std::size_t running_ = 0;
  std::size_t draining_ = 0;
  std::function<void()> changed_sink_;
  bool change_posted_ = false;
  /// Expires with the queue: a cancelled chunk's release arriving later does nothing.
  std::shared_ptr<const int> lifetime_ = std::make_shared<const int>(0);
  /// Receiver of posted `schedule()`s, declared last so it destroys first and drops pending posts.
  QObject context_;
};

}  // namespace PJ
