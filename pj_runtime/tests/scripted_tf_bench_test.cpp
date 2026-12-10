// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// PJ_BENCH=1 measurements of scripted TF (on-demand kFrameTransforms): the GUI-thread cost of the dataset TF rebuilds
// that script edits and reruns trigger, and the materialization time of a scalar-only trajectory.

#include <gtest/gtest.h>

#include <QObject>
#include <chrono>
#include <cstdio>
#include <string>
#include <vector>

#include "event_pump_test_utils.h"
#include "pj_base/builtin/builtin_object_codec.hpp"
#include "pj_base/sdk/object_topic_metadata.hpp"
#include "pj_base/sdk/platform.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/OnDemandService.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/TfRunner.h"
#include "pj_runtime/TransformService.h"

namespace PJ {
namespace {

constexpr Timestamp kSec = 1'000'000'000LL;
using Clock = std::chrono::steady_clock;

double millisSince(Clock::time_point began) {
  return std::chrono::duration<double, std::milli>(Clock::now() - began).count();
}

struct BenchFixture {
  BenchFixture() {
    session.enableTransforms();
    auto domain = manager.dataEngine().createTimeDomain("dom");
    ds = manager.dataEngine()
             .createDataset(DatasetDescriptor{.source_name = "bench.mcap", .time_domain_id = *domain})
             .value();
    QObject::connect(
        manager.transformService(), &TransformService::datasetTransformsReady, &receiver,
        [this](DatasetId) { ++ready; });
  }

  void addScalar(const std::string& name, int samples, Timestamp period) {
    DataWriter writer = manager.dataEngine().createWriter();
    auto handle = writer.registerScalarSeries(ds, name, NumericType::kFloat64);
    for (int i = 0; i < samples; ++i) {
      writer.appendScalar(*handle, (i + 1) * period, static_cast<double>(i));
    }
    manager.dataEngine().commitChunks(writer.flushAll());
    session.catalogModel().rebuildFromDatastore();
  }

  /// A recorded `/tf` topic of `entries` messages, four edges each, at 100 Hz (owned bytes: no parser decode).
  void addRecordedTf(int entries) {
    auto topic = manager.objectStore().findOrRegisterTopic(
        {ds, "/tf",
         sdk::ObjectTopicMetadataBuilder()
             .builtinObjectType(sdk::BuiltinObjectType::kFrameTransforms)
             .build()
             .value()});
    const char* chain[] = {"map", "odom", "base_link", "lidar", "camera"};
    for (int i = 0; i < entries; ++i) {
      const Timestamp t = (i + 1) * (kSec / 100);
      sdk::FrameTransforms batch;
      for (int edge = 0; edge < 4; ++edge) {
        sdk::FrameTransform tf;
        tf.timestamp_ns = t;
        tf.parent_frame_id = chain[edge];
        tf.child_frame_id = chain[edge + 1];
        tf.translation = {static_cast<double>(i) * 0.01, 0.0, 0.0};
        batch.transforms.push_back(tf);
      }
      auto bytes = serializeBuiltinObject(sdk::BuiltinObject{batch});
      EXPECT_TRUE(manager.objectStore().pushOwned(*topic, t, std::move(*bytes)).has_value());
    }
    manager.transformService()->rebuildFromStore(ds);
  }

  RecipeGraph::Recipe tfRecipe(const std::string& id, const std::string& child, double offset) const {
    RecipeGraph::Recipe r;
    r.owner_plugin = "bench";
    r.user_id = id;
    r.language = "luau";
    r.inputs = {"x"};
    r.outputs = {{"tf", scripting::OutputType::kObject, sdk::BuiltinObjectType::kFrameTransforms}};
    r.script = "local inputs = ...\nreturn { tf = pj.tf.new():add{parent = 'base_link', child = '" + child +
               "', translation = {inputs.x + " + std::to_string(offset) + ", 0, 0}}:finish() }";
    return r;
  }

  bool allComplete(const std::vector<std::string>& keys) {
    for (const std::string& key : keys) {
      const auto state = manager.onDemandService().transforms().state(key);
      if (!state || !state->complete) {
        return false;
      }
    }
    return true;
  }

  bool waitAll(const std::vector<std::string>& keys, int timeout_ms = 120'000) {
    test::pumpUntil([&] { return allComplete(keys); }, timeout_ms);
    return allComplete(keys);
  }

