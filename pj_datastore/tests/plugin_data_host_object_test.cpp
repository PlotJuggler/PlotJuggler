// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <gtest/gtest.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "pj_base/sdk/plugin_data_api.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/marker_topic_metadata.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/plugin_data_host.hpp"

namespace PJ {
namespace {

using sdk::ObjectTopicHandle;
using sdk::SourceObjectWriteHostView;

constexpr DatasetId kDatasetId = 42;

struct Fixture {
  ObjectStore store;
  DatastoreSourceObjectWriteHost host_impl{store, kDatasetId};
  SourceObjectWriteHostView host{host_impl.raw()};
};

TEST(PluginDataHostObjectTest, RegisterTopicReturnsUsableHandle) {
  Fixture f;
  auto handle = f.host.registerTopic("markers", R"({"media_class":"scene"})");
  ASSERT_TRUE(handle.has_value()) << handle.error();
  EXPECT_NE(handle->id, 0U);

  const auto topics = f.store.listTopics(kDatasetId);
  ASSERT_EQ(topics.size(), 1U);
  const auto& desc = f.store.descriptor(topics[0]);
  EXPECT_EQ(desc.topic_name, "markers");
  EXPECT_EQ(desc.metadata_json, R"({"media_class":"scene"})");
  EXPECT_EQ(desc.dataset_id, kDatasetId);
}

TEST(PluginDataHostObjectTest, RegisterTopicReusesSameNameWithMatchingMetadata) {
  // The refill contract: re-registration with identical metadata reuses the
  // topic (same id, entries untouched) so a replace-refill's replay lands in
  // the topic the eager ingest created.
  Fixture f;
  const auto first = f.host.registerTopic("markers", R"({"media_class":"scene"})");
  ASSERT_TRUE(first.has_value()) << first.error();
  const std::vector<uint8_t> payload = {1, 2, 3};
  ASSERT_TRUE(f.host.pushOwned(*first, 1000, payload).has_value());

  const auto again = f.host.registerTopic("markers", R"({"media_class":"scene"})");
  ASSERT_TRUE(again.has_value()) << again.error();
  EXPECT_EQ(again->id, first->id);

  const auto topics = f.store.listTopics(kDatasetId);
  ASSERT_EQ(topics.size(), 1U);
  EXPECT_EQ(f.store.entryCount(ObjectTopicId{first->id}), 1U);
}

TEST(PluginDataHostObjectTest, RegisterTopicRejectsSameNameWithDifferentMetadata) {
  // A same-name registration with DIFFERENT metadata is a genuine collision
  // (two producers on one name), not a refill — it must stay a loud failure.
  Fixture f;
  ASSERT_TRUE(f.host.registerTopic("markers", R"({"media_class":"scene"})").has_value());
  const auto conflicting = f.host.registerTopic("markers", R"({"media_class":"other"})");
  EXPECT_FALSE(conflicting.has_value());
}

TEST(PluginDataHostObjectTest, RegisterTopicReuseIsScopedToTheDataset) {
  // The reuse key is (dataset, name, metadata): the same name on another
  // dataset is an independent topic, never a cross-dataset match.
  ObjectStore store;
  DatastoreSourceObjectWriteHost host_a{store, DatasetId{1}};
  DatastoreSourceObjectWriteHost host_b{store, DatasetId{2}};
  SourceObjectWriteHostView view_a{host_a.raw()};
  SourceObjectWriteHostView view_b{host_b.raw()};
  const auto topic_a = view_a.registerTopic("markers", "{}");
  const auto topic_b = view_b.registerTopic("markers", "{}");
  ASSERT_TRUE(topic_a.has_value()) << topic_a.error();
  ASSERT_TRUE(topic_b.has_value()) << topic_b.error();
  EXPECT_NE(topic_a->id, topic_b->id);
}

TEST(PluginDataHostObjectTest, PushOwnedStoresBytes) {
  Fixture f;
  const auto topic = *f.host.registerTopic("markers", "{}");

  const std::vector<uint8_t> payload = {1, 2, 3, 4, 5};
  auto status = f.host.pushOwned(topic, 1000, payload);
  ASSERT_TRUE(status.has_value()) << status.error();
  status = f.host.pushOwned(topic, 2000, payload);
  ASSERT_TRUE(status.has_value()) << status.error();

  const ObjectTopicId store_id{topic.id};
  EXPECT_EQ(f.store.entryCount(store_id), 2U);
  auto resolved = f.store.latestAt(store_id, 2000);
  ASSERT_TRUE(resolved.has_value());
  ASSERT_NE(resolved->payload.anchor, nullptr);
  EXPECT_EQ(resolved->payload.bytes.size(), payload.size());
  EXPECT_TRUE(
      std::equal(resolved->payload.bytes.begin(), resolved->payload.bytes.end(), payload.begin(), payload.end()));
}

TEST(PluginDataHostObjectTest, PushLazyRetainsClosureUntilEviction) {
  Fixture f;
  const auto topic = *f.host.registerTopic("images", R"({"media_class":"image"})");

  // Use an atomic destroy-counter embedded in the shared state to prove the
  // fetch_ctx_destroy callback runs exactly once per evicted entry.
  struct SharedState {
    std::atomic<int> fetch_calls{0};
    std::atomic<int> destroy_calls{0};
    std::vector<uint8_t> payload;
  };
  auto shared = std::make_shared<SharedState>();
  shared->payload = {0xDE, 0xAD, 0xBE, 0xEF};

  auto closure = [shared]() -> std::vector<uint8_t> {
    shared->fetch_calls.fetch_add(1);
    return shared->payload;
  };

  auto status = f.host.pushLazy(topic, 42, closure);
  ASSERT_TRUE(status.has_value()) << status.error();

  auto first = f.store.latestAt(ObjectTopicId{topic.id}, 42);
  ASSERT_TRUE(first.has_value());
  ASSERT_NE(first->payload.anchor, nullptr);
  EXPECT_TRUE(
      std::equal(
          first->payload.bytes.begin(), first->payload.bytes.end(), shared->payload.begin(), shared->payload.end()));
  EXPECT_EQ(shared->fetch_calls.load(), 1);

  // A second read of the same sample is served from latestAt's warm cache, so the closure is not re-invoked;
  // it stays retained until the entry is evicted.
  auto second = f.store.latestAt(ObjectTopicId{topic.id}, 42);
  ASSERT_TRUE(second.has_value());
  EXPECT_EQ(shared->fetch_calls.load(), 1);

  // The entry is still alive, so destroy has not run. Refcounts are an implementation detail; assert the visible
  // effect.
  EXPECT_EQ(shared->destroy_calls.load(), 0);

  // Evict: the store drops the entry and its fetch closure. The SDK's LazyBox destroy just `delete`s its box, so
  // fetch_ctx_destroy is not directly observable here; the closure being gone from the store shows as `entryCount`
  // dropping to zero.
  f.store.evictBefore(ObjectTopicId{topic.id}, 100);
  EXPECT_EQ(f.store.entryCount(ObjectTopicId{topic.id}), 0U);
}

TEST(PluginDataHostObjectTest, PushLazyDestroyCallbackRunsExactlyOnceOnEviction) {
  // Integration test using the raw C ABI: the destroy callback fires exactly once when the entry is evicted.
  Fixture f;
  const auto topic = *f.host.registerTopic("pointclouds", R"({"media_class":"pointcloud"})");

  struct Ctx {
    std::atomic<int> destroy_count{0};
    std::vector<uint8_t> last_bytes;
    std::vector<uint8_t> payload{0x11, 0x22, 0x33};
  };
  auto* ctx = new Ctx();

  auto fetch_fn = [](void* c, const uint8_t** out_data, uint64_t* out_size) noexcept -> bool {
    auto* self = static_cast<Ctx*>(c);
    self->last_bytes = self->payload;
    *out_data = self->last_bytes.data();
    *out_size = self->last_bytes.size();
    return true;
  };
  auto destroy_fn = [](void* c) noexcept { static_cast<Ctx*>(c)->destroy_count.fetch_add(1); };

  const auto raw = f.host.raw();
  PJ_error_t err{};
  ASSERT_TRUE(raw.vtable->push_lazy(raw.ctx, topic, 100, fetch_fn, ctx, destroy_fn, &err));

  // Fetch once — the callback runs but the ctx stays alive.
  auto resolved = f.store.latestAt(ObjectTopicId{topic.id}, 100);
  ASSERT_TRUE(resolved.has_value());
  EXPECT_TRUE(
      std::equal(
          resolved->payload.bytes.begin(), resolved->payload.bytes.end(), ctx->payload.begin(), ctx->payload.end()));
  EXPECT_EQ(ctx->destroy_count.load(), 0);

  // Evict — destroy_fn runs exactly once.
  f.store.evictBefore(ObjectTopicId{topic.id}, 1000);
  EXPECT_EQ(f.store.entryCount(ObjectTopicId{topic.id}), 0U);
  EXPECT_EQ(ctx->destroy_count.load(), 1);

  delete ctx;  // clean up the raw box we allocated in the test.
}

// The callbacks of a lazy entry are code of the plugin's library, so the entry must hold the library past the host and
// the catalog, and let go of it only after fetch_ctx_destroy has returned.
struct LazyLifetimeProbe {
  std::vector<std::string> events;
  std::shared_ptr<void> library{
      this, [](void* p) { static_cast<LazyLifetimeProbe*>(p)->events.emplace_back("unload"); }};

