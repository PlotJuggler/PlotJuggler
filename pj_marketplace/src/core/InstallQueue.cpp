// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <algorithm>
#include <utility>

#include "pj_marketplace/install_queue.hpp"

namespace PJ {

std::optional<InstallQueueState> nextInstallQueueState(InstallQueueState state, InstallQueueEvent event) {
  using S = InstallQueueState;
  using E = InstallQueueEvent;
  switch (state) {
    case S::kIdle:
      return event == E::kDispatch ? std::optional{S::kRunning} : std::nullopt;
    case S::kRunning:
      if (event == E::kTransferDone) {
        return S::kFinishing;
      }
      return event == E::kSettle ? std::optional{S::kIdle} : std::nullopt;
    case S::kFinishing:
      return event == E::kSettle ? std::optional{S::kIdle} : std::nullopt;
  }
  return std::nullopt;
}

namespace {

bool sameTarget(const InstallRequest& a, const InstallRequest& b) {
  if (!a.zip_path.isEmpty() && a.zip_path == b.zip_path) {
    return true;
  }
  return !a.id.isEmpty() && a.id == b.id;
}

}  // namespace

bool InstallQueue::enqueue(InstallRequest request) {
  if ((active_ && sameTarget(*active_, request)) ||
      std::ranges::any_of(waiting_, [&](const InstallRequest& queued) { return sameTarget(queued, request); })) {
    return false;
  }
  waiting_.append(std::move(request));
  return true;
}

std::optional<InstallRequest> InstallQueue::dispatchNext() {
  if (waiting_.isEmpty() || !apply(InstallQueueEvent::kDispatch)) {
    return std::nullopt;
  }
  const auto next = std::ranges::min_element(
      waiting_, [](const InstallRequest& a, const InstallRequest& b) { return a.lane < b.lane; });
  active_ = *next;
  waiting_.erase(next);
  batch_open_ = true;
  return active_;
}

bool InstallQueue::apply(InstallQueueEvent event) {
  const std::optional<InstallQueueState> next = nextInstallQueueState(state_, event);
  if (!next) {
    return false;
  }
  state_ = *next;
  if (event == InstallQueueEvent::kSettle) {
    active_.reset();
  }
  return true;
}

void InstallQueue::setActiveId(const QString& id) {
  if (active_) {
    active_->id = id;
  }
}

const InstallRequest* InstallQueue::find(const QString& id) const {
  if (id.isEmpty()) {
    return nullptr;
  }
  if (active_ && active_->id == id) {
    return &*active_;
  }
  const auto it = std::ranges::find_if(waiting_, [&](const InstallRequest& queued) { return queued.id == id; });
  return it == waiting_.cend() ? nullptr : &*it;
}

void InstallQueue::noteStaged() {
  if (active_) {
    ++staged_;
  }
}

void InstallQueue::noteFailed() {
  if (active_) {
    ++failed_;
  }
}

std::optional<InstallQueue::BatchOutcome> InstallQueue::takeFinishedBatch() {
  if (!batch_open_ || state_ != InstallQueueState::kIdle || !waiting_.isEmpty()) {
    return std::nullopt;
  }
  batch_open_ = false;
  return BatchOutcome{std::exchange(staged_, 0), std::exchange(failed_, 0)};
}

}  // namespace PJ
