// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// A streaming source started while paused must write into the secondary tail buffer, never the frozen primary.
// startSession is UI-coupled, so this test drives applyWriteTargetsForCurrentPauseState on a bare host to pin the
// pause-target routing without the dialog.

#include <gtest/gtest.h>

#include <QApplication>
#include <QString>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "StreamingSourceManager.h"
#include "pj_base/buffer_anchor.hpp"
#include "pj_base/builtin/builtin_object_codec.hpp"
#include "pj_base/builtin/frame_transforms.hpp"
#include "pj_base/sdk/data_source_host_views.hpp"
#include "pj_base/sdk/object_topic_metadata.hpp"
#include "pj_base/sdk/service_registry.hpp"
#include "pj_base/sdk/service_traits.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_plugins/host/message_parser_handle.hpp"
#include "pj_plugins/host/service_registry_builder.hpp"
#include "pj_plugins/sdk/message_parser_plugin_base.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DataSourceRuntimeHost.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/TopicDemandTracker.h"
#include "pj_runtime/TransformService.h"
#include "pj_tf/tf_buffer.h"
#include "support/gui_test_env.h"
using namespace Qt::StringLiterals;

namespace PJ {
namespace {

using sdk::SourceWriteHostView;

// Org/app names sandbox QSettings (the manager reads its retention window) away from the user's real preferences.
struct QtEnvironment : ::testing::Environment {
  void SetUp() override {
    if (!pj_app_test::isTestSuiteSelected("StreamingPauseTargetTest")) {
      return;
    }
    QCoreApplication::setOrganizationName(u"PJ4StreamingPauseTargetTest"_s);
    QCoreApplication::setApplicationName(u"PJ4StreamingPauseTargetTest"_s);
  }
};
static auto* const kEnv = ::testing::AddGlobalTestEnvironment(new QtEnvironment);

// Committed rows for `topic_id` on `engine`.
[[nodiscard]] uint64_t rowCount(DataEngine& engine, TopicId topic_id) {
  DataReader reader(engine);
  const auto meta = reader.getMetadata(topic_id);
  return meta.has_value() ? meta->total_row_count : 0;
}

// Decodes the canonical bytes of a FrameTransforms, as a stream's TF parser decodes its wire format.
class CanonicalTfParser final : public MessageParserPluginBase {
 public:
  CanonicalTfParser() {
    sdk::SchemaHandler handler;
    handler.object_type = sdk::BuiltinObjectType::kFrameTransforms;
    handler.parse_object = [](Timestamp, sdk::PayloadView payload) -> Expected<sdk::ObjectRecord> {
      auto object = deserializeBuiltinObject(
          sdk::BuiltinObjectType::kFrameTransforms, payload.bytes.data(), payload.bytes.size());
      if (!object) {
        return unexpected(object.error());
      }
      return sdk::ObjectRecord{.ts = std::nullopt, .object = std::move(*object)};
    };
    registerSchemaHandler("test/tf", std::move(handler));
  }
};

// A stream's dataset, lockstep on both engines as startSession sets it up, its runtime host wired as startSession
// wires it, a TF topic in it, and the session's TransformService, enabled as MainWindow enables it.
struct PausedTfRig {
  AppSession session;
  ExtensionCatalogService extensions{QString{}};
  StreamingSourceManager manager{
      session.sessionManager(), extensions, session.catalogModel(), session.topicDemandTracker(),
      /*dialog_parent=*/nullptr};
  DatasetId dataset_id{0};
  ObjectTopicId tf_topic{};
  std::string tf_metadata;
  std::unique_ptr<DataSourceRuntimeHost> host;

  void SetUp() {
    session.enableTransforms();
    DataEngine& primary = session.sessionManager().dataEngine();
    DataEngine& secondary = manager.secondaryEngineForTests();
    const auto td = primary.createTimeDomain("[stream] tf");
    ASSERT_TRUE(td.has_value()) << td.error();
    ASSERT_TRUE(secondary.createTimeDomain("[stream] tf", *td).has_value());
    const auto ds = primary.createDataset(DatasetDescriptor{.source_name = "[stream] tf", .time_domain_id = *td});
    ASSERT_TRUE(ds.has_value()) << ds.error();
    dataset_id = static_cast<DatasetId>(*ds);
    ASSERT_TRUE(
        secondary.createDataset(DatasetDescriptor{.source_name = "[stream] tf", .time_domain_id = *td}, dataset_id)
            .has_value());
    host = std::make_unique<DataSourceRuntimeHost>(
        primary, extensions, dataset_id, PJ_data_source_handle_t{static_cast<uint32_t>(dataset_id)},
        session.sessionManager().objectStore(), "pause_tf_source", /*parser_registrar=*/nullptr,
        &manager.secondaryStoreForTests(), &secondary, /*library_keepalive=*/nullptr);
    const auto metadata =
        sdk::ObjectTopicMetadataBuilder().builtinObjectType(sdk::BuiltinObjectType::kFrameTransforms).build();
    ASSERT_TRUE(metadata.has_value());
    tf_metadata = *metadata;
    const auto topic = session.sessionManager().objectStore().registerTopic(
        {.dataset_id = dataset_id, .topic_name = "/tf", .metadata_json = *metadata});
    ASSERT_TRUE(topic.has_value()) << topic.error();
    tf_topic = *topic;
  }

