#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QList>
#include <QString>
#include <cstdint>
#include <optional>

#include "pj_marketplace/extension.hpp"

namespace PJ {

// Where the one running marketplace operation stands. ExtensionManager runs one operation at a time: everything asked
// for meanwhile waits in its InstallQueue, so no entry point can start a second one beside it.
enum class InstallQueueState : std::uint8_t {
  kIdle,       ///< Nothing running; the next waiting request may be dispatched.
  kRunning,    ///< Dispatched: running synchronously, or its download or archive read is in flight.
  kFinishing,  ///< The transfer ended and its completion handler runs: validation, the replace question (a modal
               ///< loop that spins events), promotion. Still busy: the handler owns the transaction directory.
};

enum class InstallQueueEvent : std::uint8_t {
  kDispatch,      ///< A waiting request became the running one.
  kTransferDone,  ///< Its transfer completed; the completion handler took over.
  kSettle,        ///< It reached its outcome (done, staged, unchanged or failed).
};

// The one transition function of the queue. nullopt means the event cannot happen in that state.
std::optional<InstallQueueState> nextInstallQueueState(InstallQueueState state, InstallQueueEvent event);

// One requested marketplace operation.
struct InstallRequest {
  enum class Kind : std::uint8_t { kInstall, kUpdate, kLocalZip, kUninstall, kDowngrade };
  // Dispatch order between waiting requests, FIFO within a lane: a user action is not stuck behind a batch.
  enum class Lane : std::uint8_t { kUser, kLocalZip, kBatch };

  Kind kind = Kind::kInstall;
  Lane lane = Lane::kUser;
  Extension extension;  ///< kInstall, kUpdate.
  QString id;           ///< The extension id; for kLocalZip empty until the archive's manifest names it.
  QString zip_path;     ///< kLocalZip: the canonical archive path.
};

// The waiting requests, the running one and the outcome counts of the current batch (every operation from the first
// dispatch out of an empty queue to the queue draining again). Pure bookkeeping: ExtensionManager runs the requests.
class InstallQueue {
 public:
  // Queues `request`; false (and nothing queued) when the same id, or the same archive, is running or waiting.
  bool enqueue(InstallRequest request);

  // From kIdle: makes the first request of the lowest lane the running one and returns it. nullopt when nothing waits
  // or an operation is running.
  std::optional<InstallRequest> dispatchNext();

  // Applies `event` to the state; false (state unchanged) when the transition function refuses it. kSettle also
  // clears the running request.
  bool apply(InstallQueueEvent event);

  InstallQueueState state() const {
    return state_;
  }

  // The running request, null when idle.
  const InstallRequest* active() const {
    return active_ ? &*active_ : nullptr;
  }

  // Names the running sideload once its manifest is read.
  void setActiveId(const QString& id);

  // The running or waiting request for `id`, null when there is none.
  const InstallRequest* find(const QString& id) const;

  int waitingCount() const {
    return static_cast<int>(waiting_.size());
  }

  // Outcome counts of the running request's batch; no-ops when nothing runs.
  void noteStaged();
  void noteFailed();

  int batchFailures() const {
    return failed_;
  }

  struct BatchOutcome {
    int staged = 0;
    int failed = 0;
  };

  // Once idle with nothing waiting: the finished batch's counts, reset for the next one. nullopt while a batch is still
  // open or when nothing ran since the last call.
  std::optional<BatchOutcome> takeFinishedBatch();

 private:
  InstallQueueState state_ = InstallQueueState::kIdle;
  std::optional<InstallRequest> active_;
  QList<InstallRequest> waiting_;
  bool batch_open_ = false;
  int staged_ = 0;
  int failed_ = 0;
};

}  // namespace PJ
