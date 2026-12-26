// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// Scene3DDockWidget streaming and live-edge behaviour:
//
//  - A TF-only dock (a FrameTransforms topic consumed as config, zero render layers) must survive revalidateObjects(),
//    so MainWindow::syncWidgetsToCatalog does not wipe it to a placeholder on every catalog change, and report
//    "empty" only once its config topic is evicted from the store.
//  - The dock's TF buffer / dataset binding is not one-shot: after the bound dataset's last tracked topic is removed,
//    the binding resets so a topic from a second dataset can rebind to the right TF tree.
//
// The dock is exercised through its public IObjectViewer surface against a real SessionManager/ObjectStore +
// TransformService. The view is created lazily (a queued singleShot in the base ctor) and never shown, so no GPU is
// required: addTopic of a config topic and revalidateObjects touch the view only behind a `view_ != nullptr` guard.

#include <gtest/gtest.h>

#include <QApplication>
#include <QList>
#include <QObject>
#include <QString>
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <string_view>
#include <vector>

#include "mock_parser_support.h"  // pumpUntil
#include "pj_base/builtin/builtin_object.hpp"
#include "pj_base/builtin/frame_transforms.hpp"
#include "pj_base/builtin/point_cloud.hpp"
#include "pj_base/builtin/poses_in_frame.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/TransformService.h"
#include "pj_scene3d_widgets/Scene3DDockWidget.h"
#include "pj_scene3d_widgets/layers/pointcloud_layer.h"
#include "pj_scene3d_widgets/layers/poses_in_frame_layer.h"
#include "pj_scene3d_widgets/scene_view_widget.h"
#include "pj_tf/tf_buffer.h"
#include "pj_tf/transform.h"
using namespace Qt::StringLiterals;

namespace {

// Pushes one owned payload so the descriptor is non-empty (topic_name set) and entryCount() > 0.
PJ::ObjectTopicId registerTfTopic(PJ::ObjectStore& store, PJ::DatasetId dataset_id, const std::string& name) {
  PJ::ObjectTopicDescriptor desc;
  desc.dataset_id = dataset_id;
  desc.topic_name = name;
  const auto topic_id = store.registerTopic(desc);
  EXPECT_TRUE(topic_id.has_value());
  EXPECT_TRUE(store.pushOwned(*topic_id, 100, std::vector<uint8_t>{0x00}).has_value());
  return *topic_id;
}

using pj::scene3d::test::CountingObjectParser;
using pj::scene3d::test::makeBoundHandle;

constexpr std::string_view kCloudSchema = "mock/point_cloud";
std::atomic<int> g_cloud_parser_calls{0};

PJ::Expected<PJ::sdk::ObjectRecord> emitTinyCloud(PJ::Timestamp ts, PJ::sdk::PayloadView /*payload*/) {
  static const float k_point[3] = {1.0f, 2.0f, 3.0f};
  PJ::sdk::PointCloud cloud;
  cloud.timestamp_ns = ts;
  cloud.frame_id = "lidar";
  cloud.width = 1;
  cloud.height = 1;
  cloud.point_step = 12;
  cloud.row_step = 12;
  cloud.fields = {
      PJ::sdk::PointField{"x", 0, PJ::sdk::PointField::Datatype::kFloat32, 1},
      PJ::sdk::PointField{"y", 4, PJ::sdk::PointField::Datatype::kFloat32, 1},
      PJ::sdk::PointField{"z", 8, PJ::sdk::PointField::Datatype::kFloat32, 1}};
  cloud.data = PJ::Span<const uint8_t>(reinterpret_cast<const uint8_t*>(k_point), sizeof(k_point));
  return PJ::sdk::ObjectRecord{.ts = ts, .object = cloud};
}

constexpr std::string_view kTfSchema = "mock/frame_transforms";

// One map -> <child> edge at the entry's stamp; the payload's first byte picks the child.
PJ::Expected<PJ::sdk::ObjectRecord> emitTfEdge(PJ::Timestamp ts, PJ::sdk::PayloadView payload) {
  static constexpr std::array<const char*, 3> kChildren{"odom", "odom_reloaded", "odom_merged"};
  PJ::sdk::FrameTransform edge;
  edge.timestamp_ns = ts;
  edge.parent_frame_id = "map";
  edge.child_frame_id = kChildren.at(payload.bytes.empty() ? 0 : payload.bytes[0]);
  edge.rotation = {0.0, 0.0, 0.0, 1.0};
  PJ::sdk::FrameTransforms transforms;
  transforms.transforms.push_back(std::move(edge));
  return PJ::sdk::ObjectRecord{.ts = ts, .object = std::move(transforms)};
}

constexpr std::string_view kPosesSchema = "mock/poses_in_frame";

PJ::Expected<PJ::sdk::ObjectRecord> emitOnePose(PJ::Timestamp ts, PJ::sdk::PayloadView /*payload*/) {
  PJ::sdk::PosesInFrame msg;
  msg.timestamp_ns = ts;
  msg.frame_id = "map";
  msg.poses.emplace_back();
  return PJ::sdk::ObjectRecord{.ts = ts, .object = msg};
}

// Captures the layer pointers the base hands over on registration: syncViewLayers is the one (protected) seam of a
// headless dock that sees the concrete layers (the public layers() returns metadata only).
class ProbeDock : public PJ::Scene3DDockWidget {
 public:
  std::vector<PJ::ISceneLayer*> synced_layers;

