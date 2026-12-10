// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// End-to-end integration tests for scripted TF creation via on-demand kFrameTransforms (TfRunner):
// Luau & Python scalar trajectories, pinned /tf_static findings, live append, edit/remove/restore rebuilds,
// and DerivedObjects save/restore.

#include <gtest/gtest.h>

#include <QDomDocument>
#include <QObject>
#include <QTemporaryDir>
#include <atomic>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "event_pump_test_utils.h"
#include "on_demand_test_utils.h"
#include "pj_base/builtin/builtin_object_codec.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DerivedObjects.h"
#include "pj_runtime/MaterializeQueue.h"
#include "pj_runtime/OnDemandService.h"
#include "pj_runtime/SeriesRunner.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/TfRunner.h"
#include "pj_runtime/TransformService.h"
#include "pj_scripting/object_script.h"
#include "pj_tf/tf_buffer.h"

namespace PJ {
namespace {

constexpr Timestamp kSec = 1'000'000'000LL;

struct ScriptedTfFixture {
  /// `gated_run`: the `test::FakeRun` installed for this session, whose held runs the destructor lets through, so an
  /// assertion failure cannot deadlock the pool's join.
  explicit ScriptedTfFixture(test::FakeRun* gated_run = nullptr) : gated_run_(gated_run) {
    session.enableTransforms();
    auto domain = manager.dataEngine().createTimeDomain("dom");
    EXPECT_TRUE(domain.has_value());
    ds = manager.dataEngine()
             .createDataset(DatasetDescriptor{.source_name = "flight.mcap", .time_domain_id = *domain})
             .value();
  }

  ~ScriptedTfFixture() {
    if (gated_run_ != nullptr) {
      gated_run_->allow(1 << 20);
    }
  }

  TopicId addScalarSeries(const std::string& name, const std::vector<std::pair<Timestamp, double>>& samples) {
    DataWriter writer = manager.dataEngine().createWriter();
    auto handle = writer.registerScalarSeries(ds, name, NumericType::kFloat64);
    EXPECT_TRUE(handle.has_value());
    for (const auto& [ts, val] : samples) {
      writer.appendScalar(*handle, ts, val);
    }
    manager.dataEngine().commitChunks(writer.flushAll());
    session.catalogModel().rebuildFromDatastore();
    return handle->topic_id;
  }

  void appendScalar(TopicId tid, const std::vector<std::pair<Timestamp, double>>& samples) {
    DataWriter writer = manager.dataEngine().createWriter();
    for (const auto& [ts, val] : samples) {
      EXPECT_TRUE(writer.beginRow(tid, ts).has_value());
      writer.set(tid, 0, val);
      EXPECT_TRUE(writer.finishRow(tid).has_value());
    }
    manager.dataEngine().commitChunks(writer.flushAll());
  }

  bool waitTfDone(const std::string& key, int timeout_ms = 5000) {
    const auto is_done = [&] {
      const auto st = manager.onDemandService().transforms().state(key);
      return st.has_value() && st->complete;
    };
    test::pumpUntil(is_done, timeout_ms);
    return is_done();
  }

  std::optional<pj::tf::Transform> lookup(
      const std::string& target, const std::string& source, Timestamp t_ns,
      pj::tf::Clock clock = pj::tf::Clock::kHeader) {
    const auto buf = manager.transformService()->transformBuffer(ds);
    if (!buf) {
      return std::nullopt;
    }
    const auto res = buf->tryLookupTransform(target, source, pj::tf::TimePoint(pj::tf::Duration(t_ns)), clock);
    return res.has_value() ? std::optional<pj::tf::Transform>{*res} : std::nullopt;
  }