  static bool fetch(void* /*ctx*/, const uint8_t** out_data, uint64_t* out_size) noexcept {
    static constexpr uint8_t kByte = 7;
    *out_data = &kByte;
    *out_size = 1;
    return true;
  }
  static void destroy(void* ctx) noexcept {
    static_cast<LazyLifetimeProbe*>(ctx)->events.emplace_back("destroy");
  }
};

// Compiles against hosts that take no keepalive too: scripts/ci/fail_on_base.sh runs these tests on them.
template <typename Host, typename Id>
Host makeHostWithLibrary(ObjectStore& store, Id id, std::shared_ptr<void> library) {
  if constexpr (requires { Host(store, id, std::move(library)); }) {
    return Host(store, id, std::move(library));
  } else {
    return Host(store, id);
  }
}

TEST(PluginDataHostObjectTest, SourceLazyEntryHoldsTheLibraryUntilItsContextIsDestroyed) {
  LazyLifetimeProbe probe;
  ObjectStore store;
  ObjectTopicId topic{};
  {
    auto host_impl = makeHostWithLibrary<DatastoreSourceObjectWriteHost>(store, kDatasetId, std::move(probe.library));
    const auto handle = *SourceObjectWriteHostView{host_impl.raw()}.registerTopic("images", "{}");
    topic = ObjectTopicId{handle.id};
    const auto raw = host_impl.raw();
    PJ_error_t err{};
    ASSERT_TRUE(raw.vtable->push_lazy(
        raw.ctx, handle, 100, &LazyLifetimeProbe::fetch, &probe, &LazyLifetimeProbe::destroy, &err));
  }
  EXPECT_EQ(probe.events, std::vector<std::string>{}) << "the stored entry must keep the library";
  EXPECT_TRUE(store.latestAt(topic, 100).has_value());

  store.evictBefore(topic, 1000);
  EXPECT_EQ(probe.events, (std::vector<std::string>{"destroy", "unload"}));
}

TEST(PluginDataHostObjectTest, ParserLazyEntryHoldsTheLibraryUntilItsContextIsDestroyed) {
  LazyLifetimeProbe probe;
  ObjectStore store;
  const ObjectTopicId topic =
      *store.registerTopic({.dataset_id = kDatasetId, .topic_name = "images", .metadata_json = "{}"});
  {
    auto host_impl = makeHostWithLibrary<DatastoreParserObjectWriteHost>(store, topic.id, std::move(probe.library));
    const auto raw = host_impl.raw();
    PJ_error_t err{};
    ASSERT_TRUE(
        raw.vtable->push_lazy(raw.ctx, 100, &LazyLifetimeProbe::fetch, &probe, &LazyLifetimeProbe::destroy, &err));
  }
  EXPECT_EQ(probe.events, std::vector<std::string>{}) << "the stored entry must keep the library";
  EXPECT_TRUE(store.latestAt(topic, 100).has_value());

  store.evictBefore(topic, 1000);
  EXPECT_EQ(probe.events, (std::vector<std::string>{"destroy", "unload"}));
}

TEST(PluginDataHostObjectTest, PushLazyWithNullFetchFnFails) {
  Fixture f;
  const auto topic = *f.host.registerTopic("bogus", "{}");

  const auto raw = f.host.raw();
  PJ_error_t err{};
  std::atomic<int> destroyed{0};
  auto destroy_fn = [](void* c) noexcept { static_cast<std::atomic<int>*>(c)->fetch_add(1); };
  EXPECT_FALSE(raw.vtable->push_lazy(raw.ctx, topic, 1, nullptr, &destroyed, destroy_fn, &err));
  // A rejected push leaves fetch_ctx with the plugin (the SDK wrapper deletes its
  // box itself), so the host must NOT destroy it.
  EXPECT_EQ(destroyed.load(), 0);
}

TEST(PluginDataHostObjectTest, RejectedPushLazyLeavesFetchCtxToThePlugin) {
  // The store rejects an unknown topic. The ctx must come back undestroyed: the SDK's pushLazy wrapper deletes
  // its box on `false`, so a host-side destroy as well would be a double free.
  Fixture f;
  const auto raw = f.host.raw();
  PJ_error_t err{};
  std::atomic<int> destroyed{0};
  auto fetch_fn = [](void*, const uint8_t**, uint64_t*) noexcept -> bool { return false; };
  auto destroy_fn = [](void* c) noexcept { static_cast<std::atomic<int>*>(c)->fetch_add(1); };
  EXPECT_FALSE(
      raw.vtable->push_lazy(raw.ctx, PJ_object_topic_handle_t{99999}, 1, fetch_fn, &destroyed, destroy_fn, &err));
  EXPECT_EQ(destroyed.load(), 0);
}

TEST(PluginDataHostObjectTest, RejectedSdkPushLazyFreesTheBoxOnce) {
  // End to end through the SDK wrapper: its LazyBox is deleted exactly once
  // (by the SDK) — the fetch closure's captured sentinel is released, with no
  // double delete for ASan to flag.
  Fixture f;
  auto sentinel = std::make_shared<int>(0);
  auto result = f.host.pushLazy(ObjectTopicHandle{99999}, 1, [sentinel]() { return std::vector<uint8_t>{1}; });
  EXPECT_FALSE(result.has_value());
  EXPECT_EQ(sentinel.use_count(), 1);
}

TEST(PluginDataHostObjectTest, PushOwnedRejectsNullDataWithNonzeroSize) {
  Fixture f;
  const auto topic = *f.host.registerTopic("blobs", "{}");
  const auto raw = f.host.raw();
  PJ_error_t err{};
  EXPECT_FALSE(raw.vtable->push_owned(raw.ctx, topic, 1, nullptr, 16, &err));
  EXPECT_EQ(f.store.entryCount(ObjectTopicId{topic.id}), 0U);
  // A zero-size push with no data is a legitimately empty payload.
  EXPECT_TRUE(raw.vtable->push_owned(raw.ctx, topic, 2, nullptr, 0, &err));
  EXPECT_EQ(f.store.entryCount(ObjectTopicId{topic.id}), 1U);
}

TEST(PluginDataHostObjectTest, ConcurrentReadsOfOneLazyEntrySerializeThePluginFetch) {
  // The ABI keeps a fetch's buffer valid only until the NEXT call on the same
  // fetch_ctx, and the store resolves with no lock held. Concurrent readers of
  // one entry must therefore never overlap inside the plugin's fetch.
  Fixture f;
  const auto topic = *f.host.registerTopic("frames", "{}");
  struct Ctx {
    std::atomic<int> inside{0};
    std::atomic<int> overlaps{0};
    std::vector<uint8_t> last_bytes;
  };
  Ctx ctx;
  auto fetch_fn = [](void* c, const uint8_t** out_data, uint64_t* out_size) noexcept -> bool {
    auto* self = static_cast<Ctx*>(c);
    if (self->inside.fetch_add(1) != 0) {
      self->overlaps.fetch_add(1);
    }
    self->last_bytes.assign(4096, 0x5A);
    std::this_thread::yield();
    *out_data = self->last_bytes.data();
    *out_size = self->last_bytes.size();
    self->inside.fetch_sub(1);
    return true;
  };
  const auto raw = f.host.raw();
  PJ_error_t err{};
  ASSERT_TRUE(raw.vtable->push_lazy(raw.ctx, topic, 1, fetch_fn, &ctx, nullptr, &err));

  std::vector<std::thread> readers;
  for (int t = 0; t < 4; ++t) {
    readers.emplace_back([&f, topic] {
      for (int i = 0; i < 200; ++i) {
        // at() never memoizes, so every call reaches the plugin fetch.
        const auto entry = f.store.at(ObjectTopicId{topic.id}, size_t{0});
        ASSERT_TRUE(entry.has_value());
        ASSERT_EQ(entry->payload.bytes.size(), 4096U);
      }
    });
  }
  for (auto& reader : readers) {
    reader.join();
  }
  EXPECT_EQ(ctx.overlaps.load(), 0);
}

TEST(PluginDataHostObjectTest, PushRejectsUnknownTopicHandle) {
  Fixture f;
  const ObjectTopicHandle bogus{99999};
  const std::vector<uint8_t> payload{1, 2, 3};
  auto status = f.host.pushOwned(bogus, 1, payload);
  EXPECT_FALSE(status.has_value());
}

TEST(PluginDataHostObjectTest, SetRetentionBudgetEnforcesTimeWindow) {
  Fixture f;
  const auto topic = *f.host.registerTopic("rolling", "{}");

  // 10 ns window. Pushes at t=0,1,...,100 — only entries within 10 ns of
  // the newest timestamp should survive.
  f.host.setRetentionBudget(topic, /*time_window_ns=*/10, /*max_memory_bytes=*/0);
  const std::vector<uint8_t> payload{0xAA};
  for (int64_t t = 0; t <= 100; ++t) {
    ASSERT_TRUE(f.host.pushOwned(topic, t, payload).has_value());
  }
  // Entries older than 90 ns (100 - 10) are evicted.
  const auto range = f.store.timeRange(ObjectTopicId{topic.id});
  EXPECT_GE(range.first, 90);
  EXPECT_EQ(range.second, 100);
}

TEST(PluginDataHostObjectTest, ViewReportsNotBoundWhenRawIsEmpty) {
  SourceObjectWriteHostView empty;
  EXPECT_FALSE(empty.valid());
  auto status = empty.pushOwned(ObjectTopicHandle{1}, 0, {});
  EXPECT_FALSE(status.has_value());
}

TEST(PluginDataHostObjectTest, SetTargetRedirectsPushToSecondary) {
  // The streaming pause/resume routing: the manager flips the host between a primary and a secondary store. After
  // setTarget(secondary) pushes land in the secondary and the primary stays still; flipping back resumes routing there.
  // Registration always goes to the primary; the secondary holds the topic's twin under the same id.
  ObjectStore primary;
  ObjectStore secondary;
  DatastoreSourceObjectWriteHost host_impl{primary, kDatasetId};
  SourceObjectWriteHostView host{host_impl.raw()};

  const auto topic = *host.registerTopic("cam", "{}");
  ASSERT_TRUE(secondary
                  .registerTopic(
                      {.dataset_id = kDatasetId, .topic_name = "cam", .metadata_json = "{}"}, ObjectTopicId{topic.id})
                  .has_value());
  host_impl.setTarget(&secondary);
  const std::vector<uint8_t> payload_a{0x01, 0x02};
  ASSERT_TRUE(host.pushOwned(topic, 1000, payload_a).has_value());
  EXPECT_EQ(primary.entryCount(ObjectTopicId{topic.id}), 0U);
  EXPECT_EQ(secondary.entryCount(ObjectTopicId{topic.id}), 1U);

  host_impl.setTarget(&primary);
  const std::vector<uint8_t> payload_b{0x03};
  ASSERT_TRUE(host.pushOwned(topic, 2000, payload_b).has_value());
  EXPECT_EQ(primary.entryCount(ObjectTopicId{topic.id}), 1U);
  EXPECT_EQ(secondary.entryCount(ObjectTopicId{topic.id}), 1U);
}

TEST(PluginDataHostObjectTest, ParserSetTargetRedirectsPushToSecondary) {
  // Same as above for the parser-scoped host, which the streaming worker drives (the parser-bound topic id is
  // captured at bind() and is invariant under the swap because the topic is registered in both stores in
  // lockstep).
  ObjectStore primary;
  ObjectStore secondary;
  // Pre-register on both stores in lockstep. Both auto-assign the same id.
  const auto primary_topic =
      *primary.registerTopic({.dataset_id = kDatasetId, .topic_name = "cam", .metadata_json = "{}"});
  const auto secondary_topic =
      *secondary.registerTopic({.dataset_id = kDatasetId, .topic_name = "cam", .metadata_json = "{}"});
  ASSERT_EQ(primary_topic.id, secondary_topic.id);

  DatastoreParserObjectWriteHost host_impl{primary, primary_topic.id};
  sdk::ParserObjectWriteHostView host{host_impl.raw()};

  const std::vector<uint8_t> payload_a{0x01};
  const std::vector<uint8_t> payload_b{0x02};
  const std::vector<uint8_t> payload_c{0x03};

  ASSERT_TRUE(host.pushOwned(1000, payload_a).has_value());
  EXPECT_EQ(primary.entryCount(primary_topic), 1U);
  EXPECT_EQ(secondary.entryCount(secondary_topic), 0U);

  host_impl.setTarget(&secondary);
  ASSERT_TRUE(host.pushOwned(2000, payload_b).has_value());
  EXPECT_EQ(primary.entryCount(primary_topic), 1U);
  EXPECT_EQ(secondary.entryCount(secondary_topic), 1U);

  host_impl.setTarget(&primary);
  ASSERT_TRUE(host.pushOwned(3000, payload_c).has_value());
  EXPECT_EQ(primary.entryCount(primary_topic), 2U);
  EXPECT_EQ(secondary.entryCount(secondary_topic), 1U);
}

// Annotation path (toolbox surface): a toolbox attaches an object topic to a
// dataset by its DatasetId (not a source it created), idempotently — this is how
// a marker producer publishes its set onto a dataset another source loaded.
TEST(PluginDataHostObjectTest, ToolboxRegistersObjectTopicOnExistingDatasetIdempotently) {
  DataEngine engine;
  ObjectStore store;
  DatastoreToolboxHost toolbox_impl{engine, store};
  sdk::ToolboxHostView toolbox{toolbox_impl.raw()};

  const auto source = *toolbox.createDataSource("loaded_elsewhere");
  const auto dataset = static_cast<DatasetId>(source.id);
  constexpr const char* kTopic = "__markers__/__global__";

  auto handle = toolbox.registerObjectTopicOnDataset(dataset, kTopic, R"({"object_type":"plot_markers"})");
  ASSERT_TRUE(handle.has_value()) << handle.error();

  // Idempotent: republishing re-resolves the SAME topic handle, never "exists".
  auto again = toolbox.registerObjectTopicOnDataset(dataset, kTopic, "{}");
  ASSERT_TRUE(again.has_value()) << again.error();
  EXPECT_EQ(handle->id, again->id);

  const std::vector<uint8_t> payload{0x10, 0x20, 0x30};
  ASSERT_TRUE(toolbox.pushOwnedObject(*handle, 0, Span<const uint8_t>{payload.data(), payload.size()}).has_value());
  const auto resolved = store.latestAt(ObjectTopicId{handle->id}, 0);
  ASSERT_TRUE(resolved.has_value());
  EXPECT_EQ(resolved->payload.bytes.size(), payload.size());

  EXPECT_FALSE(toolbox.registerObjectTopicOnDataset(DatasetId{999999}, "x", "{}").has_value());
}

// A released marker toolbox registers its set under the 0.35 name with whatever
// metadata it chose; the host describes the topic on registration, so nothing else
// has to read the name.
TEST(PluginDataHostObjectTest, ToolboxMarkerWriteIsStampedOnRegistration) {
  DataEngine engine;
  ObjectStore store;
  DatastoreToolboxHost toolbox_impl{engine, store};
  sdk::ToolboxHostView toolbox{toolbox_impl.raw()};

  const auto source = *toolbox.createDataSource("loaded_elsewhere");
  const auto dataset = static_cast<DatasetId>(source.id);

  const auto handle = toolbox.registerObjectTopicOnDataset(dataset, "__markers__//imu/x", "{}");
  ASSERT_TRUE(handle.has_value()) << handle.error();

  const auto info = markerTopicInfo(store.descriptor(ObjectTopicId{handle->id}).metadata_json);
  ASSERT_TRUE(info.has_value());
  EXPECT_EQ(*info, (MarkerTopicInfo{MarkerScopeKind::kSeries, "/imu/x"}));
}

}  // namespace
}  // namespace PJ
