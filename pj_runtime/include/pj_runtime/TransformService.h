#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QObject>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <unordered_set>

#include "pj_base/types.hpp"
#include "pj_datastore/sequential_uid.hpp"
#include "pj_runtime/ObjectIngestTap.h"

namespace pj::tf {
class TransformBuffer;
class TransformSnapshot;
}  // namespace pj::tf

namespace PJ {

class SessionManager;

// Owns the per-dataset TF buffers and the load-time TF ingest.
//
// Ownership follows the data's life cycle, which is the runtime's: the tree is built from a topic at load, rebuilt
// after a dataset merge, cleared on reload and trimmed by streaming retention. The service reaches the data through
// SessionManager's neutral surface only (ingestTaps(), objectStore(), parserBindingForObjectTopic()); pj_runtime never
// depends on pj_scene3D.
//
// One active TransformBuffer per dataset is shared by every attached 3D dock and its layers and stays the same object
// for the dataset's lifetime: invalidation, the merge rebuild and a reload commit replace its state, never the buffer,
// so no holder needs to rebind. An in-place reload may also own one private staging generation. What the buffer
// guarantees its readers: pj_scene3D/docs/ARCHITECTURE.md "TF buffer contract".
//
// THREADING: public methods run on the GUI thread. The registered ingest-tap
// callback is the sole worker-thread entry point; map lookup uses tap_mutex_
// and per-dataset routing/lifecycle transitions serialize under each slot's
// mutex, while TransformBuffer provides its own reader/writer lock.
class TransformService : public QObject {
  Q_OBJECT
 public:
  explicit TransformService(PJ::SessionManager& session, QObject* parent = nullptr);
  ~TransformService() override;

  TransformService(const TransformService&) = delete;
  TransformService& operator=(const TransformService&) = delete;

  /// Claims the FrameTransforms ingest tap. Call once during application wiring,
  /// after construction and before any runtime host is created.
  void activateIngestTap();

  // Returns the dataset's TransformBuffer, lazily creating it on first access.
  // The buffer is thread-safe for concurrent ingest writes + render reads.
  [[nodiscard]] std::shared_ptr<pj::tf::TransformBuffer> transformBuffer(PJ::DatasetId dataset_id);

  // Explicit ObjectStore rebuild used after a destructive dataset merge. With the tap active it clears the active
  // buffer and cursor state, then cold-drains the whole history so payload_stamp_shift is applied; without it, the
  // incremental UID cursor path. Always emits datasetTransformsReady. GUI-thread only; synchronous, blocking the caller
  // for the whole TF history.
  void ingestFrameTransformsForDataset(PJ::DatasetId dataset_id);

  /// Drains the store entries the tap does not feed (every topic without the tap; with it, the topics no parser
  /// binds), then signals docks. SessionManager::publishDatasetRows calls it after each row publication.
  void publishTransforms(PJ::DatasetId dataset_id);

  // Bounds the dataset's TransformBuffer to a rolling cache window so a live-streaming session does not retain every TF
  // sample forever: trims per edge to (newest stamp - `window`) but always keeps each edge's last sample, so static /
  // once-published frames stay resolvable. File loads never call this and keep the buffer's kKeepAll default (see
  // transformBuffer). Cheap to re-issue when the retention budget changes; GUI-thread only.
  void setLiveCacheWindow(PJ::DatasetId dataset_id, std::chrono::nanoseconds window);

  // Forgets a dataset's TF state so the next ingest re-reads the store: drops the per-topic ingest cursors and non-TF
  // classifications and empties the existing TransformBuffer (clear() replaces its state: 3D docks keep the buffer
  // they hold and see the reset, snapshots keep the state they captured). Call when the dataset's object topics no
  // longer hold the data the buffer was built from: dataset removal, eviction, or the explicit merge rebuild.
  void invalidateDataset(PJ::DatasetId dataset_id);

  // invalidateDataset() over every known dataset, paired with SessionManager::clearAllObjects() at the shell's wipe
  // sites.
  void invalidateAll();