  test::FakeRun* gated_run_ = nullptr;
  AppSession session;
  SessionManager& manager = session.sessionManager();
  DatasetId ds = 0;
};

RecipeGraph::Recipe makeTfRecipe(
    std::string id, std::string language, std::vector<std::string> inputs, std::string script,
    std::optional<Timestamp> pinned_t = std::nullopt) {
  RecipeGraph::Recipe r;
  r.owner_plugin = "test";
  r.user_id = std::move(id);
  r.language = std::move(language);
  r.inputs = std::move(inputs);
  r.outputs = {{"tf", scripting::OutputType::kObject, sdk::BuiltinObjectType::kFrameTransforms}};
  r.script = std::move(script);
  r.pinned_t = pinned_t;
  return r;
}

// --- On-demand kFrameTransforms (TfRunner) ---

TEST(ScriptedTfTest, OnDemand_LuauScalarTrajectoryMaterializesAcrossMultipleChunks) {
  ScriptedTfFixture fx;
  std::vector<std::pair<Timestamp, double>> xs, ys, zs, yaws;
  constexpr int kSamples = 300;  // exceeds TfRunner::kInstantsPerChunk (256)
  for (int i = 0; i < kSamples; ++i) {
    const Timestamp t = (i + 1) * (kSec / 10);
    xs.emplace_back(t, static_cast<double>(i));
    ys.emplace_back(t, static_cast<double>(i) * 2.0);
    zs.emplace_back(t, 5.0);
    yaws.emplace_back(t, i == 150 ? M_PI / 2.0 : 0.0);
  }
  fx.addScalarSeries("x", xs);
  fx.addScalarSeries("y", ys);
  fx.addScalarSeries("z", zs);
  fx.addScalarSeries("yaw", yaws);

  auto recipe = makeTfRecipe(
      "drone_traj", "luau", {"x", "y", "z", "yaw"},
      R"LUAU(
local inputs = ...
return {
  tf = pj.tf.new()
    :add{parent = "world", child = "drone", translation = {inputs.x, inputs.y, inputs.z}, rpy = {0, 0, inputs.yaw}}
    :finish()
}
)LUAU");
  const std::string key = recipe.key();
  auto installed = fx.manager.onDemandService().install(std::move(recipe));
  ASSERT_TRUE(installed.has_value()) << installed.error();

  ASSERT_TRUE(fx.waitTfDone(key));
  const auto st = fx.manager.onDemandService().transforms().state(key);
  ASSERT_TRUE(st.has_value());
  EXPECT_EQ(st->entries, static_cast<uint64_t>(kSamples));

  auto at0 = fx.lookup("world", "drone", kSec / 10);
  ASSERT_TRUE(at0.has_value());
  EXPECT_DOUBLE_EQ(at0->t.x, 0.0);
  EXPECT_DOUBLE_EQ(at0->t.y, 0.0);
  EXPECT_DOUBLE_EQ(at0->t.z, 5.0);

  auto at150 = fx.lookup("world", "drone", 151 * (kSec / 10));
  ASSERT_TRUE(at150.has_value());
  EXPECT_DOUBLE_EQ(at150->t.x, 150.0);
  EXPECT_DOUBLE_EQ(at150->t.y, 300.0);
  EXPECT_NEAR(at150->q.z, std::sqrt(0.5), 1e-6);
  EXPECT_NEAR(at150->q.w, std::sqrt(0.5), 1e-6);

  auto at_last = fx.lookup("world", "drone", kSamples * (kSec / 10));
  ASSERT_TRUE(at_last.has_value());
  EXPECT_DOUBLE_EQ(at_last->t.x, 299.0);
  EXPECT_DOUBLE_EQ(at_last->t.y, 598.0);
}

TEST(ScriptedTfTest, OnDemand_PythonScalarTrajectoryMaterializesIntoTransformBuffer) {
  ScriptedTfFixture fx;
  fx.addScalarSeries("x", {{1 * kSec, 10.0}, {2 * kSec, 20.0}, {3 * kSec, 30.0}});
  fx.addScalarSeries("y", {{1 * kSec, -1.0}, {2 * kSec, -2.0}, {3 * kSec, -3.0}});

  auto recipe = makeTfRecipe(
      "py_traj", "python", {"x", "y"},
      R"PY(
def evaluate(inputs, params):
    return {
        "tf": pj.tf.new()
            .add(parent="world", child="rover", translation=(inputs["x"], inputs["y"], 0.0))
            .finish()
    }
)PY");
  const std::string key = recipe.key();
  auto installed = fx.manager.onDemandService().install(std::move(recipe));
  ASSERT_TRUE(installed.has_value()) << installed.error();
  ASSERT_TRUE(fx.waitTfDone(key));

  auto mid = fx.lookup("world", "rover", 2 * kSec);
  ASSERT_TRUE(mid.has_value());
  EXPECT_DOUBLE_EQ(mid->t.x, 20.0);
  EXPECT_DOUBLE_EQ(mid->t.y, -2.0);
}

TEST(ScriptedTfTest, OnDemand_PinnedStaticTransformResolvesAtAllTimesAndRemovalCleansBuffer) {
  ScriptedTfFixture fx;
  fx.addScalarSeries("anchor", {{5 * kSec, 42.0}});

  auto recipe = makeTfRecipe(
      "static_mount", "luau", {"anchor"},
      R"LUAU(
local inputs = ...
return {
  tf = pj.tf.new()
    :add{parent = "base_link", child = "camera", translation = {inputs.anchor, 0, 1.5}, static = true}
    :finish()
}
)LUAU",
      /*pinned_t=*/5 * kSec);
  const std::string key = recipe.key();
  auto installed = fx.manager.onDemandService().install(std::move(recipe));
  ASSERT_TRUE(installed.has_value()) << installed.error();
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_EQ(fx.manager.onDemandService().topicsOf(key).size(), 1U);
  EXPECT_EQ(fx.manager.onDemandService().keyOfTopic(fx.manager.onDemandService().topicsOf(key).front()), key);
  ASSERT_TRUE(fx.lookup("base_link", "camera", 0).has_value());
  for (const pj::tf::Clock clock : {pj::tf::Clock::kHeader, pj::tf::Clock::kEntry}) {
    for (const Timestamp t : {-100 * kSec, Timestamp{0}, 5 * kSec, 999 * kSec}) {
      auto resolved = fx.lookup("base_link", "camera", t, clock);
      ASSERT_TRUE(resolved.has_value()) << "t=" << t;
      EXPECT_DOUBLE_EQ(resolved->t.x, 42.0);
      EXPECT_DOUBLE_EQ(resolved->t.z, 1.5);
    }
  }

  ASSERT_FALSE(fx.manager.onDemandService().remove(key).empty());
  EXPECT_FALSE(fx.lookup("base_link", "camera", 5 * kSec).has_value());
}

TEST(ScriptedTfTest, OnDemand_LiveAppendEditAndRemoveKeepTransformBufferConsistent) {
  ScriptedTfFixture fx;
  const TopicId x_tid = fx.addScalarSeries("x", {{1 * kSec, 1.0}, {2 * kSec, 2.0}});

  auto recipe = makeTfRecipe(
      "live_tf", "luau", {"x"},
      R"LUAU(
local inputs = ...
return { tf = pj.tf.new():add{parent = "world", child = "frame_a", translation = {inputs.x, 0, 0}}:finish() }
)LUAU");
  const std::string key = recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(recipe).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_TRUE(fx.lookup("world", "frame_a", 2 * kSec).has_value());
  EXPECT_DOUBLE_EQ(fx.lookup("world", "frame_a", 2 * kSec)->t.x, 2.0);

  // Append a live sample and trigger followLiveEdge.
  fx.appendScalar(x_tid, {{3 * kSec, 9.0}});
  fx.manager.onDemandService().followLiveEdge(fx.ds);
  const auto has_live_a = [&] {
    auto v = fx.lookup("world", "frame_a", 3 * kSec);
    return v.has_value() && v->t.x == 9.0;
  };
  test::pumpUntil(has_live_a, 5000);
  ASSERT_TRUE(has_live_a());

  // Edit in place to emit "frame_b": "frame_a" must disappear on rebuild.
  recipe.script = R"LUAU(
local inputs = ...
return { tf = pj.tf.new():add{parent = "world", child = "frame_b", translation = {0, inputs.x, 0}}:finish() }
)LUAU";
  ASSERT_TRUE(fx.manager.onDemandService().install(recipe).has_value());
  const auto has_live_b = [&] {
    auto v = fx.lookup("world", "frame_b", 3 * kSec);
    return v.has_value() && v->t.y == 9.0;
  };
  test::pumpUntil(has_live_b, 5000);
  ASSERT_TRUE(has_live_b());
  EXPECT_FALSE(fx.lookup("world", "frame_a", 2 * kSec).has_value());