  // One world<-base edge stamped `stamp`, at x = stamp, through the ingest tap as the host's push thread delivers it;
  // with `store`, also kept there under "/tf", as the host stores what it taps.
  void pushTf(Timestamp stamp, ObjectStore* store = nullptr) {
    sdk::FrameTransforms message;
    message.transforms.push_back(
        {.timestamp_ns = stamp,
         .parent_frame_id = "world",
         .child_frame_id = "base",
         .translation = {.x = static_cast<double>(stamp), .y = 0.0, .z = 0.0},  // distinct: a repeat is skipped
         .rotation = {}});
    auto bytes = serializeBuiltinObject(sdk::BuiltinObject(message));
    ASSERT_TRUE(bytes.has_value()) << bytes.error();
    if (store != nullptr) {
      const auto topic =
          store->findOrRegisterTopic({.dataset_id = dataset_id, .topic_name = "/tf", .metadata_json = tf_metadata});
      ASSERT_TRUE(topic.has_value()) << topic.error();
      ASSERT_TRUE(store->pushOwned(*topic, stamp, *bytes).has_value());
    }
    ASSERT_TRUE(session.sessionManager().ingestTaps().invoke(
        sdk::BuiltinObjectType::kFrameTransforms, tf_topic, dataset_id, stamp,
        sdk::makePayloadView(std::move(*bytes))));
  }

  [[nodiscard]] std::shared_ptr<pj::tf::TransformBuffer> view() {
    return session.transformService()->transformBuffer(dataset_id);
  }

  // `/tf` decodes through a parser, as a stream's TF topic does: the drain leaves it to the tap.
  void bindParser() {
    auto parser = std::make_unique<MessageParserHandle>(MessageParserPluginBase::vtableWithCreate(
        []() noexcept -> void* { return new CanonicalTfParser(); },
        R"({"id":"test-tf","name":"Test TF","version":"1.0.0","encoding":["test"]})"));
    ASSERT_TRUE(parser->valid());
    ASSERT_TRUE(parser->bindSchema("test/tf", {}));
    session.sessionManager().registerObjectTopicParser(tf_topic, std::move(parser));
  }

  void pause() {
    manager.onPauseToggled(true);
    manager.applyWriteTargetsForCurrentPauseState(*host);  // as onPauseToggled does for each running session
  }
};

// A stream's dataset and runtime host as startSession builds them, the plugin's pj.source_object_write.v1 view, and
// a topic `/other` the primary store already holds, so the two stores' id counters differ as they do once a file is
// loaded beside the stream.
struct PausedObjectRig {
  AppSession session;
  ExtensionCatalogService extensions{QString{}};
  StreamingSourceManager manager{
      session.sessionManager(), extensions, session.catalogModel(), session.topicDemandTracker(),
      /*dialog_parent=*/nullptr};
  DatasetId dataset_id{0};
  ObjectTopicId other_topic{};
  std::unique_ptr<DataSourceRuntimeHost> host;
  ServiceRegistryBuilder registry;
  sdk::SourceObjectWriteHostView writer;

  ObjectStore& primary() {
    return session.sessionManager().objectStore();
  }

