// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "LayoutRestoreSession.h"

#include <algorithm>
#include <utility>

namespace PJ {

std::optional<MainWindow::LayoutRestoreSession::State> MainWindow::LayoutRestoreSession::next(State from, Event event) {
  switch (from) {
    case State::kPreparing:
      if (event == Event::kWaitForData) {
        return State::kWaitingForData;
      }
      break;
    case State::kWaitingForData:
      if (event == Event::kDataArrived) {
        return State::kDraining;
      }
      break;
    case State::kDraining:
      break;
    case State::kSettled:
      return std::nullopt;
  }
  if (event == Event::kSettle) {
    return State::kSettled;
  }
  return std::nullopt;
}

MainWindow::LayoutRestoreSession::LayoutRestoreSession(quint64 load, std::function<void(bool, quint64)> on_settled)
    : load_(load), on_settled_(std::move(on_settled)) {}

MainWindow::LayoutRestoreSession::~LayoutRestoreSession() {
  clearWaiters();
}

bool MainWindow::LayoutRestoreSession::advance(Event event) {
  const std::optional<State> to = next(state_, event);
  if (!to.has_value()) {
    return false;
  }
  state_ = *to;
  return true;
}

bool MainWindow::LayoutRestoreSession::waitForData() {
  return advance(Event::kWaitForData);
}

bool MainWindow::LayoutRestoreSession::dataArrived() {
  return advance(Event::kDataArrived);
}

bool MainWindow::LayoutRestoreSession::settle(bool success) {
  if (!advance(Event::kSettle)) {
    return false;
  }
  clearWaiters();
  if (on_settled_) {
    on_settled_(success, load_);
  }
  return true;
}

void MainWindow::LayoutRestoreSession::addWaiter(std::function<bool()> pending, QMetaObject::Connection conn) {
  waiters_.push_back(Waiter{.pending = std::move(pending), .conn = std::move(conn)});
}

bool MainWindow::LayoutRestoreSession::waiting() const {
  return std::any_of(
      waiters_.begin(), waiters_.end(), [](const Waiter& waiter) { return waiter.pending && waiter.pending(); });
}

void MainWindow::LayoutRestoreSession::clearWaiters() {
  for (const Waiter& waiter : waiters_) {
    QObject::disconnect(waiter.conn);
  }
  waiters_.clear();
}

}  // namespace PJ