  // Remove: "frame_b" must disappear cleanly.
  ASSERT_FALSE(fx.manager.onDemandService().remove(key).empty());
  EXPECT_FALSE(fx.lookup("world", "frame_b", 3 * kSec).has_value());
}

TEST(ScriptedTfTest, PythonAndDerivedObjectsSaveRestoreRoundTrip) {
  ScriptedTfFixture fx;
  fx.addScalarSeries("x", {{1 * kSec, 1.0}, {2 * kSec, 4.0}, {3 * kSec, 9.0}});

  // Python dynamic trajectory + Luau pinned static mount.
  auto py_od = makeTfRecipe(
      "py_tf", "python", {"x"},
      R"PY(
def evaluate(inputs, params):
    return {
        "tf": pj.tf.new()
            .add(parent="world", child="py_body", translation=(inputs["x"], 0.0, 2.0))
            .finish()
    }
)PY");
  const std::string py_key = py_od.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(py_od)).has_value());
  ASSERT_TRUE(fx.waitTfDone(py_key));

  auto static_od = makeTfRecipe(
      "static_mount", "luau", {"x"},
      R"LUAU(
local inputs = ...
return { tf = pj.tf.new():add{parent = "py_body", child = "sensor", translation = {0, inputs.x, 0}, static = true}:finish() }
)LUAU",
      /*pinned_t=*/1 * kSec);
  const std::string static_key = static_od.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(static_od)).has_value());
  ASSERT_TRUE(fx.waitTfDone(static_key));

  ASSERT_TRUE(fx.lookup("world", "py_body", 3 * kSec).has_value());
  EXPECT_DOUBLE_EQ(fx.lookup("world", "py_body", 3 * kSec)->t.x, 9.0);
  ASSERT_TRUE(fx.lookup("world", "sensor", 3 * kSec).has_value());
  EXPECT_DOUBLE_EQ(fx.lookup("world", "sensor", 3 * kSec)->t.y, 1.0);

  // Save layout block, clear all derived recipes, verify TF frames are gone, then restore.
  QDomDocument doc;
  QDomElement root = doc.createElement("root");
  doc.appendChild(root);
  DerivedObjects derived(fx.manager, fx.session.catalogModel());
  root.appendChild(derived.save(doc, SnapshotScope::kFull));

  (void)fx.manager.onDemandService().clearExcept(RestoreIntent::kReplace, {});
  (void)fx.manager.onDemandService().sweepUnclaimed();
  EXPECT_FALSE(fx.lookup("world", "py_body", 3 * kSec).has_value());
  EXPECT_FALSE(fx.lookup("world", "sensor", 3 * kSec).has_value());

  DerivedSnapshot snapshot = derived.parse(root, RestoreIntent::kReplace);
  const auto restored = derived.restore(std::move(snapshot));
  EXPECT_TRUE(restored.diagnostics.empty());
  ASSERT_TRUE(fx.waitTfDone(py_key));
  ASSERT_TRUE(fx.waitTfDone(static_key));

  auto py_after = fx.lookup("world", "py_body", 3 * kSec);
  ASSERT_TRUE(py_after.has_value());
  EXPECT_DOUBLE_EQ(py_after->t.x, 9.0);
  EXPECT_DOUBLE_EQ(py_after->t.z, 2.0);

  auto sensor_after = fx.lookup("world", "sensor", 3 * kSec);
  ASSERT_TRUE(sensor_after.has_value());
  EXPECT_DOUBLE_EQ(sensor_after->t.y, 1.0);
}

TEST(ScriptedTfTest, PinnedStaticTfLifecycleHasNoGhostFramesOrReparentConflicts) {
  ScriptedTfFixture fx;
  const TopicId anchor_tid = fx.addScalarSeries("anchor", {{5 * kSec, 10.0}});

  // 1. Install pinned static mount: base_a -> sensor (x=10) and base_a -> ghost.
  auto recipe_v1 = makeTfRecipe(
      "mount", "luau", {"anchor"},
      R"LUAU(
local inputs = ...
return {
  tf = pj.tf.new()
    :add{parent = "base_a", child = "sensor", translation = {inputs.anchor, 0, 0}, static = true}
    :add{parent = "base_a", child = "ghost", translation = {1, 2, 3}, static = true}
    :finish()
}
)LUAU",
      /*pinned_t=*/5 * kSec);
  const std::string key = recipe_v1.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(recipe_v1).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_TRUE(fx.lookup("base_a", "sensor", 0).has_value());
  EXPECT_DOUBLE_EQ(fx.lookup("base_a", "sensor", 0)->t.x, 10.0);
  ASSERT_TRUE(fx.lookup("base_a", "ghost", 0).has_value());

  // 2. Restore / undo-redo replace: clearExcept -> install(reparented sensor under base_b, no ghost) -> sweepUnclaimed.
  auto recipe_v2 = makeTfRecipe(
      "mount", "luau", {"anchor"},
      R"LUAU(
local inputs = ...
return {
  tf = pj.tf.new()
    :add{parent = "base_b", child = "sensor", translation = {inputs.anchor, 5, 0}, static = true}
    :finish()
}
)LUAU",
      /*pinned_t=*/5 * kSec);
  ASSERT_TRUE(fx.manager.onDemandService().clearExcept(RestoreIntent::kReplace, {}));
  ASSERT_TRUE(fx.manager.onDemandService().install(recipe_v2).has_value());
  (void)fx.manager.onDemandService().sweepUnclaimed();
  ASSERT_TRUE(fx.waitTfDone(key));

  EXPECT_FALSE(fx.lookup("base_a", "ghost", 0).has_value());
  EXPECT_FALSE(fx.lookup("base_a", "sensor", 0).has_value());
  auto reparented = fx.lookup("base_b", "sensor", 0);
  ASSERT_TRUE(reparented.has_value()) << "reparenting sensor after restore replace must not hit kReparentConflict";
  EXPECT_DOUBLE_EQ(reparented->t.x, 10.0);
  EXPECT_DOUBLE_EQ(reparented->t.y, 5.0);

  // 3. rerun({key}) picks up a newly appended sample at 5s.
  fx.appendScalar(anchor_tid, {{5 * kSec, 99.0}});
  fx.manager.onDemandService().rerun({key});
  ASSERT_TRUE(fx.waitTfDone(key));
  auto rerun_tf = fx.lookup("base_b", "sensor", 0);
  ASSERT_TRUE(rerun_tf.has_value());
  EXPECT_DOUBLE_EQ(rerun_tf->t.x, 99.0);

  // 4. suspend clears TransformBuffer; resume re-materializes cleanly.
  fx.manager.onDemandService().suspend(fx.ds);
  EXPECT_FALSE(fx.lookup("base_b", "sensor", 0).has_value());
  fx.manager.onDemandService().resume(fx.ds);
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_TRUE(fx.lookup("base_b", "sensor", 0).has_value());
  EXPECT_DOUBLE_EQ(fx.lookup("base_b", "sensor", 0)->t.x, 99.0);
}