  void SetUp() {
    DataEngine& engine = session.sessionManager().dataEngine();
    const auto td = engine.createTimeDomain("[stream] objects");
    ASSERT_TRUE(td.has_value()) << td.error();
    const auto ds = engine.createDataset(DatasetDescriptor{.source_name = "[stream] objects", .time_domain_id = *td});
    ASSERT_TRUE(ds.has_value()) << ds.error();
    dataset_id = static_cast<DatasetId>(*ds);
    const auto other =
        primary().registerTopic({.dataset_id = dataset_id, .topic_name = "/other", .metadata_json = "{}"});
    ASSERT_TRUE(other.has_value()) << other.error();
    other_topic = *other;
    DataEngine& secondary = manager.secondaryEngineForTests();
    ASSERT_TRUE(secondary.createTimeDomain("[stream] objects", *td).has_value());
    ASSERT_TRUE(
        secondary.createDataset(DatasetDescriptor{.source_name = "[stream] objects", .time_domain_id = *td}, dataset_id)
            .has_value());
    host = std::make_unique<DataSourceRuntimeHost>(
        engine, extensions, dataset_id, PJ_data_source_handle_t{static_cast<uint32_t>(dataset_id)}, primary(),
        "pause_object_source", /*parser_registrar=*/nullptr, &manager.secondaryStoreForTests(),
        &manager.secondaryEngineForTests(), /*library_keepalive=*/nullptr);
    ASSERT_TRUE(host->registerServices(registry).has_value());
    sdk::ServiceRegistry services(registry.view());
    auto writer_or = services.require<sdk::SourceObjectWriteHostService>();
    ASSERT_TRUE(writer_or.has_value()) << writer_or.error();
    writer = *writer_or;
  }

  void setPaused(bool paused) {
    // The host is not in the manager's sessions, so onPauseToggled does not retarget it; at a resume it flushes
    // before this retarget, where production retargets first. No assertion here depends on that order.
    manager.onPauseToggled(paused);
    manager.applyWriteTargetsForCurrentPauseState(*host);
  }