 protected:
  void syncViewLayers(const std::vector<PJ::ISceneLayer*>& ordered_layers) override {
    synced_layers = ordered_layers;
    PJ::Scene3DDockWidget::syncViewLayers(ordered_layers);
  }
};

// Repaint gate, driven through SceneDockWidget::onTrackerTime: a same-stamp, same-size replacement cloud (new
// SequentialUID; the store permits duplicate timestamps) must reopen the per-tick gate and reach the layer. A
// stamp-keyed renderKey would never change and renderAt's UID memo would never see the new entry. The headless
// harness cannot run the paint that drains the deferred decode, so renderAtForTest() stands in for it after each tick.
TEST(Scene3DDockStreaming, SameStampReplacementCloudPassesRepaintGate) {
  g_cloud_parser_calls.store(0);
  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  PJ::ObjectStore& store = session.objectStore();

  PJ::ObjectTopicDescriptor desc;
  desc.dataset_id = 1;
  desc.topic_name = "/cloud";
  const auto topic_id = store.registerTopic(desc);
  ASSERT_TRUE(topic_id.has_value());
  ASSERT_TRUE(store.pushOwned(*topic_id, 100, std::vector<uint8_t>{0x01}).has_value());
  session.registerObjectTopicParser(*topic_id, makeBoundHandle(kCloudSchema, []() noexcept -> void* {
    return new CountingObjectParser(
        kCloudSchema, PJ::sdk::BuiltinObjectType::kPointCloud, &g_cloud_parser_calls, &emitTinyCloud);
  }));

  ProbeDock dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);
  ASSERT_TRUE(dock.addTopic(*topic_id, PJ::sdk::BuiltinObjectType::kPointCloud, u"cloud"_s));
  ASSERT_EQ(dock.synced_layers.size(), 1u);
  auto* layer = dynamic_cast<pj::scene3d::PointCloudLayer*>(dock.synced_layers.front());
  ASSERT_NE(layer, nullptr);

  dock.onTrackerTime(0.0);      // clamps to the lone sample; the first tick always paints
  layer->renderAtForTest(100);  // stand-in for the gated paint
  const int parses_after_first = g_cloud_parser_calls.load();
  ASSERT_GE(parses_after_first, 1);

  // Same stamp, same byte size — only the SequentialUID differs.
  ASSERT_TRUE(store.pushOwned(*topic_id, 100, std::vector<uint8_t>{0x02}).has_value());