TEST(ScriptedTfTest, LiveEndWhileChunkInFlightStillMaterializesHeldTail) {
  test::FakeRun fake;
  fake.real = true;
  fake.gated = true;
  test::ScopedRun scoped_run(fake);
  ScriptedTfFixture fx(&fake);
  // `fast` has [1s, 2s, 3s]; `slow` has [1s, 2s], so live_edge is 2s until endLive.
  fx.addScalarSeries("fast", {{1 * kSec, 1.0}, {2 * kSec, 2.0}, {3 * kSec, 3.0}});
  fx.addScalarSeries("slow", {{1 * kSec, 10.0}, {2 * kSec, 20.0}});

  // Enter live mode BEFORE installing so Chunk 1 is capped at live_edge = 2s.
  fx.manager.onDemandService().transforms().appendLive(fx.ds);

  auto recipe = makeTfRecipe(
      "live_tail", "luau", {"fast", "slow"},
      R"LUAU(
local inputs = ...
return { tf = pj.tf.new():add{parent = "world", child = "tail_body", translation = {inputs.fast, inputs.slow, 0}}:finish() }
)LUAU");
  const std::string key = recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());

  // Pump until Chunk 1 (1s..2s) is actually executing on the worker thread.
  test::pumpUntil([&] { return fake.started() >= 1; }, 5000);
  ASSERT_GE(fake.started(), 1);

  // While Chunk 1 is in flight, end the live stream (exposing the 3s tail).
  fx.manager.onDemandService().transforms().endLive(fx.ds);

  // Release Chunk 1 and wait for completion: the 3s tail must be materialized.
  fake.allow(1 << 20);

  ASSERT_TRUE(fx.waitTfDone(key));
  auto at3 = fx.lookup("world", "tail_body", 3 * kSec);
  ASSERT_TRUE(at3.has_value()) << "post-live_edge tail at 3s must not be dropped when endLive fires mid-chunk";
  EXPECT_DOUBLE_EQ(at3->t.x, 3.0);
  EXPECT_DOUBLE_EQ(at3->t.y, 20.0);
}

TEST(ScriptedTfTest, SharedMaterializeQueueCapsConcurrentSeriesAndTfChunksToOne) {
  // The gate holds the SeriesRunner's run; the wrapper counts the runs in flight (a FakeRun cannot) and the TF ones.
  test::FakeRun fake;
  fake.real = true;
  fake.gated = true;
  const NodeScheduler::RunFunction gated_run = fake.function();
  std::atomic<int> in_flight{0};
  std::atomic<int> peak_in_flight{0};
  std::atomic<int> tf_runs{0};
  test::ScopedRun scoped_run([&](const scripting::CompiledOnDemandScript& compiled,
                                 Span<const scripting::NamedValue> inputs, std::string_view params_json,
                                 Span<const scripting::OutputSpec> outputs, const scripting::RunOptions& options) {
    const int cur = in_flight.fetch_add(1) + 1;
    int prev = peak_in_flight.load();
    while (cur > prev && !peak_in_flight.compare_exchange_weak(prev, cur)) {}
    if (!outputs.empty() && outputs[0].object_type == sdk::BuiltinObjectType::kFrameTransforms) {
      tf_runs.fetch_add(1);
    }
    auto result = gated_run(compiled, inputs, params_json, outputs, options);
    in_flight.fetch_sub(1);
    return result;
  });

  ScriptedTfFixture fx(&fake);

  // Register an object topic for a SeriesRunner recipe + scalar series for a TfRunner recipe.
  auto cloud_topic = fx.manager.objectStore().findOrRegisterTopic(
      {fx.ds, "/cloud",
       sdk::ObjectTopicMetadataBuilder().builtinObjectType(sdk::BuiltinObjectType::kPointCloud).build().value()});
  ASSERT_TRUE(cloud_topic.has_value());
  std::vector<std::pair<Timestamp, double>> xs;
  for (int i = 1; i <= 10; ++i) {
    const Timestamp t = i * kSec;
    xs.emplace_back(t, static_cast<double>(i));
    sdk::PointCloud cloud;
    cloud.frame_id = "world";
    cloud.timestamp_ns = t;
    auto bytes = serializeBuiltinObject(sdk::BuiltinObject{cloud});
    ASSERT_TRUE(bytes.has_value());
    ASSERT_TRUE(fx.manager.objectStore().pushOwned(*cloud_topic, t, std::move(*bytes)).has_value());
  }
  fx.addScalarSeries("x", xs);

  RecipeGraph::Recipe series_recipe;
  series_recipe.owner_plugin = "test";
  series_recipe.user_id = "cloud_count";
  series_recipe.language = "luau";
  series_recipe.inputs = {"/cloud"};
  series_recipe.outputs = {{"n", scripting::OutputType::kNumber, sdk::BuiltinObjectType::kNone}};
  series_recipe.script = "local inputs = ...\nreturn { n = inputs['/cloud']:count() }";
  const std::string series_key = series_recipe.key();

  auto tf_recipe = makeTfRecipe(
      "tf_traj", "luau", {"x"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'bot', translation = {inputs.x, 0, 0}}:finish() }");
  const std::string tf_key = tf_recipe.key();

  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(series_recipe)).has_value());
  fx.manager.onDemandService().series().request(series_key);

  test::pumpUntil([&] { return fake.started() >= 1; }, 5000);
  ASSERT_GE(fake.started(), 1);

  // Install the TF recipe while SeriesRunner holds the single MaterializeQueue slot.
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(tf_recipe)).has_value());
  test::pumpUntil([] { return false; }, 30);
  EXPECT_EQ(fx.manager.onDemandService().materializeQueue().activeChunks(), MaterializeQueue::kMaxRunningChunks);
  EXPECT_EQ(tf_runs.load(), 0) << "TfRunner must wait in MaterializeQueue while SeriesRunner holds the slot";

  fake.allow(1 << 20);

  const auto both_done = [&] {
    const auto s = fx.manager.onDemandService().series().state(series_key);
    const auto t = fx.manager.onDemandService().transforms().state(tf_key);
    return s && s->complete && t && t->complete;
  };
  test::pumpUntil(both_done, 5000);
  ASSERT_TRUE(both_done());
  EXPECT_EQ(peak_in_flight.load(), 1) << "SeriesRunner and TfRunner must share a single kMaxRunningChunks = 1 slot";
  EXPECT_GT(tf_runs.load(), 0);
  EXPECT_TRUE(fx.lookup("world", "bot", 10 * kSec).has_value());
}

