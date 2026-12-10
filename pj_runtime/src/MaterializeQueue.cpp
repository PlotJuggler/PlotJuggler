// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#include "pj_runtime/MaterializeQueue.h"

#include <QMetaObject>
#include <algorithm>
#include <utility>

namespace PJ {

MaterializeQueue::LaneId MaterializeQueue::registerLane(SubmitCallback submit, DrainedCallback on_drained) {
  const auto id = static_cast<LaneId>(lanes_.size());
  lanes_.push_back(Lane{std::move(submit), std::move(on_drained)});
  return id;
}

void MaterializeQueue::enqueue(LaneId lane, const std::string& key) {
  if (!queued(lane, key)) {
    waiting_.push_back(Item{lane, key});
    changed();
  }
}

void MaterializeQueue::erase(LaneId lane, std::string_view key) {
  if (std::erase_if(waiting_, [lane, key](const Item& item) { return item.lane == lane && item.key == key; }) > 0) {
    changed();
  }
}

bool MaterializeQueue::queued(LaneId lane, std::string_view key) const {
  return std::ranges::any_of(waiting_, [lane, key](const Item& item) { return item.lane == lane && item.key == key; });
}

void MaterializeQueue::schedule() {
  while (!waiting_.empty() && activeChunks() < kMaxRunningChunks) {
    const Item item = std::move(waiting_.front());
    waiting_.pop_front();
    if (item.lane < lanes_.size() && lanes_[item.lane].submit && lanes_[item.lane].submit(item.key)) {
      ++running_;
    }
  }
  for (const Lane& lane : lanes_) {
    if (lane.on_drained) {
      lane.on_drained();
    }
  }
  changed();
}

void MaterializeQueue::setChangedSink(std::function<void()> sink) {
  changed_sink_ = std::move(sink);
}

void MaterializeQueue::changed() {
  if (!changed_sink_ || std::exchange(change_posted_, true)) {
    return;
  }
  QMetaObject::invokeMethod(
      &context_,
      [this] {
        change_posted_ = false;
        changed_sink_();
      },
      Qt::QueuedConnection);
}

void MaterializeQueue::scheduleDeferred() {
  QMetaObject::invokeMethod(&context_, [this] { schedule(); }, Qt::QueuedConnection);
}

void MaterializeQueue::onChunkFinished() {
  if (running_ > 0) {
    --running_;
  }
  scheduleDeferred();
}

void MaterializeQueue::cancelChunk(GridRunner& runner, std::shared_ptr<GridRunner::Job>& job) {
  if (job == nullptr) {
    return;
  }
  if (running_ > 0) {
    --running_;
  }
  const bool draining = runner.cancel(job, [this, alive = std::weak_ptr<const int>(lifetime_)] {
    if (!alive.expired()) {
      --draining_;
      schedule();
    }
  });
  draining_ += draining ? 1 : 0;
  job = nullptr;
}

}  // namespace PJ