  void push(sdk::ObjectTopicHandle topic, Timestamp stamp) {
    const std::vector<uint8_t> bytes{1, 2, 3};
    const auto pushed = writer.pushOwned(topic, stamp, bytes);
    ASSERT_TRUE(pushed.has_value()) << pushed.error();
  }
};

[[nodiscard]] bool resolves(const pj::tf::TransformBuffer& buffer, Timestamp stamp) {
  return buffer
      .tryLookupTransform("world", "base", pj::tf::TimePoint{std::chrono::nanoseconds(stamp)}, pj::tf::Clock::kHeader)
      .has_value();
}

}  // namespace

// A paused stream's TF freezes with its stores: the 3D view keeps the poses of the paused instant, and the resume
// merges the TF that arrived meanwhile, trimmed by a retention window set during the pause.
TEST(StreamingPauseTargetTest, APausedStreamsTfFreezesUntilTheResume) {
  PausedTfRig rig;
  rig.SetUp();
  rig.pushTf(100);
  const auto view = rig.view();
  ASSERT_TRUE(resolves(*view, 100));

  rig.pause();
  const uint64_t revision = view->revision();
  for (Timestamp stamp = 200; stamp <= 400; stamp += 100) {
    rig.pushTf(stamp);
  }
  rig.session.transformService()->setLiveCacheWindow(rig.dataset_id, std::chrono::nanoseconds(50));
  EXPECT_EQ(view->revision(), revision) << "the paused 3D view's TF moved";

  rig.manager.onPauseToggled(false);
  EXPECT_EQ(rig.view(), view) << "the docks would hold a stale buffer";
  EXPECT_TRUE(resolves(*view, 400)) << "the TF that arrived during the pause was lost";
  EXPECT_FALSE(resolves(*view, 100)) << "the window set during the pause was not applied";
}

// A merge rebuilds its anchor's TF (invalidate, then ingest from the store); for a paused stream's dataset the TF stays
// frozen afterwards, and what arrives next reaches the view at the resume.
TEST(StreamingPauseTargetTest, RebuildingAPausedStreamsTfKeepsItFrozen) {
  PausedTfRig rig;
  rig.SetUp();
  rig.bindParser();
  rig.pushTf(100, &rig.session.sessionManager().objectStore());
  rig.pause();

  rig.session.transformService()->invalidateDataset(rig.dataset_id);
  rig.session.transformService()->ingestFrameTransformsForDataset(rig.dataset_id);
  const auto view = rig.view();
  const uint64_t revision = view->revision();
  rig.pushTf(300, &rig.manager.secondaryStoreForTests());
  EXPECT_EQ(view->revision(), revision) << "the rebuild unfroze the paused view";

  rig.manager.onPauseToggled(false);
  EXPECT_TRUE(resolves(*view, 300)) << "the TF that arrived after the rebuild never reached the view";
}

// A rebuild during a pause (a scripted TF edited, removed or undone; a merge) does not lose the TF the stream sent
// since the pause: the resume finds it in the store the pause buffer flushed into.
TEST(StreamingPauseTargetTest, ARebuildDuringAPauseKeepsTheTfThePauseReceived) {
  PausedTfRig rig;
  rig.SetUp();
  rig.bindParser();
  rig.pushTf(100, &rig.session.sessionManager().objectStore());
  rig.pause();
  rig.pushTf(200, &rig.manager.secondaryStoreForTests());

  rig.session.transformService()->rebuildFromStore(rig.dataset_id);
  rig.manager.onPauseToggled(false);

  const auto view = rig.view();
  const auto at_200 = view->tryLookupTransform(
      "world", "base", pj::tf::TimePoint{std::chrono::nanoseconds(200)}, pj::tf::Clock::kHeader);
  ASSERT_TRUE(at_200.has_value());
  EXPECT_DOUBLE_EQ(at_200->t.x, 200.0) << "the TF the stream sent during the pause, before the rebuild, was lost";
}

TEST(StreamingPauseTargetTest, SessionCreatedWhilePausedWritesToSecondary) {
  AppSession session;
  ExtensionCatalogService extensions{QString{}};
  StreamingSourceManager manager(
      session.sessionManager(), extensions, session.catalogModel(), session.topicDemandTracker(),
      /*dialog_parent=*/nullptr);

  DataEngine& primary = session.sessionManager().dataEngine();
  DataEngine& secondary = manager.secondaryEngineForTests();

  // Lockstep dataset on both engines with the same id, as startSession sets up before building the runtime host.
  const auto td = primary.createTimeDomain("[stream] test");
  ASSERT_TRUE(td.has_value()) << td.error();
  ASSERT_TRUE(secondary.createTimeDomain("[stream] test", *td).has_value());
  const auto ds = primary.createDataset(DatasetDescriptor{.source_name = "[stream] test", .time_domain_id = *td});
  ASSERT_TRUE(ds.has_value()) << ds.error();
  const DatasetId dataset_id = static_cast<DatasetId>(*ds);
  ASSERT_TRUE(
      secondary.createDataset(DatasetDescriptor{.source_name = "[stream] test", .time_domain_id = *td}, dataset_id)
          .has_value());

  // Host wired as startSession wires it: primary engine + primary store, with the manager's own secondary
  // store/engine as the pause tail buffer.
  const PJ_data_source_handle_t source_handle{static_cast<uint32_t>(dataset_id)};
  DataSourceRuntimeHost host(
      primary, extensions, dataset_id, source_handle, session.sessionManager().objectStore(), "pause_target_source",
      /*parser_registrar=*/nullptr, &manager.secondaryStoreForTests(), &secondary, /*library_keepalive=*/nullptr);
  ServiceRegistryBuilder registry;
  ASSERT_TRUE(host.registerServices(registry).has_value());
  sdk::ServiceRegistry services(registry.view());
  auto writer_or = services.require<sdk::SourceWriteHostService>();
  ASSERT_TRUE(writer_or.has_value()) << writer_or.error();
  SourceWriteHostView writer = *writer_or;

  // The user is paused before this source starts. startSession applies the pause targets right before start().
  manager.onPauseToggled(true);
  manager.applyWriteTargetsForCurrentPauseState(host);

  const auto topic = *writer.ensureTopic("late_imu");
  const auto field = *writer.ensureField(topic, "ax", PrimitiveType::kFloat32);
  ASSERT_TRUE(writer.appendBoundRecord(topic, 10, {{.field = field, .value = 1.0F}}).has_value());
  host.flushPending();

  EXPECT_EQ(rowCount(secondary, topic.id), 1U)
      << "a source added while paused must write into the secondary tail buffer";
  EXPECT_EQ(rowCount(primary, topic.id), 0U)
      << "the frozen primary gained a row during pause — the timeline would advance";
}

}  // namespace PJ

