// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_runtime/TransformService.h"

#include <QLoggingCategory>
#include <QThread>
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>
#include <memory>
#include <mutex>
#include <utility>
#include <vector>

#include "ObjectDecode.h"
#include "pj_base/builtin/builtin_object.hpp"
#include "pj_base/builtin/frame_transforms.hpp"
#include "pj_base/dataset.hpp"
#include "pj_base/expected.hpp"
#include "pj_base/time.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/saturating_time.hpp"
#include "pj_plugins/sdk/message_parser_plugin_base.hpp"
#include "pj_runtime/CatalogModel.h"  // objectTypeFromMetadata
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/parse_locked.h"
#include "pj_tf/tf_buffer.h"
#include "pj_tf/transform.h"

namespace PJ {

namespace {

using pj::tf::SetTransformError;
using pj::tf::StampedTransform;
using pj::tf::TimePoint;
using pj::tf::TransformBuffer;

Q_LOGGING_CATEGORY(lcTransformService, "pj.runtime.transform_service")

struct IngestStats {
  std::size_t ingested = 0;
  std::size_t dropped_reparent = 0;   // child claimed by two parents
  std::size_t dropped_self_loop = 0;  // child == parent
  std::size_t dropped_invalid = 0;    // empty name / non-unit rotation / non-finite translation
  // Entries whose lazy re-read FAILED (source file truncated, replaced or corrupt). Their edges are permanently lost:
  // the drain cursor advances past them (a corrupt region cannot be re-read into existence), so the loss must be
  // reported, not silently skipped.
  std::size_t failed_fetch = 0;
};

// Pushes every edge in a decoded FrameTransforms object into the buffer, with the entry's store timestamp as their
// entry time (lookups at the cursor read that clock). A malformed edge (reparent conflict, self-loop, invalid frame
// data) is a recoverable data error in a real bag: count it and keep going rather than abort.
void applyFrameTransforms(
    PJ::Timestamp store_ts, const PJ::sdk::FrameTransforms& ft, PJ::Timestamp payload_stamp_shift,
    TransformBuffer& tf_buffer, IngestStats& stats) {
  for (const auto& t : ft.transforms) {
    StampedTransform st;
    // Each transform carries its OWN inner stamp from the payload, which the store never rewrites. A time-shifted
    // dataset merge records the slide in payload_stamp_shift; adding it puts a merged source's frames on the anchor's
    // clock (0 for unmerged data). A static transform (kStaticTransformTimestamp, equivalent to ROS /tf_static) stays
    // at TimePoint::min() in BOTH clocks and skips payload_stamp_shift so it resolves at every time.
    const bool is_static = (t.timestamp_ns == pj::tf::kStaticTransformTimestamp);
    st.stamp = is_static ? PJ::fromRaw(pj::tf::kStaticTransformTimestamp)
                         : PJ::fromRaw(PJ::saturatingAdd(t.timestamp_ns, payload_stamp_shift));
    st.parent_frame = t.parent_frame_id;
    st.child_frame = t.child_frame_id;
    st.transform.t = glm::dvec3{t.translation.x, t.translation.y, t.translation.z};
    st.transform.q = glm::dquat{t.rotation.w, t.rotation.x, t.rotation.y, t.rotation.z};
    const PJ::Timepoint entry_time = is_static ? PJ::fromRaw(pj::tf::kStaticTransformTimestamp) : PJ::fromRaw(store_ts);
    const auto result = tf_buffer.setTransform(st, entry_time);
    if (result.has_value()) {
      ++stats.ingested;
      continue;
    }
    switch (result.error()) {
      case SetTransformError::kReparentConflict:
        ++stats.dropped_reparent;
        break;
      case SetTransformError::kSelfLoop:
        ++stats.dropped_self_loop;
        break;
      case SetTransformError::kInvalidFrameName:
      case SetTransformError::kInvalidRotation:
      case SetTransformError::kNonFiniteTranslation:
        ++stats.dropped_invalid;
        break;
    }
  }
}

void ingestEntry(
    PJ::Timestamp store_ts, const PJ::sdk::PayloadView& payload, PJ::Timestamp payload_stamp_shift,
    const PJ::SessionManager::ParserBinding& parser_binding, TransformBuffer& tf_buffer, IngestStats& stats) {
  // pj_runtime never depends on pj_scene3D, so this is not pj_scene3D's resolveObject().
  auto obj = decodeObjectEntry(parser_binding, PJ::sdk::BuiltinObjectType::kFrameTransforms, store_ts, payload);
  if (!obj.has_value()) {
    return;
  }
  const auto* ft = obj->get<PJ::sdk::FrameTransforms>();
  if (ft == nullptr) {
    return;
  }
  applyFrameTransforms(store_ts, *ft, payload_stamp_shift, tf_buffer, stats);
}

void warnDroppedEdges(const char* source, PJ::DatasetId dataset_id, const IngestStats& stats) {
  if (stats.dropped_reparent == 0 && stats.dropped_self_loop == 0 && stats.dropped_invalid == 0) {
    return;
  }
  qCWarning(lcTransformService) << source << dataset_id << ": dropped" << stats.dropped_reparent << "reparent-conflict,"
                                << stats.dropped_self_loop << "self-loop, and" << stats.dropped_invalid
                                << "invalid edge(s)";
}
}  // namespace

TransformService::TransformService(PJ::SessionManager& session, QObject* parent) : QObject(parent), session_(session) {}

TransformService::~TransformService() = default;

void TransformService::activateIngestTap() {
  Q_ASSERT(QThread::currentThread() == thread());
  if (tap_active_) {
    return;
  }
  auto claimed = session_.ingestTaps().claimExclusive(
      PJ::sdk::BuiltinObjectType::kFrameTransforms,
      [this](PJ::ObjectTopicId topic_id, PJ::DatasetId dataset_id, PJ::Timestamp store_ts, PJ::sdk::PayloadView bytes) {
        ingestTappedObject(topic_id, dataset_id, store_ts, std::move(bytes));
      });
  if (!claimed.has_value()) {
    qCWarning(lcTransformService) << "activateIngestTap:" << QString::fromStdString(claimed.error());
    return;
  }
  tap_lease_.emplace(std::move(*claimed));
  tap_active_ = true;
}

TransformService::BufferSlot& TransformService::slotFor(PJ::DatasetId dataset_id) {
  std::lock_guard lock(tap_mutex_);
  return transform_buffers_.try_emplace(dataset_id).first->second;
}

TransformService::BufferSlot* TransformService::findSlot(PJ::DatasetId dataset_id) {
  std::lock_guard lock(tap_mutex_);
  const auto it = transform_buffers_.find(dataset_id);
  return it != transform_buffers_.end() ? &it->second : nullptr;
}

std::shared_ptr<TransformBuffer> TransformService::ensureActiveLocked(BufferSlot& slot) {
  if (slot.active == nullptr) {
    slot.active = std::make_shared<TransformBuffer>(slot.cache_window);
  }
  return slot.active;
}

std::shared_ptr<TransformBuffer> TransformService::activeTapTargetLocked(BufferSlot& slot) {
  if (slot.staging != nullptr) {
    return slot.staging;
  }
  if (slot.paused != nullptr) {
    return slot.paused;
  }
  return ensureActiveLocked(slot);
}

std::shared_ptr<TransformBuffer> TransformService::transformBuffer(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  BufferSlot& slot = slotFor(dataset_id);
  std::lock_guard lock(slot.mutex);
  // Default to keeping the full history: ingestFrameTransformsForDataset() bulk-loads the entire dataset's TF up front,
  // so a rolling cache window would trim every dynamic edge to its last samples and make objects in dynamic frames
  // (e.g. a local costmap in `odom`) resolve only near the end of the timeline. Live-streaming datasets override this
  // with setLiveCacheWindow() to bound memory in step with the ObjectStore retention budget.
  return ensureActiveLocked(slot);
}

void TransformService::pauseDataset(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  if (!tap_active_) {
    return;
  }
  BufferSlot& slot = slotFor(dataset_id);
  std::lock_guard lock(slot.mutex);
  if (slot.paused == nullptr) {
    slot.paused = std::make_shared<TransformBuffer>(slot.cache_window);
    slot.paused->adoptStateOf(*ensureActiveLocked(slot));
  }
}

void TransformService::resumePausedDatasets() {
  Q_ASSERT(QThread::currentThread() == thread());
  std::vector<std::pair<PJ::DatasetId, BufferSlot*>> buffer_slots;
  {
    std::lock_guard lock(tap_mutex_);
    buffer_slots.reserve(transform_buffers_.size());
    for (auto& [dataset_id, slot] : transform_buffers_) {
      buffer_slots.emplace_back(dataset_id, &slot);
    }
  }
  struct Resumed {
    PJ::DatasetId dataset_id;
    std::shared_ptr<TransformBuffer> active;
    std::chrono::nanoseconds window;
  };
  std::vector<Resumed> resumed;
  std::vector<PJ::DatasetId> rebuilt;
  for (const auto& [dataset_id, slot] : buffer_slots) {
    // Under slot->mutex, so the routing switch and the adopt are one atomic step for the dataset's tap.
    std::lock_guard lock(slot->mutex);
    if (slot->paused == nullptr) {
      continue;
    }
    const std::shared_ptr<TransformBuffer> active = ensureActiveLocked(*slot);
    if (std::exchange(slot->paused_reseeded, false)) {
      rebuilt.push_back(dataset_id);
    } else {
      active->adoptStateOf(*slot->paused);
    }
    slot->paused.reset();
    resumed.push_back({dataset_id, active, slot->cache_window});
  }
  // Outside the slot lock, and once the paused buffer let go of the shared state, so the trim does not copy it while a
  // tap writer waits on the slot.
  for (const Resumed& dataset : resumed) {
    dataset.active->setCacheWindow(dataset.window);
    if (std::ranges::find(rebuilt, dataset.dataset_id) != rebuilt.end()) {
      rebuildFromStore(dataset.dataset_id);  // emits datasetTransformsReady
    } else {
      emit datasetTransformsReady(dataset.dataset_id);
    }
  }
}

void TransformService::dropPausedTransforms(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  BufferSlot* slot = findSlot(dataset_id);
  if (slot == nullptr) {
    return;
  }
  std::lock_guard lock(slot->mutex);
  slot->paused.reset();
  slot->paused_reseeded = false;
}

void TransformService::resetDrainState(PJ::DatasetId dataset_id) {
  PJ::ObjectStore& object_store = session_.objectStore();
  for (const auto& topic_id : object_store.listTopics(dataset_id)) {
    tf_cursors_.erase(topic_id.id);
    non_tf_topics_.erase(topic_id.id);
    tap_topics_.erase(topic_id.id);
  }
  std::erase_if(tf_cursors_, [&object_store](const auto& entry) {
    return object_store.descriptor(PJ::ObjectTopicId{entry.first}).topic_name.empty();
  });
  const auto removed = [&object_store](uint32_t key) {
    return object_store.descriptor(PJ::ObjectTopicId{key}).topic_name.empty();
  };
  std::erase_if(non_tf_topics_, removed);
  std::erase_if(tap_topics_, removed);
}

void TransformService::rebuildFromStore(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  {
    std::lock_guard lock(tap_mutex_);
    if (const auto it = transform_buffers_.find(dataset_id);
        it != transform_buffers_.end() && it->second.replacement_in_progress) {
      return;
    }
  }
  invalidateDataset(dataset_id);
  ingestFrameTransformsForDataset(dataset_id);
}

void TransformService::invalidateDataset(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  resetDrainState(dataset_id);
  BufferSlot* slot = findSlot(dataset_id);
  if (slot == nullptr) {
    return;
  }
  std::lock_guard lock(slot->mutex);
  slot->staging.reset();
  // A paused dataset stays paused (a merge rebuilds a paused stream's anchor): its tail starts over, and
  // ingestFrameTransformsForDataset seeds it from the rebuilt tree.
  if (slot->paused != nullptr) {
    slot->paused = std::make_shared<TransformBuffer>(slot->cache_window);
    slot->paused_reseeded = true;
  }
  slot->replacement_in_progress = false;
  ++slot->invalidation_generation;
  if (slot->active != nullptr) {
    // Clear under slot->mutex so an in-flight pre-clear tap cannot write after clear and a post-clear tap cannot be
    // wiped by clear. Keep the buffer, replace its state: 3D docks hold this buffer by shared_ptr, so swapping the map
    // entry would leave them rendering a stale orphan.
    slot->active->clear();
  }
}

void TransformService::setLiveCacheWindow(PJ::DatasetId dataset_id, std::chrono::nanoseconds window) {
  Q_ASSERT(QThread::currentThread() == thread());
  std::shared_ptr<TransformBuffer> active;
  std::shared_ptr<TransformBuffer> staging;
  std::shared_ptr<TransformBuffer> paused;
  {
    BufferSlot& slot = slotFor(dataset_id);
    std::lock_guard lock(slot.mutex);
    slot.cache_window = window;
    active = ensureActiveLocked(slot);
    staging = slot.staging;
    paused = slot.paused;
  }
  // While paused the active buffer stays as the pause found it; the resume applies the window to it.
  if (paused == nullptr) {
    active->setCacheWindow(window);
  } else {
    paused->setCacheWindow(window);
  }
  if (staging != nullptr) {
    staging->setCacheWindow(window);
  }
}

void TransformService::invalidateAll() {
  Q_ASSERT(QThread::currentThread() == thread());
  tf_cursors_.clear();
  non_tf_topics_.clear();
  tap_topics_.clear();
  std::vector<BufferSlot*> buffer_slots;
  {
    std::lock_guard lock(tap_mutex_);
    buffer_slots.reserve(transform_buffers_.size());
    for (auto& [dataset_id, slot] : transform_buffers_) {
      (void)dataset_id;
      buffer_slots.push_back(&slot);
    }
  }
  for (BufferSlot* slot : buffer_slots) {
    std::lock_guard lock(slot->mutex);
    if (slot->active != nullptr) {
      slot->active->clear();
    }
    slot->staging.reset();
    slot->paused.reset();
    slot->paused_reseeded = false;
    slot->replacement_in_progress = false;
    ++slot->invalidation_generation;
  }
}

void TransformService::beginReplacingLoad(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  BufferSlot& slot = slotFor(dataset_id);
  std::lock_guard lock(slot.mutex);
  slot.replacement_in_progress = true;
  if (!tap_active_) {
    return;
  }
  (void)ensureActiveLocked(slot);
  slot.staging = std::make_shared<TransformBuffer>(slot.cache_window);
}

void TransformService::commitReplacingLoad(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  if (!tap_active_) {
    {
      BufferSlot& slot = slotFor(dataset_id);
      std::lock_guard lock(slot.mutex);
      slot.replacement_in_progress = false;
    }
    rebuildFromStore(dataset_id);
    return;
  }
  {
    BufferSlot& slot = slotFor(dataset_id);
    std::lock_guard lock(slot.mutex);
    if (slot.staging != nullptr) {
      // Keep the active buffer, the one docks and layers hold, and give it the
      // staged state; dropping the staging buffer leaves that state unshared.
      ensureActiveLocked(slot)->adoptStateOf(*slot.staging);
      slot.staging.reset();
    }
    slot.replacement_in_progress = false;
  }
  resetDrainState(dataset_id);
  emit datasetTransformsReady(dataset_id);
}

void TransformService::abortReplacingLoad(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  BufferSlot* slot = findSlot(dataset_id);
  if (slot == nullptr) {
    return;
  }
  {
    std::lock_guard lock(slot->mutex);
    if (!slot->replacement_in_progress) {
      return;
    }
    slot->replacement_in_progress = false;
    if (tap_active_) {
      slot->staging.reset();
      return;
    }
  }
  rebuildFromStore(dataset_id);
}

void TransformService::ingestFrameTransformsForDataset(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  if (tap_active_) {
    // Explicit rebuilds (the dataset merge) discard tap state and cold-drain the durable store closures.
    resetDrainState(dataset_id);
    BufferSlot& slot = slotFor(dataset_id);
    std::lock_guard lock(slot.mutex);
    ensureActiveLocked(slot)->clear();
    ++slot.invalidation_generation;
  }
  // Bulk path: every cursor starts at the invalid (begin-of-history) UID, so
  // this ingests the whole history in one pass (file load); ingestNewerThanCursor
  // creates the buffer. datasetTransformsReady tells 3D docks the tree is ready.
  ingestNewerThanCursor(dataset_id, /*skip_parser_backed=*/false);
  {
    BufferSlot& slot = slotFor(dataset_id);
    std::lock_guard lock(slot.mutex);
    if (slot.paused != nullptr) {
      // The rebuild wrote the active buffer; a paused dataset's tail continues from it. The TF tapped since the pause
      // began sits in the paused store, which the drain never reads: the resume rebuilds it (`paused_reseeded`).
      slot.paused->adoptStateOf(*ensureActiveLocked(slot));
    }
  }
  emit datasetTransformsReady(dataset_id);
}

void TransformService::publishTransforms(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  {
    std::lock_guard lock(tap_mutex_);
    if (const auto it = transform_buffers_.find(dataset_id);
        it != transform_buffers_.end() && it->second.replacement_in_progress) {
      return;
    }
  }
  (void)ingestNewTransforms(dataset_id);
  emit datasetTransformsReady(dataset_id);
}

bool TransformService::ingestNewTransforms(PJ::DatasetId dataset_id) {
  Q_ASSERT(QThread::currentThread() == thread());
  // With the tap active, parser-backed topics reach the buffer through it. A topic with no parser binding (objects a
  // toolbox pushed straight into the store) never passes the tap, so it is still drained by cursor.
  return ingestNewerThanCursor(dataset_id, /*skip_parser_backed=*/tap_active_);
}

std::shared_ptr<const pj::tf::TransformSnapshot> TransformService::snapshot(PJ::DatasetId dataset_id) {
  const std::shared_ptr<TransformBuffer> buffer = transformBuffer(dataset_id);
  std::weak_ptr<const pj::tf::TransformSnapshot>& cached = snapshots_[dataset_id];
  // lock() revives a state without the buffer's lock, and a tap write that counted
  // no other owner may be changing it in place right now. Reading the buffer's
  // revision takes its shared lock, which waits for that write and makes every
  // later one copy: only then is the revived state safe to read.
  const std::shared_ptr<const pj::tf::TransformSnapshot> hit = cached.lock();
  const uint64_t current_revision = buffer->revision();
  // Revisions are unique across buffers, so a match is never a replaced state.
  if (hit != nullptr && hit->revision() == current_revision) {
    return hit;
  }
  std::shared_ptr<const pj::tf::TransformSnapshot> fresh = buffer->snapshot();
  cached = fresh;
  return fresh;
}

void TransformService::ingestTappedObject(
    PJ::ObjectTopicId topic_id, PJ::DatasetId dataset_id, PJ::Timestamp store_ts, PJ::sdk::PayloadView bytes) {
  if (bytes.bytes.empty()) {
    return;
  }
  // Capture the dataset's invalidation generation before acquiring any parser lock or decoding, so an invalidation
  // that runs while this tap is blocked on parsing or mid-decode discards its pre-clear edges before they touch the
  // buffer.
  BufferSlot& slot = slotFor(dataset_id);
  uint64_t start_invalidation_gen = 0;
  {
    std::lock_guard lock(slot.mutex);
    start_invalidation_gen = slot.invalidation_generation;
  }

  const auto parser_binding = session_.parserBindingForObjectTopic(topic_id);
  auto obj = decodeObjectEntry(parser_binding, PJ::sdk::BuiltinObjectType::kFrameTransforms, store_ts, bytes);
  if (!obj.has_value()) {
    return;
  }
  const auto* ft = obj->get<PJ::sdk::FrameTransforms>();
  if (ft == nullptr) {
    return;
  }

  IngestStats stats;
  {
    // Serialize target lookup and edge application against pause/resume/reload/invalidation for this dataset.
    std::lock_guard lock(slot.mutex);
    if (slot.invalidation_generation != start_invalidation_gen) {
      return;
    }
    const std::shared_ptr<TransformBuffer> target = activeTapTargetLocked(slot);
    applyFrameTransforms(store_ts, *ft, /*payload_stamp_shift=*/0, *target, stats);
  }

  warnDroppedEdges("ingest tap", dataset_id, stats);
}

bool TransformService::ingestNewerThanCursor(PJ::DatasetId dataset_id, bool skip_parser_backed) {
  Q_ASSERT(QThread::currentThread() == thread());
  PJ::ObjectStore& object_store = session_.objectStore();
  auto tf_buffer = transformBuffer(dataset_id);
  IngestStats stats;

  for (const auto& topic_id : object_store.listTopics(dataset_id)) {
    const uint32_t key = topic_id.id;
    if (non_tf_topics_.contains(key)) {
      continue;  // already classified as not-a-TF topic; never re-probe it
    }
    if (skip_parser_backed && tap_topics_.contains(key)) {
      continue;  // delivered by the ingest tap
    }
    const auto count = object_store.entryCount(topic_id);
    if (count == 0) {
      continue;  // nothing to classify/ingest yet; retry on a later tick
    }
    const auto parser_binding = session_.parserBindingForObjectTopic(topic_id);
    if (skip_parser_backed && parser_binding) {
      tap_topics_.insert(key);
      continue;
    }

    auto cursor_it = tf_cursors_.find(key);
    if (cursor_it == tf_cursors_.end()) {
      // Classify the topic's object type exactly once and cache the verdict (a TF cursor, or non_tf_topics_), so a big
      // non-TF topic is not re-classified every tick.
      if (!parser_binding) {
        // Parser-less topic: its bytes are a serialized canonical object, so the topic's builtin_object_type metadata
        // is authoritative: classify by metadata, no decode (a data-source/toolbox canonical producer).
        const PJ::sdk::BuiltinObjectType type = objectTypeFromMetadata(object_store.descriptor(topic_id).metadata_json);
        if (type == PJ::sdk::BuiltinObjectType::kNone) {
          continue;  // not classifiable yet (e.g. a parser topic mid-bind) — retry next tick
        }
        if (type != PJ::sdk::BuiltinObjectType::kFrameTransforms) {
          non_tf_topics_.insert(key);  // a canonical non-TF object: settled, never re-probe
          continue;
        }
      } else {
        // Parser-backed topic: the parser, not the metadata, determines the type, so probe its newest entry's decoded
        // type once (the newest, not index 0, stays valid after streaming evicts the front). A fetch_failed newest
        // entry is PERMANENTLY unresolvable: retrying it every tick would re-run a failing re-read forever and starve
        // the topic's healthy older edges of classification, so walk back a few entries to find one that resolves.
        std::optional<PJ::ResolvedObjectEntry> probe;
        constexpr std::size_t kMaxProbeWalkback = 8;
        for (std::size_t back = 0; back < std::min(count, kMaxProbeWalkback); ++back) {
          auto candidate = object_store.at(topic_id, count - 1 - back);
          if (candidate.has_value() && candidate->fetch_failed) {
            continue;  // permanent failure: never re-probe this entry
          }
          probe = std::move(candidate);
          break;
        }
        if (!probe.has_value() || probe->payload.bytes.empty()) {
          continue;  // can't classify yet; retry next tick
        }
        auto probe_obj = parseLocked(parser_binding, probe->timestamp, probe->payload);
        if (!probe_obj.has_value()) {
          // Parse FAILED (transient corruption, a parser that failed this tick): do NOT blacklist the topic; one bad
          // newest message must not permanently suppress TF ingest. Retry next tick.
          continue;
        }
        if (PJ::sdk::typeOf(probe_obj->object) != PJ::sdk::BuiltinObjectType::kFrameTransforms) {
          non_tf_topics_.insert(key);  // parsed cleanly as a different type: settled, never re-probe
          continue;
        }
      }
      // Classified as TF by either path: open a cursor and start ingesting.
      cursor_it = tf_cursors_.try_emplace(key).first;
    }

    // Drains every edge that arrived since the cursor, in arrival order, into the time-indexed TF buffer. Arrival order
    // (not a time window) is required: a late out-of-order edge (older stamp, newest UID) must still be ingested, and
    // the buffer places it at its own time. drainNewSince is eviction-safe and advances the cursor past every entry
    // (even one evicted before it resolves), so nothing is ingested twice or skipped.
    TfCursor& cursor = cursor_it->second;
    for (const auto& entry : object_store.drainNewSince(topic_id, cursor.last_ingested)) {
      if (entry.fetch_failed) {
        ++stats.failed_fetch;
        continue;
      }
      if (entry.payload.bytes.empty()) {
        continue;
      }
      ingestEntry(entry.timestamp, entry.payload, entry.payload_stamp_shift, parser_binding, *tf_buffer, stats);
    }
  }

  warnDroppedEdges("ingestNewerThanCursor", dataset_id, stats);
  if (stats.failed_fetch != 0) {
    qCWarning(lcTransformService) << "ingestNewerThanCursor" << dataset_id << ":" << stats.failed_fetch
                                  << "transform message(s) LOST: lazy re-read failed (source file truncated,"
                                  << "replaced, or corrupt)";
  }
  return stats.ingested != 0;
}

}  // namespace PJ
