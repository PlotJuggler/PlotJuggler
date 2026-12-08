// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// MainWindow::LayoutRestoreSession: the whole transition table, and settle() as the one exit that reports a load
// exactly once. The end-to-end settle counts per load path are main_window_layout_settle_test's.

#include <gtest/gtest.h>

#include <QObject>
#include <optional>
#include <utility>
#include <vector>

#include "LayoutRestoreSession.h"

namespace {

using Session = PJ::MainWindow::LayoutRestoreSession;
using State = Session::State;
using Event = Session::Event;

struct Row {
  State from;
  Event event;
  std::optional<State> to;
};

TEST(LayoutRestoreSessionTest, TransitionTable) {
  const std::vector<Row> table = {
      {State::kPreparing, Event::kWaitForData, State::kWaitingForData},
      {State::kPreparing, Event::kDataArrived, std::nullopt},
      {State::kPreparing, Event::kSettle, State::kSettled},
      {State::kWaitingForData, Event::kWaitForData, std::nullopt},
      {State::kWaitingForData, Event::kDataArrived, State::kDraining},
      {State::kWaitingForData, Event::kSettle, State::kSettled},
      {State::kDraining, Event::kWaitForData, std::nullopt},
      {State::kDraining, Event::kDataArrived, std::nullopt},
      {State::kDraining, Event::kSettle, State::kSettled},
      {State::kSettled, Event::kWaitForData, std::nullopt},
      {State::kSettled, Event::kDataArrived, std::nullopt},
      {State::kSettled, Event::kSettle, std::nullopt},
  };
  for (const Row& row : table) {
    EXPECT_EQ(Session::next(row.from, row.event), row.to)
        << "from " << static_cast<int>(row.from) << " on " << static_cast<int>(row.event);
  }
}

TEST(LayoutRestoreSessionTest, SettleReportsOnceWithTheLoadId) {
  std::vector<std::pair<bool, quint64>> settles;
  Session session(7, [&settles](bool success, quint64 load) { settles.emplace_back(success, load); });
  EXPECT_EQ(session.state(), State::kPreparing);
  EXPECT_TRUE(session.waitForData());
  EXPECT_TRUE(session.dataArrived());
  EXPECT_TRUE(session.settle(true));
  EXPECT_FALSE(session.settle(false));
  EXPECT_FALSE(session.waitForData());
  EXPECT_EQ(session.state(), State::kSettled);
  ASSERT_EQ(settles.size(), 1U);
  EXPECT_EQ(settles.front(), std::make_pair(true, quint64{7}));
}

TEST(LayoutRestoreSessionTest, RefusedTransitionChangesNothing) {
  int settles = 0;
  Session session(1, [&settles](bool, quint64) { ++settles; });
  EXPECT_FALSE(session.dataArrived());
  EXPECT_EQ(session.state(), State::kPreparing);
  EXPECT_EQ(settles, 0);
}

TEST(LayoutRestoreSessionTest, WaitersGateUntilClearedAndSettleDisconnectsThem) {
  QObject sender;
  QObject receiver;
  bool busy = true;
  int reruns = 0;
  Session session(1, nullptr);
  session.addWaiter(
      [&busy]() { return busy; },
      QObject::connect(&sender, &QObject::objectNameChanged, &receiver, [&reruns]() { ++reruns; }));
  EXPECT_TRUE(session.waiting());
  sender.setObjectName(QStringLiteral("a"));
  EXPECT_EQ(reruns, 1);
  busy = false;
  EXPECT_FALSE(session.waiting());
  EXPECT_TRUE(session.settle(false));
  sender.setObjectName(QStringLiteral("b"));
  EXPECT_EQ(reruns, 1) << "a settled session's waiter still re-ran the gate";
}

}  // namespace