  int repaint_requests = 0;
  const auto connection =
      QObject::connect(layer, &PJ::ISceneLayer::repaintRequested, [&repaint_requests] { ++repaint_requests; });
  dock.onTrackerTime(0.0);
  QObject::disconnect(connection);
  EXPECT_GT(repaint_requests, 0) << "repaint gate swallowed the same-stamp replacement cloud";
  layer->renderAtForTest(100);
  EXPECT_GT(g_cloud_parser_calls.load(), parses_after_first) << "replacement cloud was never decoded";
}

// A static sample in a moving frame must follow its TF: with the TF overlay hidden and no follow target the view adds
// nothing to the repaint gate, so only the layer's renderKey can tell the dock that the world<-map transform moved (a
// key on the sample alone would swallow every tick after the first and freeze the poses).
TEST(Scene3DDockStreaming, StaticSampleInMovingFramePassesRepaintGate) {
  constexpr int64_t kSecond = 1'000'000'000;
  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  PJ::ObjectStore& store = session.objectStore();

  PJ::ObjectTopicDescriptor desc;
  desc.dataset_id = 1;
  desc.topic_name = "/poses";
  const auto topic_id = store.registerTopic(desc);
  ASSERT_TRUE(topic_id.has_value());
  // The one sample in view for the whole test (the later one only widens the range).
  ASSERT_TRUE(store.pushOwned(*topic_id, 1 * kSecond, std::vector<uint8_t>{0x01}).has_value());
  ASSERT_TRUE(store.pushOwned(*topic_id, 10 * kSecond, std::vector<uint8_t>{0x01}).has_value());
  session.registerObjectTopicParser(*topic_id, makeBoundHandle(kPosesSchema, []() noexcept -> void* {
    return new CountingObjectParser(kPosesSchema, PJ::sdk::BuiltinObjectType::kPosesInFrame, nullptr, &emitOnePose);
  }));

  ProbeDock dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);
  ASSERT_TRUE(dock.addTopic(*topic_id, PJ::sdk::BuiltinObjectType::kPosesInFrame, u"poses"_s));
  ASSERT_EQ(dock.synced_layers.size(), 1u);
  auto* layer = dock.synced_layers.front();
  ASSERT_TRUE(pj::scene3d::test::pumpUntil([&] { return dock.sceneView() != nullptr; }));
  dock.sceneView()->setAxesVisible(false);
  dock.sceneView()->setTfConnectionsVisible(false);

  auto buf = transform_service.transformBuffer(/*dataset_id=*/1);
  ASSERT_NE(buf, nullptr);
  for (int second = 1; second <= 4; ++second) {
    pj::tf::StampedTransform st;
    st.stamp = pj::tf::TimePoint{std::chrono::nanoseconds(second * kSecond)};
    st.parent_frame = "world";
    st.child_frame = "map";
    st.transform.t = glm::dvec3{static_cast<double>(second), 0.0, 0.0};
    st.transform.q = glm::dquat{1.0, 0.0, 0.0, 0.0};
    ASSERT_TRUE(buf->setTransform(st).has_value());
  }
  dock.setFixedFrame(u"world"_s);

  int deliveries = 0;
  const auto connection = QObject::connect(layer, &PJ::ISceneLayer::repaintRequested, [&deliveries] { ++deliveries; });
  dock.onTrackerTime(1.0);  // the first tick always passes
  for (const double time : {2.0, 3.0, 4.0}) {
    const int before = deliveries;
    dock.onTrackerTime(time);
    EXPECT_GT(deliveries, before) << "tick at " << time << " s swallowed although world<-map moved";
  }
  QObject::disconnect(connection);
}

TEST(Scene3DDockStreaming, RevalidateWithoutSessionKeepsNeverPopulatedDock) {
  // No session set (e.g. mid teardown / session swap): a never-populated 3D dock must still be kept, not reported
  // empty.
  PJ::Scene3DDockWidget dock;
  EXPECT_TRUE(dock.revalidateObjects());
}