  AppSession session;
  SessionManager& manager = session.sessionManager();
  DatasetId ds = 0;
  QObject receiver;
  int ready = 0;
};

// The cost of one TransformService::rebuildFromStore against the recorded TF it re-reads; then, with K scripted TF
// nodes installed, the rebuilds (datasetTransformsReady emissions) and GUI-thread time of one script edit and of a
// rerun of all K nodes, until every node is complete again.
TEST(ScriptedTfBench, RebuildCostOfEditsAndReruns) {
  if (!sdk::getEnv("PJ_BENCH")) {
    GTEST_SKIP() << "set PJ_BENCH=1";
  }
  constexpr int kScalarSamples = 1'000;
  for (const int recorded : {1'500, 100'000}) {
    for (const int nodes : {1, 10}) {
      BenchFixture fx;
      fx.addScalar("x", kScalarSamples, kSec / 100);
      fx.addRecordedTf(recorded);

      const int rebuild_runs = 5;
      Clock::time_point began = Clock::now();
      for (int run = 0; run < rebuild_runs; ++run) {
        fx.manager.transformService()->rebuildFromStore(fx.ds);
      }
      const double rebuild_ms = millisSince(began) / rebuild_runs;

      std::vector<std::string> keys;
      for (int i = 0; i < nodes; ++i) {
        RecipeGraph::Recipe recipe = fx.tfRecipe("s" + std::to_string(i), "sensor" + std::to_string(i), 0.0);
        keys.push_back(recipe.key());
        ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
      }
      ASSERT_TRUE(fx.waitAll(keys));

      fx.ready = 0;
      began = Clock::now();
      ASSERT_TRUE(fx.manager.onDemandService().install(fx.tfRecipe("s0", "sensor0", 1.0)).has_value());
      const double edit_sync_ms = millisSince(began);
      const int edit_sync_ready = fx.ready;
      ASSERT_TRUE(fx.waitAll(keys));
      const double edit_total_ms = millisSince(began);
      const int edit_ready = fx.ready;

      fx.ready = 0;
      began = Clock::now();
      fx.manager.onDemandService().rerun(keys);
      const double rerun_sync_ms = millisSince(began);
      const int rerun_sync_ready = fx.ready;
      ASSERT_TRUE(fx.waitAll(keys));
      const double rerun_total_ms = millisSince(began);
      const int rerun_ready = fx.ready;

      std::printf(
          "[ScriptedTfBench] recorded %6d msgs x4 edges, %2d TF nodes: one rebuild %8.2f ms | edit: sync %8.2f ms "
          "(%d rebuilds), to complete %8.2f ms (%d rebuilds+publishes) | rerun all: sync %8.2f ms (%d rebuilds), to "
          "complete %8.2f ms (%d rebuilds+publishes)\n",
          recorded, nodes, rebuild_ms, edit_sync_ms, edit_sync_ready, edit_total_ms, edit_ready, rerun_sync_ms,
          rerun_sync_ready, rerun_total_ms, rerun_ready);
    }
  }
}

// The wall time to materialize a scalar-only Luau trajectory of N instants (one node, one scalar input), from install
// to complete, through GridRunner's scalar batch. Measured 2026-12-09 (Release, Linux x86_64): about 15 us per instant;
// the per-instant path (scalar batch disabled) took about 1.1 ms per instant on the same inputs.
TEST(ScriptedTfBench, ScalarTrajectoryMaterialization) {
  if (!sdk::getEnv("PJ_BENCH")) {
    GTEST_SKIP() << "set PJ_BENCH=1";
  }
  for (const int samples : {10'000, 100'000}) {
    BenchFixture fx;
    fx.addScalar("x", samples, kSec / 100);
    RecipeGraph::Recipe recipe = fx.tfRecipe("traj", "drone", 0.0);
    const std::string key = recipe.key();
    const Clock::time_point began = Clock::now();
    ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
    ASSERT_TRUE(fx.waitAll({key}, 600'000));
    const double total_ms = millisSince(began);
    const auto state = fx.manager.onDemandService().transforms().state(key);
    std::printf(
        "[ScriptedTfBench] scalar trajectory %6d instants: %9.1f ms to complete, %llu entries, %.2f us/instant\n",
        samples, total_ms, static_cast<unsigned long long>(state->entries), total_ms * 1000.0 / samples);
  }
}

}  // namespace
}  // namespace PJ