TEST(ScriptedTfTest, RefillGuardDoesNotDestroyReplacingLoadStagingBuffer) {
  ScriptedTfFixture fx;
  fx.manager.transformService()->activateIngestTap();
  fx.addScalarSeries("x", {{1 * kSec, 4.0}});

  auto recipe = makeTfRecipe(
      "drone", "luau", {"x"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'drone', translation = {inputs.x, 0, 0}}:finish() }");
  const std::string key = recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_TRUE(fx.lookup("world", "drone", 1 * kSec).has_value());

  // Start a replacing load (same order as FileLoader: beginReplacingLoad -> beginRefill).
  fx.manager.transformService()->beginReplacingLoad(fx.ds);
  {
    RefillGuard refill = fx.manager.beginRefill(fx.ds);

    // A tapped TF message from the replacing load must go into staging, NOT into active.
    sdk::FrameTransforms staged_tf;
    sdk::FrameTransform edge;
    edge.timestamp_ns = 1 * kSec;
    edge.parent_frame_id = "world";
    edge.child_frame_id = "reloaded_only";
    edge.translation = {99.0, 0.0, 0.0};
    edge.rotation = {0.0, 0.0, 0.0, 1.0};
    staged_tf.transforms.push_back(edge);
    auto payload = serializeBuiltinObject(sdk::BuiltinObject{staged_tf});
    ASSERT_TRUE(payload.has_value());
    auto raw_topic = fx.manager.objectStore().findOrRegisterTopic(
        {fx.ds, "/tf",
         sdk::ObjectTopicMetadataBuilder()
             .builtinObjectType(sdk::BuiltinObjectType::kFrameTransforms)
             .build()
             .value()});
    ASSERT_TRUE(raw_topic.has_value());
    ASSERT_TRUE(fx.manager.ingestTaps().invoke(
        sdk::BuiltinObjectType::kFrameTransforms, *raw_topic, fx.ds, 1 * kSec, sdk::makePayloadView(*payload)));

    EXPECT_FALSE(fx.lookup("world", "reloaded_only", 1 * kSec).has_value())
        << "tapped TF during replacing load must stage without mutating active";
    EXPECT_TRUE(fx.lookup("world", "drone", 1 * kSec).has_value())
        << "prior active TF must survive until commitReplacingLoad";

    fx.manager.transformService()->abortReplacingLoad(fx.ds);
    // Let RefillGuard roll back on scope exit.
  }

  EXPECT_FALSE(fx.lookup("world", "reloaded_only", 1 * kSec).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_TRUE(fx.lookup("world", "drone", 1 * kSec).has_value());
  EXPECT_DOUBLE_EQ(fx.lookup("world", "drone", 1 * kSec)->t.x, 4.0);
}

TEST(ScriptedTfTest, DatasetMergePreservesScriptedTfOnAnchor) {
  ScriptedTfFixture fx;
  auto dom = fx.manager.dataEngine().createTimeDomain("dom2");
  ASSERT_TRUE(dom.has_value());
  const DatasetId src = fx.manager.dataEngine()
                            .createDataset(DatasetDescriptor{.source_name = "src.mcap", .time_domain_id = *dom})
                            .value();
  {
    DataWriter writer = fx.manager.dataEngine().createWriter();
    auto hx = writer.registerScalarSeries(src, "src_x", NumericType::kFloat64);
    ASSERT_TRUE(hx.has_value());
    writer.appendScalar(*hx, 1 * kSec, 7.0);
    writer.appendScalar(*hx, 2 * kSec, 14.0);
    fx.manager.dataEngine().commitChunks(writer.flushAll());
    fx.session.catalogModel().rebuildFromDatastore();
  }

  auto recipe = makeTfRecipe(
      "merged_tf", "luau", {"src_x"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'merged_bot', "
      "translation = {inputs.src_x, 0, 0}}:finish() }");
  const std::string key = recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));

  const auto merged = fx.manager.mergeDatasets(fx.ds, {{src, /*raw_shift_ns=*/0}});
  ASSERT_TRUE(merged.has_value());

  test::pumpUntil(
      [&] {
        const auto topics = fx.manager.onDemandService().topicsOf(key);
        const auto st = fx.manager.onDemandService().transforms().state(key);
        return !topics.empty() && st && st->complete && fx.lookup("world", "merged_bot", 2 * kSec).has_value();
      },
      5000);

  const auto topics = fx.manager.onDemandService().topicsOf(key);
  ASSERT_EQ(topics.size(), 1U);
  EXPECT_FALSE(fx.manager.objectStore().descriptor(topics.front()).topic_name.empty())
      << "reparented TF topic must remain registered in ObjectStore after merge";
  const auto pose = fx.lookup("world", "merged_bot", 2 * kSec);
  ASSERT_TRUE(pose.has_value());
  EXPECT_DOUBLE_EQ(pose->t.x, 14.0);
}