TEST(Scene3DDockStreaming, EmptyDockSurvivesRevalidateUntilItHasHeldContent) {
  PJ::SessionManager session;
  PJ::TransformService transform_service(session);

  PJ::Scene3DDockWidget dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);

  // A click-created, never-populated 3D dock (no layers, no config topics) must survive a catalog change, so
  // syncWidgetsToCatalog does not reset it to the placeholder.
  EXPECT_TRUE(dock.layers().empty());
  EXPECT_TRUE(dock.revalidateObjects());

  // Once it has held a config topic that is then evicted, it reports empty so the shell can reset it.
  const auto tf_topic = registerTfTopic(session.objectStore(), /*dataset_id=*/1, "/tf");
  ASSERT_TRUE(dock.addTopic(tf_topic, PJ::sdk::BuiltinObjectType::kFrameTransforms, u"tf"_s));
  EXPECT_TRUE(dock.revalidateObjects());
  session.objectStore().removeTopic(tf_topic);
  EXPECT_FALSE(dock.revalidateObjects());
}

TEST(Scene3DDockStreaming, TfOnlyDockSurvivesRevalidateUntilTopicEvicted) {
  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  PJ::ObjectStore& store = session.objectStore();

  const auto tf_topic = registerTfTopic(store, /*dataset_id=*/1, "/tf");

  PJ::Scene3DDockWidget dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);

  ASSERT_TRUE(dock.addTopic(tf_topic, PJ::sdk::BuiltinObjectType::kFrameTransforms, u"tf"_s));
  EXPECT_TRUE(dock.layers().empty()) << "a FrameTransforms topic must not create a render layer";

  EXPECT_TRUE(dock.revalidateObjects());
  EXPECT_TRUE(dock.hasTransformBufferForTest());
  EXPECT_EQ(dock.boundDatasetIdForTest(), 1u);

  store.removeTopic(tf_topic);
  EXPECT_FALSE(dock.revalidateObjects());
  EXPECT_FALSE(dock.hasTransformBufferForTest());
  EXPECT_EQ(dock.boundDatasetIdForTest(), 0u);
}

TEST(Scene3DDockStreaming, RebindsToSecondDatasetAfterFirstRemoved) {
  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  PJ::ObjectStore& store = session.objectStore();

  const auto tf_a = registerTfTopic(store, /*dataset_id=*/1, "/tf");

  PJ::Scene3DDockWidget dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);

  ASSERT_TRUE(dock.addTopic(tf_a, PJ::sdk::BuiltinObjectType::kFrameTransforms, u"tf"_s));
  ASSERT_TRUE(dock.hasTransformBufferForTest());
  EXPECT_EQ(dock.boundDatasetIdForTest(), 1u);

  store.removeTopic(tf_a);
  EXPECT_FALSE(dock.revalidateObjects());
  ASSERT_FALSE(dock.hasTransformBufferForTest());

  // A topic from a second dataset rebinds to dataset B's buffer rather than resolving against A's dead tree.
  const auto tf_b = registerTfTopic(store, /*dataset_id=*/2, "/tf");
  ASSERT_TRUE(dock.addTopic(tf_b, PJ::sdk::BuiltinObjectType::kFrameTransforms, u"tf2"_s));
  EXPECT_TRUE(dock.hasTransformBufferForTest());
  EXPECT_EQ(dock.boundDatasetIdForTest(), 2u);
}