namespace PJ {

// A topic a source registers through pj.source_object_write.v1 during a pause reaches the primary at the resume with
// what was pushed to it, and the handle the plugin holds keeps naming it afterwards.
TEST(StreamingPauseTargetTest, AnObjectTopicRegisteredWhilePausedSurvivesTheResume) {
  PausedObjectRig rig;
  rig.SetUp();
  rig.setPaused(true);
  const auto cam = rig.writer.registerTopic("/cam", R"({"kind":"test"})");
  ASSERT_TRUE(cam.has_value()) << cam.error();
  rig.push(*cam, 10);
  rig.push(*cam, 20);
  EXPECT_TRUE(rig.manager.pauseBufferViolations().isEmpty())
      << rig.manager.pauseBufferViolations().join(u'\n').toStdString();

  rig.setPaused(false);
  const auto in_primary = rig.primary().findTopic(rig.dataset_id, "/cam");
  ASSERT_TRUE(in_primary.has_value()) << "the topic registered during the pause was dropped at the resume";
  EXPECT_EQ(rig.primary().entryCount(*in_primary), 2U) << "the entries pushed during the pause were lost";
  EXPECT_EQ(in_primary->id, cam->id) << "the plugin's handle does not name its topic in the primary";

  rig.push(*cam, 30);
  EXPECT_EQ(rig.primary().entryCount(*in_primary), 3U) << "a push after the resume missed the topic";
  EXPECT_EQ(rig.primary().entryCount(rig.other_topic), 0U) << "a push after the resume landed in another topic";
  EXPECT_TRUE(rig.manager.pauseBufferViolations().isEmpty())
      << rig.manager.pauseBufferViolations().join(u'\n').toStdString();
}

// A trash can remove the primary topic between a registration's primary step and its mirror, which then recreates the
// twin the reconcile just dropped (here: the primary topic removed with no eviction signal, so the twin stays). A later
// registration of the name gets a new primary id; the stale twin gives way and the new id is mirrored.
TEST(StreamingPauseTargetTest, ARegistrationReplacesAStalePausedTwinOfATrashedTopic) {
  PausedObjectRig rig;
  rig.SetUp();
  const auto first = rig.writer.registerTopic("/cam", R"({"kind":"test"})");
  ASSERT_TRUE(first.has_value()) << first.error();
  rig.primary().removeTopic(ObjectTopicId{first->id});

  const auto second = rig.writer.registerTopic("/cam", R"({"kind":"test"})");
  ASSERT_TRUE(second.has_value()) << second.error();
  EXPECT_NE(second->id, first->id);
  ObjectStore& paused = rig.manager.secondaryStoreForTests();
  EXPECT_TRUE(paused.isTopic(ObjectTopicId{second->id}, rig.dataset_id, "/cam"));
  EXPECT_FALSE(paused.isTopic(ObjectTopicId{first->id}, rig.dataset_id, "/cam"));
}

// A topic registered live and pushed to during a pause: the paused pushes reach the primary at the resume.
TEST(StreamingPauseTargetTest, AnObjectTopicRegisteredLiveTakesPushesWhilePaused) {
  PausedObjectRig rig;
  rig.SetUp();
  const auto cam = rig.writer.registerTopic("/cam", R"({"kind":"test"})");
  ASSERT_TRUE(cam.has_value()) << cam.error();
  rig.push(*cam, 10);

  rig.setPaused(true);
  rig.push(*cam, 20);
  EXPECT_EQ(rig.primary().entryCount(ObjectTopicId{cam->id}), 1U) << "a paused push reached the frozen primary";

  rig.setPaused(false);
  EXPECT_EQ(rig.primary().entryCount(ObjectTopicId{cam->id}), 2U) << "the entry pushed during the pause was lost";
  EXPECT_TRUE(rig.manager.pauseBufferViolations().isEmpty())
      << rig.manager.pauseBufferViolations().join(u'\n').toStdString();
}

// Removing the stream's dataset during a pause drops the paused twin of a topic registered in that pause, so the
// resume's merge is not refused.
TEST(StreamingPauseTargetTest, RemovingTheDatasetWhilePausedDropsAnObjectTopicRegisteredInThePause) {
  PausedObjectRig rig;
  rig.SetUp();
  rig.setPaused(true);
  const auto cam = rig.writer.registerTopic("/cam", R"({"kind":"test"})");
  ASSERT_TRUE(cam.has_value()) << cam.error();
  rig.push(*cam, 10);

  (void)rig.session.sessionManager().removeDataset(rig.dataset_id);
  EXPECT_FALSE(rig.manager.secondaryStoreForTests().findTopic(rig.dataset_id, "/cam").has_value())
      << "the removed dataset's paused topic stayed in the buffer";
  EXPECT_TRUE(rig.manager.pauseBufferViolations().isEmpty())
      << rig.manager.pauseBufferViolations().join(u'\n').toStdString();
  rig.setPaused(false);
  EXPECT_TRUE(rig.manager.pauseBufferViolations().isEmpty())
      << rig.manager.pauseBufferViolations().join(u'\n').toStdString();
}

}  // namespace PJ
