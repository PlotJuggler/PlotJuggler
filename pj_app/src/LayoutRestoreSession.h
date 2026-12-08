#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QDomDocument>
#include <QList>
#include <QMetaObject>
#include <cstddef>
#include <functional>
#include <optional>
#include <vector>

#include "LayoutXml.h"
#include "MainWindow.h"

namespace PJ {

// One layout load, from the id MainWindow::nextLayoutLoad announced to its layoutRestoreSettled. Every load
// (loadLayoutFromPath, loadLayoutDocument, the startup batch's layout) gets one from MainWindow::startLayoutLoad and
// ends through settle(), the only caller of the settled callback: a second settle is refused, so a load emits
// layoutRestoreSettled at most once whatever path ends it. A session dropped unsettled emits nothing (the window
// closing). A progressive restore's session is MainWindow::progressive_restore_ while the restore is in flight, and
// holds what the drain needs.
class MainWindow::LayoutRestoreSession {
 public:
  enum class State {
    kPreparing,       ///< reading, asking, starting sources; the synchronous leg applies and settles from here
    kWaitingForData,  ///< progressive: applied, curves bind as topics arrive, restore waiters pending
    kDraining,        ///< every waiter cleared: offsets, processors, the missing-curve question, the commit
    kSettled,         ///< layoutRestoreSettled emitted; terminal
  };
  enum class Event {
    kWaitForData,  ///< beginProgressiveLayoutRestore
    kDataArrived,  ///< onProgressiveLayoutDrained
    kSettle,       ///< settle()
  };
  // The transition table; nullopt for a transition the lifecycle does not have.
  [[nodiscard]] static std::optional<State> next(State from, Event event);

  // `on_settled` receives (success, load) once, from settle().
  LayoutRestoreSession(quint64 load, std::function<void(bool, quint64)> on_settled);
  ~LayoutRestoreSession();
  LayoutRestoreSession(const LayoutRestoreSession&) = delete;
  LayoutRestoreSession& operator=(const LayoutRestoreSession&) = delete;

  [[nodiscard]] quint64 load() const {
    return load_;
  }
  [[nodiscard]] State state() const {
    return state_;
  }
  // False, changing nothing, when the table refuses the transition.
  bool waitForData();
  bool dataArrived();
  // The one exit: clears the waiters, then reports `success` through the callback. False, reporting nothing, when
  // the session already settled.
  bool settle(bool success);

  // One reason the drain must wait, with the connection that re-runs MainWindow's gate when it may have cleared.
  void addWaiter(std::function<bool()> pending, QMetaObject::Connection conn);
  [[nodiscard]] bool waiting() const;
  [[nodiscard]] std::size_t waiterCount() const {
    return waiters_.size();
  }
  // Disconnects every waiter: before the drain, and when the restore is cancelled.
  void clearWaiters();

  // The progressive leg's data, set by beginProgressiveLayoutRestore. `policy` comes from the load's interactivity
  // and is read at the drain, never inferred from whether a batch survived.
  MissingCurvePolicy policy = MissingCurvePolicy::kPrompt;
  // Kept to the drain, where the processors replay.
  QDomDocument doc;
  // The rollback target of an aborted restore.
  std::optional<CapturedWorkspace> previous_workspace;
  // The streams' timeline tracks, resolved with the files' at begin and at the drain.
  LayoutTimelinePlan stream_tracks;
  // Applied at the drain, once the reloaded datasets' paths are registered.
  QList<layout_xml::DataSourceRef> timeline_sources;

 private:
  bool advance(Event event);

  struct Waiter {
    std::function<bool()> pending;
    QMetaObject::Connection conn;
  };
  const quint64 load_;
  std::function<void(bool, quint64)> on_settled_;
  State state_ = State::kPreparing;
  std::vector<Waiter> waiters_;
};

}  // namespace PJ