  // Streaming pause, as the stores have it: from pauseDataset() the tap writes the dataset's transforms into a paused
  // buffer seeded from the active one (O(1), copy on first write), so the active buffer every 3D dock and layer holds
  // stops changing; retention trims only the paused buffer. resumePausedDatasets() gives each active buffer its paused
  // state (keeping its identity), applies its cache window and emits datasetTransformsReady; call it after the stores'
  // flush and before the resume's ingest announcement, so the docks' live tick finds the merged tree.
  // dropPausedTransforms() discards a paused buffer, with the stream's paused rows. An invalidation keeps a paused
  // dataset paused with an empty tail, which ingestFrameTransformsForDataset seeds from its rebuild; that tail misses
  // what the tap delivered before the invalidation, so the resume rebuilds such a dataset from the primary store, which
  // the flush has just filled with the paused rows. Only
  // with the tap active: without it, TF comes from the primary store, which the pause already freezes. GUI thread.
  void pauseDataset(PJ::DatasetId dataset_id);
  void resumePausedDatasets();
  void dropPausedTransforms(PJ::DatasetId dataset_id);

  /// Starts an in-place reload generation without disturbing the active buffer.
  /// A repeated begin discards the unfinished staging generation and starts fresh.
  void beginReplacingLoad(PJ::DatasetId dataset_id);

  /// Publishes the completed reload generation and notifies docks: the active
  /// buffer adopts the staging buffer's state in O(1) (TransformBuffer::adoptStateOf)
  /// and keeps its identity, so every holder sees the reload. Call it after the
  /// generation's writer finished: a later write to the staging buffer is lost.
  void commitReplacingLoad(PJ::DatasetId dataset_id);

  /// Discards a failed tap generation without touching the prior active buffer.
  /// An inactive-tap service rebuilds from the restored ObjectStore history.
  void abortReplacingLoad(PJ::DatasetId dataset_id);

  // Incremental, UID-keyed ObjectStore ingest. With the tap active the pushing worker already updated the buffer for
  // every parser-backed topic, so only topics without a parser binding (objects written straight into the store, e.g.
  // by a toolbox) are drained. GUI-thread only.
  //
  // The bool reports whether THIS call applied any transforms, NOT a reliable "something changed" signal for repaint
  // gating: the per-topic cursor is shared across sibling docks, so a sibling tick may have advanced it already and
  // this call returns false while the buffer changed. Live followers gate repaint on TransformBuffer::revision().
  bool ingestNewTransforms(PJ::DatasetId dataset_id);

  // The dataset's TF as an immutable snapshot (pj_tf's TransformSnapshot), what scripts read: never changed by later
  // ingest, retention, reload, merge, invalidation or removal; a later call sees those. Calls at one revision return
  // the same object while any caller still holds it. O(1), no copy: the buffer copies its state on its next write
  // instead. Creates the buffer like transformBuffer(), so never null. GUI-thread only; the returned snapshot may be
  // read from any thread without a lock.
  // CONSUMER RULE: while the dataset's TF ingest is active (a first file load writes the active buffer directly,
  // streaming never stops), every write after a new snapshot copies the whole, growing state under the buffer's write
  // lock, which renders wait on (up to 72 ms / 648 MB per copy for a 1 h file). Take a new snapshot there no faster
  // than the brake rate, or wait for the ingest to end, rather than whenever the revision moves.
  [[nodiscard]] std::shared_ptr<const pj::tf::TransformSnapshot> snapshot(PJ::DatasetId dataset_id);

  // Rebuilds `dataset_id`'s active buffer from its durable ObjectStore entries, dropping any removed or overwritten
  // frames. GUI-thread only.
  void rebuildFromStore(PJ::DatasetId dataset_id);

 signals:
  // Emitted after a progressive publication, completed load generation, or
  // explicit rebuild so docks refresh what they derived from the dataset's TF.
  void datasetTransformsReady(PJ::DatasetId dataset_id);

 private:
  // For every TF topic, drain entries since the per-topic UID cursor and ingest
  // them. `skip_parser_backed` leaves the topics the ingest tap already delivers. GUI-thread only. Returns true if any
  // transform was applied.
  bool ingestNewerThanCursor(PJ::DatasetId dataset_id, bool skip_parser_backed);

  // Worker-thread callback registered by activateIngestTap. Parser bindings are
  // resolved per call, and no payload bytes survive its return.
  void ingestTappedObject(
      PJ::ObjectTopicId topic_id, PJ::DatasetId dataset_id, PJ::Timestamp store_ts, PJ::sdk::PayloadView bytes);