// A TF-only dock consumes /tf as a config topic and creates no render layer, so the base onTrackerTime() layers_-only
// scan finds no dataset and defaults the display offset to zero. The TF buffer is keyed by ABSOLUTE ns, so with the
// toggle ON onTrackerTime(0.0) must recover offset == kBaseNs and drive the view at kBaseNs.
TEST(Scene3DDockStreaming, TfOnlyDockTrackerTimeRecoversAbsoluteOffset) {
  static constexpr int64_t kBaseNs = 1'700'000'000'000'000'000LL;  // ~2023-11 in epoch ns

  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  PJ::ObjectStore& store = session.objectStore();

  // Object-only source with its own DataEngine dataset + TimeDomain (mirrors StreamingSourceManager): "Use time offset"
  // writes the align-starts shift to the domain. The first createDataset mints id 1, matching the topic's dataset_id.
  const auto domain = session.dataEngine().createTimeDomain("tf_stream");
  ASSERT_TRUE(domain.has_value()) << domain.error();
  const auto ds =
      session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "tf_stream", .time_domain_id = *domain});
  ASSERT_TRUE(ds.has_value()) << ds.error();
  ASSERT_EQ(*ds, 1u);

  // Push one entry at kBaseNs so datasetMinTimestamp(1) == kBaseNs (datasetRawBounds unions the ObjectStore).
  PJ::ObjectTopicDescriptor desc;
  desc.dataset_id = 1;
  desc.topic_name = "/tf";
  const auto topic_id_opt = store.registerTopic(desc);
  ASSERT_TRUE(topic_id_opt.has_value());
  const PJ::ObjectTopicId tf_topic = *topic_id_opt;
  ASSERT_TRUE(store.pushOwned(tf_topic, kBaseNs, std::vector<uint8_t>{0x00}).has_value());

  PJ::Scene3DDockWidget dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);

  ASSERT_TRUE(dock.addTopic(tf_topic, PJ::sdk::BuiltinObjectType::kFrameTransforms, u"/tf"_s));
  ASSERT_TRUE(dock.layers().empty()) << "a FrameTransforms topic must not create a render layer";
  ASSERT_EQ(dock.boundDatasetIdForTest(), 1u) << "dataset_id_ must be set by the config path";

  // "Use time offset" ON (PJ3-parity default in the app; SessionManager default is OFF).
  session.setUseTimeOffset(true);

  // display 0.0 -> absolute = 0 + offset = kBaseNs; with empty layers_ the offset would stay zero.
  dock.onTrackerTime(0.0);
  const auto ns = dock.lastTrackerNsForTest();
  ASSERT_TRUE(ns.has_value());
  EXPECT_EQ(*ns, kBaseNs);
}

// A view made empty while paused gets its tick before it shows a dataset, so that tick converts with a zero offset.
// The first layer names the dataset: the playhead it is seeded and placed at is the dataset's, not 1970.
TEST(Scene3DDockStreaming, LayerAddedAfterThePausedTickIsSeededAtThePlayhead) {
  static constexpr int64_t kBaseNs = 1'700'000'000'000'000'000LL;
  static constexpr int64_t kSecNs = 1'000'000'000LL;

  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  PJ::ObjectStore& store = session.objectStore();
  const auto domain = session.dataEngine().createTimeDomain("cloud_file");
  ASSERT_TRUE(domain.has_value()) << domain.error();
  const auto ds =
      session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "cloud_file", .time_domain_id = *domain});
  ASSERT_TRUE(ds.has_value()) << ds.error();

  PJ::ObjectTopicDescriptor desc;
  desc.dataset_id = *ds;
  desc.topic_name = "/cloud";
  const auto cloud = store.registerTopic(desc);
  ASSERT_TRUE(cloud.has_value());
  ASSERT_TRUE(store.pushOwned(*cloud, kBaseNs, std::vector<uint8_t>{0x00}).has_value());
  ASSERT_TRUE(store.pushOwned(*cloud, kBaseNs + 10 * kSecNs, std::vector<uint8_t>{0x00}).has_value());
  session.setUseTimeOffset(true);

  PJ::Scene3DDockWidget dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);
  dock.onTrackerTime(3.0);

  ASSERT_TRUE(dock.addTopic(*cloud, PJ::sdk::BuiltinObjectType::kPointCloud, u"/cloud"_s));
  ASSERT_EQ(dock.layers().size(), 1u);
  EXPECT_EQ(dock.lastTrackerNsForTest(), std::optional<int64_t>(kBaseNs + 3 * kSecNs));
}