TEST(ScriptedTfTest, RetypeOutputBetweenFrameTransformsAndPointCloudSucceeds) {
  ScriptedTfFixture fx;
  fx.addScalarSeries("x", {{1 * kSec, 3.0}});

  // 1. Start with a non-TF object output (`out:kPointCloud`).
  RecipeGraph::Recipe as_cloud;
  as_cloud.owner_plugin = "test";
  as_cloud.user_id = "morph";
  as_cloud.language = "luau";
  as_cloud.inputs = {"x"};
  as_cloud.outputs = {{"out", scripting::OutputType::kObject, sdk::BuiltinObjectType::kPointCloud}};
  as_cloud.script =
      "local inputs = ...\nreturn { out = pj.cloud.new({ preset = 'xyz', frame_id = 'world' }):finish() }";
  const std::string key = as_cloud.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(as_cloud).has_value());

  // 2. Retype `out` from kPointCloud -> kFrameTransforms.
  RecipeGraph::Recipe as_tf = as_cloud;
  as_tf.outputs = {{"out", scripting::OutputType::kObject, sdk::BuiltinObjectType::kFrameTransforms}};
  as_tf.script =
      "local inputs = ...\n"
      "return { out = pj.tf.new():add{parent = 'world', child = 'morphed', translation = {inputs.x, 0, 0}}:finish() }";
  auto to_tf = fx.manager.onDemandService().install(as_tf);
  ASSERT_TRUE(to_tf.has_value()) << to_tf.error();
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_TRUE(fx.lookup("world", "morphed", 1 * kSec).has_value());

  // 3. Retype `out` back from kFrameTransforms -> kPointCloud.
  auto to_cloud = fx.manager.onDemandService().install(as_cloud);
  ASSERT_TRUE(to_cloud.has_value()) << to_cloud.error();
  EXPECT_FALSE(fx.lookup("world", "morphed", 1 * kSec).has_value());
  EXPECT_FALSE(fx.manager.onDemandService().transforms().has(key));
  EXPECT_EQ(fx.manager.onDemandService().topicsOf(key).size(), 1U);

  // 4. Retype across restore (clearExcept -> install -> sweepUnclaimed).
  ASSERT_TRUE(fx.manager.onDemandService().clearExcept(RestoreIntent::kReplace, {}));
  auto restored_tf = fx.manager.onDemandService().install(as_tf);
  ASSERT_TRUE(restored_tf.has_value()) << restored_tf.error();
  (void)fx.manager.onDemandService().sweepUnclaimed();
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_TRUE(fx.lookup("world", "morphed", 1 * kSec).has_value());
}

TEST(ScriptedTfTest, ThrottledTfChunkFollowedByNoopSubmitStillPublishes) {
  test::FakeRun fake;
  fake.real = true;
  fake.gated = true;
  test::ScopedRun scoped_run(fake);
  ScriptedTfFixture fx(&fake);

  const TopicId x_tid = fx.addScalarSeries("x", {{1 * kSec, 1.0}});
  fx.manager.onDemandService().transforms().appendLive(fx.ds);

  auto recipe = makeTfRecipe(
      "throttled", "luau", {"x"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'throttled_bot', translation = {inputs.x, 0, "
      "0}}:finish() }");
  const std::string key = recipe.key();
  fake.allow(1);  // the first run goes through; the second is held
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_TRUE(fx.lookup("world", "throttled_bot", 1 * kSec).has_value());

  // Append sample 2s immediately (within kPublishInterval = 200ms) and block Chunk 1 in flight.
  fx.appendScalar(x_tid, {{2 * kSec, 22.0}});
  fx.manager.onDemandService().transforms().appendLive(fx.ds);

  test::pumpUntil([&] { return fake.started() >= 2; }, 5000);
  ASSERT_GE(fake.started(), 2);

  // Fire endLive while Chunk 1 is in flight with NO extra sample beyond 2s: collect() sees dirty==true (rerun_needed)
  // and throttles publish, then the follow-up submit() finds no new instants.
  fx.manager.onDemandService().transforms().endLive(fx.ds);

  fake.allow(1 << 20);

  ASSERT_TRUE(fx.waitTfDone(key));
  const auto at2 = fx.lookup("world", "throttled_bot", 2 * kSec);
  ASSERT_TRUE(at2.has_value());
  EXPECT_DOUBLE_EQ(at2->t.x, 22.0) << "throttled writes must still publish when follow-up submit finds no new instants";
}

TEST(ScriptedTfTest, DuplicateScalarTimestampsDoNotSkipPastChunkLimit) {
  ScriptedTfFixture fx;
  std::vector<std::pair<Timestamp, double>> xs;
  xs.reserve(257);
  xs.emplace_back(1 * kSec, 1.0);
  xs.emplace_back(1 * kSec, 1.5);  // duplicate timestamp within the first 256 rows
  for (int i = 2; i <= 256; ++i) {
    xs.emplace_back(static_cast<Timestamp>(i) * kSec, static_cast<double>(i));
  }
  fx.addScalarSeries("x", xs);
  fx.addScalarSeries("y", {{1 * kSec, 10.0}, {500 * kSec, 50.0}});

  auto recipe = makeTfRecipe(
      "dup_ts", "luau", {"x", "y"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'dup_bot', "
      "translation = {inputs.x, inputs.y, 0}}:finish() }");
  const std::string key = recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));

  const auto at256 = fx.lookup("world", "dup_bot", 256 * kSec);
  ASSERT_TRUE(at256.has_value());
  EXPECT_DOUBLE_EQ(at256->t.x, 256.0) << "duplicate timestamp must not cause watermark to skip past sample 256";
}

TEST(ScriptedTfTest, RestartedTfCollectSurvivesReentrantRemoveInTransformsReady) {
  ScriptedTfFixture fx;
  auto cloud_topic = fx.manager.objectStore().findOrRegisterTopic(
      {fx.ds, "/cloud",
       sdk::ObjectTopicMetadataBuilder().builtinObjectType(sdk::BuiltinObjectType::kPointCloud).build().value()});
  ASSERT_TRUE(cloud_topic.has_value());
  const auto push_cloud = [&](Timestamp t) {
    sdk::PointCloud cloud;
    cloud.frame_id = "world";
    cloud.timestamp_ns = t;
    auto bytes = serializeBuiltinObject(sdk::BuiltinObject{cloud});
    ASSERT_TRUE(bytes.has_value());
    ASSERT_TRUE(fx.manager.objectStore().pushOwned(*cloud_topic, t, std::move(*bytes)).has_value());
  };
  push_cloud(2 * kSec);
  fx.session.catalogModel().rebuildFromDatastore();

  auto recipe = makeTfRecipe(
      "reentrant", "luau", {"/cloud"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'reentrant_bot', translation = {1, 0, 0}}:finish() }");
  const std::string key = recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));

  // Connect a reentrant removal on the next transforms-ready signal (triggered by an out-of-order restart).
  bool removed_in_slot = false;
  QObject::connect(
      fx.manager.transformService(), &TransformService::datasetTransformsReady, fx.manager.transformService(),
      [&](DatasetId) {
        if (!removed_in_slot) {
          removed_in_slot = true;
          (void)fx.manager.onDemandService().remove(key);
        }
      });

  // Push an out-of-order entry (1s < 2s) and notify live to force a restarted chunk.
  push_cloud(1 * kSec);
  fx.manager.onDemandService().transforms().appendLive(fx.ds);

  test::pumpUntil([&] { return removed_in_slot; }, 5000);
  ASSERT_TRUE(removed_in_slot);
  EXPECT_FALSE(fx.manager.onDemandService().transforms().has(key));
}