  // Drops only the drain cursor/classification state for one dataset.
  void resetDrainState(PJ::DatasetId dataset_id);

  // Per-topic ingest cursor: the SequentialUID of the last entry drained into the buffer. UIDs are stable across
  // front-eviction and per-topic SPARSE (allocation is process-global), so the next tick resumes strictly forward via
  // ObjectStore::drainNewSince(cursor), never by incrementing the value: a concurrent front-eviction cannot move a
  // not-yet-ingested entry below the cursor, and UIDs stay unique when timestamps tie (a timestamp cursor would skip
  // those). An invalid (default) UID means "ingest from the first retained entry", the bulk file-load start. An entry
  // evicted before its UID is reached is unrecoverable by design: the store no longer holds it.
  struct TfCursor {
    PJ::SequentialUID last_ingested;
  };

  struct BufferSlot {
    /// Serializes tap writes against lifecycle transitions (pause, resume, reload, invalidation) for this dataset.
    /// Lock order: never acquire tap_mutex_ or parser locks while holding slot.mutex; TransformBuffer's internal lock
    /// is strictly below slot.mutex.
    std::mutex mutex;
    std::shared_ptr<pj::tf::TransformBuffer> active;
    std::shared_ptr<pj::tf::TransformBuffer> staging;
    std::shared_ptr<pj::tf::TransformBuffer> paused;  ///< the tap's target during a streaming pause
    bool paused_reseeded = false;  ///< an invalidation re-seeded `paused`: the resume rebuilds instead of adopting it
    /// Bumped under slot.mutex by invalidateDataset/invalidateAll/explicit rebuild: an in-flight pre-clear tap that
    /// captured an earlier generation before decoding aborts instead of writing pre-clear edges into the fresh buffer.
    uint64_t invalidation_generation = 0;
    std::chrono::nanoseconds cache_window = std::chrono::nanoseconds::max();
    bool replacement_in_progress = false;
  };

  // Look up (creating if absent) or find a dataset's slot under tap_mutex_. Entries are never erased while the
  // service lives, so the returned reference/pointer stays valid after tap_mutex_ is released.
  [[nodiscard]] BufferSlot& slotFor(PJ::DatasetId dataset_id);
  [[nodiscard]] BufferSlot* findSlot(PJ::DatasetId dataset_id);

  // Returns the active buffer, creating it from the slot policy. Caller holds slot.mutex.
  [[nodiscard]] std::shared_ptr<pj::tf::TransformBuffer> ensureActiveLocked(BufferSlot& slot);

  // Returns the staging, paused or active target for the worker tap, creating a
  // kKeepAll active buffer on first use. Caller holds slot.mutex.
  [[nodiscard]] std::shared_ptr<pj::tf::TransformBuffer> activeTapTargetLocked(BufferSlot& slot);

  PJ::SessionManager& session_;
  mutable std::mutex tap_mutex_;
  // Active/staging routing and cache-window policy shared with the worker tap.
  std::unordered_map<PJ::DatasetId, BufferSlot> transform_buffers_;
  // Per-topic ingest cursors (keyed by ObjectTopicId::id). A topic present here
  // is a known FrameTransforms topic. Topics proven NOT to be TF go into
  // non_tf_topics_ so they are classified (parsed) at most once instead of every
  // streaming tick.
  std::unordered_map<uint32_t, TfCursor> tf_cursors_;
  std::unordered_set<uint32_t> non_tf_topics_;
  // Topics found with a parser binding while the tap is active: the tap feeds them, so the incremental drain skips them
  // without taking the store and binding locks again. Cleared with non_tf_topics_, since a reload rebinds parsers.
  std::unordered_set<uint32_t> tap_topics_;
  std::optional<PJ::ObjectIngestTapRegistry::TapLease> tap_lease_;
  bool tap_active_ = false;
  // snapshot()'s last answer per dataset, reused while its revision is current (a
  // write that changed nothing still copies the buffer's state). Weak, so the
  // service never keeps a state alive that no caller holds. GUI-thread only.
  std::unordered_map<PJ::DatasetId, std::weak_ptr<const pj::tf::TransformSnapshot>> snapshots_;
};

}  // namespace PJ
