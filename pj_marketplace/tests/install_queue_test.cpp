// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_marketplace/install_queue.hpp"

#include <gtest/gtest.h>

#include <optional>
#include <tuple>
#include <vector>

namespace PJ {
namespace {

using S = InstallQueueState;
using E = InstallQueueEvent;

// Every (state, event) pair: dispatch only from idle is the single-install guard, and a settled operation always
// returns to idle.
TEST(InstallQueueTransitions, Table) {
  const std::vector<std::tuple<S, E, std::optional<S>>> table = {
      {S::kIdle, E::kDispatch, S::kRunning},          {S::kIdle, E::kTransferDone, std::nullopt},
      {S::kIdle, E::kSettle, std::nullopt},           {S::kRunning, E::kDispatch, std::nullopt},
      {S::kRunning, E::kTransferDone, S::kFinishing}, {S::kRunning, E::kSettle, S::kIdle},
      {S::kFinishing, E::kDispatch, std::nullopt},    {S::kFinishing, E::kTransferDone, std::nullopt},
      {S::kFinishing, E::kSettle, S::kIdle},
  };
  for (const auto& [state, event, expected] : table) {
    EXPECT_EQ(nextInstallQueueState(state, event), expected)
        << "state " << static_cast<int>(state) << " event " << static_cast<int>(event);
  }
}

InstallRequest request(const QString& id, InstallRequest::Lane lane = InstallRequest::Lane::kUser) {
  InstallRequest r;
  r.kind = InstallRequest::Kind::kInstall;
  r.lane = lane;
  r.id = id;
  return r;
}

InstallRequest archive(const QString& path) {
  InstallRequest r;
  r.kind = InstallRequest::Kind::kLocalZip;
  r.lane = InstallRequest::Lane::kLocalZip;
  r.zip_path = path;
  return r;
}

TEST(InstallQueue, DispatchesUserThenArchivesThenBatchFifoWithinALane) {
  InstallQueue queue;
  ASSERT_TRUE(queue.enqueue(request("batch-1", InstallRequest::Lane::kBatch)));
  ASSERT_TRUE(queue.enqueue(archive("/a.zip")));
  ASSERT_TRUE(queue.enqueue(request("click-1")));
  ASSERT_TRUE(queue.enqueue(request("batch-2", InstallRequest::Lane::kBatch)));
  ASSERT_TRUE(queue.enqueue(request("click-2")));

  QStringList order;
  while (auto next = queue.dispatchNext()) {
    order << (next->id.isEmpty() ? next->zip_path : next->id);
    ASSERT_TRUE(queue.apply(E::kSettle));
  }
  EXPECT_EQ(order, (QStringList{"click-1", "click-2", "/a.zip", "batch-1", "batch-2"}));
}

TEST(InstallQueue, DispatchesNothingWhileAnOperationRuns) {
  InstallQueue queue;
  queue.enqueue(request("a"));
  queue.enqueue(request("b"));
  ASSERT_TRUE(queue.dispatchNext());
  EXPECT_FALSE(queue.dispatchNext());
  ASSERT_TRUE(queue.apply(E::kTransferDone));
  EXPECT_FALSE(queue.dispatchNext()) << "the completion handler still owns the operation";
  EXPECT_EQ(queue.waitingCount(), 1);
  ASSERT_TRUE(queue.apply(E::kSettle));
  EXPECT_EQ(queue.active(), nullptr);
  ASSERT_TRUE(queue.dispatchNext());
  EXPECT_EQ(queue.active()->id, "b");
}

TEST(InstallQueue, DropsARequestForATargetAlreadyRunningOrWaiting) {
  InstallQueue queue;
  ASSERT_TRUE(queue.enqueue(request("a")));
  ASSERT_TRUE(queue.enqueue(archive("/p.zip")));
  EXPECT_FALSE(queue.enqueue(request("a", InstallRequest::Lane::kBatch)));
  EXPECT_FALSE(queue.enqueue(archive("/p.zip")));
  ASSERT_TRUE(queue.dispatchNext());
  EXPECT_FALSE(queue.enqueue(request("a"))) << "running";

  // A sideload is matched by id once its manifest named it.
  ASSERT_TRUE(queue.apply(E::kSettle));
  ASSERT_TRUE(queue.dispatchNext());
  queue.setActiveId("from-zip");
  EXPECT_FALSE(queue.enqueue(request("from-zip")));
  EXPECT_NE(queue.find("from-zip"), nullptr);
}

TEST(InstallQueue, ReportsABatchOnceWhenItDrains) {
  InstallQueue queue;
  EXPECT_FALSE(queue.takeFinishedBatch()) << "nothing ran";
  queue.enqueue(request("a"));
  queue.enqueue(request("b"));

  ASSERT_TRUE(queue.dispatchNext());
  queue.noteStaged();
  ASSERT_TRUE(queue.apply(E::kSettle));
  EXPECT_FALSE(queue.takeFinishedBatch()) << "b still waits";

  ASSERT_TRUE(queue.dispatchNext());
  queue.noteFailed();
  EXPECT_EQ(queue.batchFailures(), 1);
  ASSERT_TRUE(queue.apply(E::kSettle));

  const auto outcome = queue.takeFinishedBatch();
  ASSERT_TRUE(outcome);
  EXPECT_EQ(outcome->staged, 1);
  EXPECT_EQ(outcome->failed, 1);
  EXPECT_FALSE(queue.takeFinishedBatch());
  EXPECT_EQ(queue.batchFailures(), 0);

  // Outcomes reported with nothing running (startup promotion) belong to no batch.
  queue.noteFailed();
  EXPECT_EQ(queue.batchFailures(), 0);
}

}  // namespace
}  // namespace PJ