TEST(ScriptedTfTest, ScalarTransformBatchIsolatesPerInstantException) {
  test::ScopedRun scoped_run([](const scripting::CompiledOnDemandScript& compiled,
                                Span<const scripting::NamedValue> inputs, std::string_view params_json,
                                Span<const scripting::OutputSpec> outputs, const scripting::RunOptions& options) {
    if (options.result_stamp == 2 * kSec) {
      throw std::runtime_error("synthetic worker failure at 2s");
    }
    return scripting::runOnDemand(compiled, inputs, params_json, outputs, options);
  });

  ScriptedTfFixture fx;
  fx.addScalarSeries("x", {{1 * kSec, 1.0}, {2 * kSec, 2.0}, {3 * kSec, 3.0}});

  auto recipe = makeTfRecipe(
      "exc_iso", "luau", {"x"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'iso_bot', translation = {inputs.x, 0, 0}}:finish() }");
  const std::string key = recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));

  const auto at1 = fx.lookup("world", "iso_bot", 1 * kSec);
  const auto at3 = fx.lookup("world", "iso_bot", 3 * kSec);
  ASSERT_TRUE(at1.has_value());
  ASSERT_TRUE(at3.has_value());
  EXPECT_DOUBLE_EQ(at1->t.x, 1.0);
  EXPECT_DOUBLE_EQ(at3->t.x, 3.0);
}

TEST(ScriptedTfTest, UpstreamFrameTransformsBindingIsRejected) {
  ScriptedTfFixture fx;
  fx.addScalarSeries("x", {{1 * kSec, 1.0}});

  auto producer = makeTfRecipe(
      "tf_src", "luau", {"x"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'bot', translation = {inputs.x, 0, 0}}:finish() }");
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(producer)).has_value());

  RecipeGraph::Recipe consumer;
  consumer.owner_plugin = "test";
  consumer.user_id = "tf_consumer";
  consumer.language = "luau";
  consumer.inputs = {"test/tf_src/tf"};
  consumer.outputs = {{"n", scripting::OutputType::kNumber, sdk::BuiltinObjectType::kNone}};
  consumer.script = "return { n = 1 }";
  auto res = fx.manager.onDemandService().install(std::move(consumer));
  ASSERT_FALSE(res.has_value());
  EXPECT_NE(res.error().find("pj.tf.lookup"), std::string::npos) << res.error();
}

TEST(ScriptedTfTest, DownstreamTfNodeReplaysWhenPinnedFindingPublishes) {
  ScriptedTfFixture fx;
  fx.addScalarSeries("anchor", {{5 * kSec, 7.0}});

  // Pinned finding producing a kPointCloud with `anchor` points.
  RecipeGraph::Recipe finding;
  finding.owner_plugin = "test";
  finding.user_id = "cloud_finding";
  finding.language = "luau";
  finding.inputs = {"anchor"};
  finding.outputs = {{"cloud", scripting::OutputType::kObject, sdk::BuiltinObjectType::kPointCloud}};
  finding.pinned_t = 5 * kSec;
  finding.script = R"LUAU(
local inputs = ...
local b = pj.cloud.new({ preset = "xyz", frame_id = "world" })
for i = 1, math.floor(inputs.anchor) do
  b:add(i, 0, 0)
end
return { cloud = b:finish() }
)LUAU";
  const std::string finding_key = finding.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(finding)).has_value());

  // Downstream TF node reading the pinned finding's cloud output.
  auto tf_recipe = makeTfRecipe(
      "from_finding", "luau", {"test/cloud_finding/cloud", "anchor"},
      "local inputs = ...\n"
      "local n = inputs['test/cloud_finding/cloud']:count()\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'finding_bot', translation = {n, 0, 0}}:finish() }");
  const std::string tf_key = tf_recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(tf_recipe)).has_value());

  // Trigger the pinned finding to publish asynchronously AFTER tf_recipe was installed.
  fx.manager.onDemandService().requestAt(finding_key, 5 * kSec);

  test::pumpUntil(
      [&] {
        const auto st = fx.manager.onDemandService().state(finding_key);
        return st.has_value() && st->status == NodeScheduler::NodeState::Status::kReady;
      },
      5000);
  const auto finding_st = fx.manager.onDemandService().state(finding_key);
  ASSERT_TRUE(finding_st.has_value());
  ASSERT_EQ(finding_st->status, NodeScheduler::NodeState::Status::kReady) << finding_st->detail;

  test::pumpUntil(
      [&] {
        const auto pose = fx.lookup("world", "finding_bot", 5 * kSec);
        return pose.has_value() && pose->t.x == 7.0;
      },
      5000);
  const auto pose = fx.lookup("world", "finding_bot", 5 * kSec);
  ASSERT_TRUE(pose.has_value()) << "downstream TF node must replay once upstream pinned finding publishes";
  EXPECT_DOUBLE_EQ(pose->t.x, 7.0);
}