// The same tick before a TF topic, which binds the dataset with no layer.
TEST(Scene3DDockStreaming, TfAddedAfterThePausedTickMovesTheViewToThePlayhead) {
  static constexpr int64_t kBaseNs = 1'700'000'000'000'000'000LL;
  static constexpr int64_t kSecNs = 1'000'000'000LL;

  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  PJ::ObjectStore& store = session.objectStore();
  const auto domain = session.dataEngine().createTimeDomain("tf_file");
  ASSERT_TRUE(domain.has_value()) << domain.error();
  const auto ds =
      session.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "tf_file", .time_domain_id = *domain});
  ASSERT_TRUE(ds.has_value()) << ds.error();

  PJ::ObjectTopicDescriptor desc;
  desc.dataset_id = *ds;
  desc.topic_name = "/tf";
  const auto tf_topic = store.registerTopic(desc);
  ASSERT_TRUE(tf_topic.has_value());
  ASSERT_TRUE(store.pushOwned(*tf_topic, kBaseNs, std::vector<uint8_t>{0x00}).has_value());
  session.setUseTimeOffset(true);

  PJ::Scene3DDockWidget dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);
  dock.onTrackerTime(3.0);

  ASSERT_TRUE(dock.addTopic(*tf_topic, PJ::sdk::BuiltinObjectType::kFrameTransforms, u"/tf"_s));
  ASSERT_TRUE(dock.layers().empty());
  EXPECT_EQ(dock.lastTrackerNsForTest(), std::optional<int64_t>(kBaseNs + 3 * kSecNs));
}

// Guard: with the toggle OFF the absolute path is unchanged — displayOffset(1) == 0,
// so onTrackerTime(5.0) yields exactly 5e9 ns (integer ns, no double drift).
TEST(Scene3DDockStreaming, TfOnlyDockTrackerTimeToggleOffIsRawSeconds) {
  static constexpr int64_t kBaseNs = 1'700'000'000'000'000'000LL;

  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  PJ::ObjectStore& store = session.objectStore();

  PJ::ObjectTopicDescriptor desc;
  desc.dataset_id = 1;
  desc.topic_name = "/tf";
  const auto topic_id_opt = store.registerTopic(desc);
  ASSERT_TRUE(topic_id_opt.has_value());
  const PJ::ObjectTopicId tf_topic = *topic_id_opt;
  ASSERT_TRUE(store.pushOwned(tf_topic, kBaseNs, std::vector<uint8_t>{0x00}).has_value());

  PJ::Scene3DDockWidget dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);
  ASSERT_TRUE(dock.addTopic(tf_topic, PJ::sdk::BuiltinObjectType::kFrameTransforms, u"/tf"_s));

  session.setUseTimeOffset(false);
  dock.onTrackerTime(5.0);
  const auto ns = dock.lastTrackerNsForTest();
  ASSERT_TRUE(ns.has_value());
  EXPECT_EQ(*ns, static_cast<int64_t>(5LL * 1'000'000'000LL));
}

// The frame combos (fixed-frame + camera follow) are fed from the WHOLE TF buffer, not the frames resolvable at the
// playhead: TF folded in while the tracker is PAUSED (a file load drives ingest via datasetTransformsReady at a fixed
// time) must refresh the frame list immediately, not only in setTrackerTime (which early-returns on an unchanged time).
TEST(Scene3DDockStreaming, FrameListReflectsBufferGrowthWhilePaused) {
  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  const auto tf_topic = registerTfTopic(session.objectStore(), /*dataset_id=*/1, "/tf");

  PJ::Scene3DDockWidget dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);
  ASSERT_TRUE(dock.addTopic(tf_topic, PJ::sdk::BuiltinObjectType::kFrameTransforms, u"/tf"_s));
  ASSERT_TRUE(pj::scene3d::test::pumpUntil([&] { return dock.sceneView() != nullptr; }));

  dock.onTrackerTime(2.0);
  EXPECT_TRUE(dock.availableFrames().isEmpty());

  auto buf = transform_service.transformBuffer(/*dataset_id=*/1);
  ASSERT_NE(buf, nullptr);
  const auto add_edge = [&](const char* parent, const char* child) {
    pj::tf::StampedTransform st;
    st.stamp = pj::tf::TimePoint{std::chrono::nanoseconds(100)};
    st.parent_frame = parent;
    st.child_frame = child;
    st.transform.t = glm::dvec3{0.0};
    st.transform.q = glm::dquat{1.0, 0.0, 0.0, 0.0};
    EXPECT_TRUE(buf->setTransform(st).has_value());
  };
  add_edge("map", "odom");
  add_edge("odom", "base_link");

  transform_service.ingestFrameTransformsForDataset(/*dataset_id=*/1);

  const QList<pj::tf::FrameRow> frames = dock.availableFrames();
  const auto has = [&](const char* name) {
    return std::any_of(frames.begin(), frames.end(), [&](const pj::tf::FrameRow& r) { return r.name == name; });
  };
  EXPECT_TRUE(has("map")) << "the whole TF tree must list without pressing play";
  EXPECT_TRUE(has("odom"));
  EXPECT_TRUE(has("base_link"));
}