// `wait_for until=derived_settled` and the load's progress read derivedSettled: a TF still materializing is not done.
TEST(ScriptedTfTest, DerivedSettledWaitsForTheTfToMaterialize) {
  test::FakeRun fake;
  fake.real = true;
  fake.gated = true;
  test::ScopedRun scoped_run(fake);
  ScriptedTfFixture fx(&fake);
  std::vector<bool> emitted;
  QObject receiver;
  QObject::connect(&fx.manager, &SessionManager::derivedSettledChanged, &receiver, [&](bool settled) {
    emitted.push_back(settled);
  });
  fx.addScalarSeries("x", {{1 * kSec, 1.0}, {2 * kSec, 2.0}});

  auto recipe = makeTfRecipe(
      "settled", "luau", {"x"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'bot', translation = {inputs.x, 0, 0}}:finish() }");
  const std::string key = recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  test::pumpUntil([&] { return fake.started() >= 1; }, 5000);
  ASSERT_GE(fake.started(), 1);
  EXPECT_FALSE(fx.manager.derivedSettled()) << "a TF chunk is running";

  fake.allow(1 << 20);
  ASSERT_TRUE(fx.waitTfDone(key));
  test::pumpUntil([&] { return !emitted.empty() && emitted.back(); }, 5000);
  EXPECT_TRUE(fx.manager.derivedSettled());
  ASSERT_FALSE(emitted.empty());
  EXPECT_TRUE(emitted.back()) << "nothing announced that the TF finished";
  EXPECT_FALSE(emitted.front()) << "nothing announced that the TF started";
}

// A rerun of several TF nodes over one dataset rebuilds its TF once, not once per node.
TEST(ScriptedTfTest, RerunOfSeveralTfNodesRebuildsTheDatasetOnce) {
  ScriptedTfFixture fx;
  fx.addScalarSeries("x", {{1 * kSec, 1.0}});
  std::vector<std::string> keys;
  for (const char* child : {"a", "b", "c"}) {
    auto recipe = makeTfRecipe(
        std::string("node_") + child, "luau", {"x"},
        std::string("local inputs = ...\nreturn { tf = pj.tf.new():add{parent = 'world', child = '") + child +
            "', translation = {inputs.x, 0, 0}}:finish() }");
    keys.push_back(recipe.key());
    ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  }
  for (const std::string& key : keys) {
    ASSERT_TRUE(fx.waitTfDone(key));
  }
  int ready = 0;
  QObject receiver;
  QObject::connect(
      fx.manager.transformService(), &TransformService::datasetTransformsReady, &receiver, [&](DatasetId) { ++ready; });

  fx.manager.onDemandService().rerun(keys);

  EXPECT_EQ(ready, 1) << "one rebuild per rerun node";
}

// A TF node removed while its dataset refills leaves the tree once the refill closes.
TEST(ScriptedTfTest, ATfRemovedDuringARefillLeavesTheTreeWhenItCloses) {
  ScriptedTfFixture fx;
  fx.addScalarSeries("x", {{1 * kSec, 4.0}});
  auto recipe = makeTfRecipe(
      "drone", "luau", {"x"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'world', child = 'drone', translation = {inputs.x, 0, 0}}:finish() }");
  const std::string key = recipe.key();
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  ASSERT_TRUE(fx.waitTfDone(key));
  ASSERT_TRUE(fx.lookup("world", "drone", 1 * kSec).has_value());

  {
    RefillGuard refill = fx.manager.beginRefill(fx.ds);
    ASSERT_FALSE(fx.manager.onDemandService().remove(key).empty());
  }
  test::pumpUntil([] { return false; }, 200);

  EXPECT_FALSE(fx.lookup("world", "drone", 1 * kSec).has_value());
}

// A pinned TF on a live stream whose inputs have not reached the pin waits for them, so it holds the inputs at the pin
// rather than the samples that came first.
TEST(ScriptedTfTest, APinnedTfOnALiveStreamEvaluatesOnceItsInputsReachThePin) {
  ScriptedTfFixture fx;
  const TopicId anchor = fx.addScalarSeries("anchor", {{1 * kSec, 1.0}});
  fx.manager.onDemandService().transforms().appendLive(fx.ds);

  auto recipe = makeTfRecipe(
      "live_mount", "luau", {"anchor"},
      "local inputs = ...\n"
      "return { tf = pj.tf.new():add{parent = 'base_link', child = 'camera', translation = {inputs.anchor, 0, 0}, "
      "static = true}:finish() }",
      /*pinned_t=*/5 * kSec);
  ASSERT_TRUE(fx.manager.onDemandService().install(std::move(recipe)).has_value());
  test::pumpUntil([] { return false; }, 100);

  fx.appendScalar(anchor, {{5 * kSec, 42.0}});
  fx.manager.onDemandService().transforms().appendLive(fx.ds);
  const auto at_pin = [&] {
    const auto camera = fx.lookup("base_link", "camera", 5 * kSec);
    return camera.has_value() && camera->t.x == 42.0;
  };
  test::pumpUntil(at_pin, 5000);
  EXPECT_TRUE(at_pin()) << "the mount must hold the input at the pin, not the first sample";
}

}  // namespace
}  // namespace PJ