// The dock follows every replacement of its dataset's TF (docs/derived_objects/ARCHITECTURE.md "TF"): a reload
// commit, an invalidation and the merge rebuild all replace the state behind the buffer the dock already holds.
TEST(Scene3DDockStreaming, DockSeesEveryReplacementOfItsTfBuffer) {
  PJ::SessionManager session;
  PJ::TransformService transform_service(session);
  transform_service.activateIngestTap();
  PJ::ObjectStore& store = session.objectStore();
  // The store keeps the entry registerTfTopic pushes (payload 0: map -> odom).
  const auto tf_topic = registerTfTopic(store, /*dataset_id=*/1, "/tf");
  session.registerObjectTopicParser(
      tf_topic, makeBoundHandle(kTfSchema, []() noexcept -> void* {
        return new CountingObjectParser(kTfSchema, PJ::sdk::BuiltinObjectType::kFrameTransforms, nullptr, &emitTfEdge);
      }));
  const auto tap = [&](uint8_t child) {
    const std::vector<uint8_t> payload{child};
    ASSERT_TRUE(session.ingestTaps().invoke(
        PJ::sdk::BuiltinObjectType::kFrameTransforms, tf_topic, /*dataset_id=*/1, 100,
        PJ::sdk::makePayloadView(payload)));
  };

  PJ::Scene3DDockWidget dock;
  dock.setSessionManager(&session);
  dock.setTransformService(&transform_service);
  ASSERT_TRUE(dock.addTopic(tf_topic, PJ::sdk::BuiltinObjectType::kFrameTransforms, u"/tf"_s));
  ASSERT_TRUE(pj::scene3d::test::pumpUntil([&] { return dock.sceneView() != nullptr; }));
  const auto has = [&dock](const char* name) {
    const QList<pj::tf::FrameRow> frames = dock.availableFrames();
    return std::any_of(frames.begin(), frames.end(), [name](const pj::tf::FrameRow& row) { return row.name == name; });
  };

  tap(0);
  transform_service.publishTransforms(1);
  ASSERT_TRUE(has("odom"));

  transform_service.beginReplacingLoad(1);
  tap(1);
  transform_service.commitReplacingLoad(1);
  EXPECT_TRUE(has("odom_reloaded")) << "the dock must rebind to the committed buffer";
  EXPECT_FALSE(has("odom"));

  transform_service.invalidateDataset(1);
  ASSERT_TRUE(store.pushOwned(tf_topic, 200, std::vector<uint8_t>{2}).has_value());
  transform_service.ingestFrameTransformsForDataset(1);
  EXPECT_TRUE(has("odom_merged"));
  EXPECT_FALSE(has("odom_reloaded")) << "the rebuild replaces the reloaded state";
}

}  // namespace
