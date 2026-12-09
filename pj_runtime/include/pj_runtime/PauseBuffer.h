#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QString>
#include <QStringList>
#include <memory>
#include <vector>

#include "pj_base/expected.hpp"
#include "pj_base/types.hpp"

namespace PJ {

class DataEngine;
class DataSourceRuntimeHost;
class ObjectStore;
class SessionManager;

struct PauseFlushResult {
  /// The datasets whose paused rows or entries reached the primary, each once. A store that refused contributes none.
  std::vector<DatasetId> datasets;
  /// Empty on success; otherwise why a store refused the merge. A refused store changes neither side, so its paused
  /// rows stay in the buffer.
  QString error;
};

// The streaming pause buffer: a DataEngine and an ObjectStore that receive every stream's writes while the pause holds
// the primary stores (SessionManager's, what the views read) still, and the TF hand-off around them. Its datasets and
// time domains carry the primary's ids (mirrorDataset forces them), and DataSourceRuntimeHost registers each scalar
// topic and object topic (parser-bound or through pj.source_object_write.v1) on both sides, primary first, so the
// flush matches topics by dataset and name with no translation.
//
// It keeps its own invariant: it holds nothing the primary lacks. dropOrphans drops the datasets the primary no longer
// lists (or a merge consumed) and the paused topics with no topic of the same dataset, name and storage kind in the
// primary; DataEngine::flushTo and ObjectStore::flushTo refuse as a whole when one topic has no destination, so an
// orphan left behind would cost every stream's merge. It runs before each flush and each mirror, and its owner runs it
// when the primary loses a dataset or an object topic.
//
// Lifetime: every DataSourceRuntimeHost built on dataEngine()/objectStore() keeps raw pointers to them and its worker
// writes through them, so the owner destroys this only after every such host's worker is joined and the host gone.
// The SessionManager outlives it. Threading: every method on the GUI thread; the stores are written by stream workers
// under their own locks.
class PauseBuffer {
 public:
  explicit PauseBuffer(SessionManager& session);
  ~PauseBuffer();

  PauseBuffer(const PauseBuffer&) = delete;
  PauseBuffer& operator=(const PauseBuffer&) = delete;

  [[nodiscard]] DataEngine& dataEngine() noexcept {
    return *data_engine_;
  }
  [[nodiscard]] ObjectStore& objectStore() noexcept {
    return *object_store_;
  }

  // Mirrors primary dataset `dataset_id` and its time domain with the same ids. Fails when the primary has no such
  // dataset or an id is taken; the caller then discards the dataset. A time domain mirrored before the dataset failed
  // stays, as the primary's do.
  [[nodiscard]] Status mirrorDataset(DatasetId dataset_id);

  // Points `host`'s write targets at this buffer while `paused`, at the primary otherwise. Pausing freezes the
  // dataset's TF first, so no push that already writes here still reaches the TF the 3D views read.
  void applyWriteTargets(DataSourceRuntimeHost& host, bool paused);

  // Moves every paused row and entry into the primary, then hands the paused TF back (TransformService::
  // resumePausedDatasets). Call after every host targets the primary again (applyWriteTargets(host, false)). Scalar
  // writes take the engine lock the move holds, so none lands mid-move; an object push already running when the
  // target swapped can still finish here, after the move. Registrations stay, so the next pause does not re-mirror.
  [[nodiscard]] PauseFlushResult flushInto();

  // Drops what `dataset_id` holds here, its paused TF included. Idempotent.
  void removeDataset(DatasetId dataset_id);

  // Clears `dataset_id`'s buffered scalar chunks and object entries in place, keeping its mirrored dataset and topic
  // registrations in lockstep with the primary so resumed writes keep matching. Idempotent.
  void clearDatasetData(DatasetId dataset_id);

  // Drops what the primary no longer has (see the class comment), except the datasets in `in_use` whose primary
  // dataset is gone: a stream still writing into one is stopped by its owner first, which then drops it.
  void dropOrphans(const std::vector<DatasetId>& in_use = {});

  // Trims `dataset_id`'s paused rows to `window_ns`, as a stream's tick trims the store it writes.
  void enforceRetention(Timestamp window_ns, DatasetId dataset_id);

  // The runtime audit (pj_app RuntimeAudit.h): one line per paused topic holding rows or entries with no twin in the
  // primary (same dataset, name and storage kind); empty when consistent. An empty orphan is not reported: it costs
  // nothing until a push lands in it, and dropOrphans drops it too.
  [[nodiscard]] QStringList violations() const;

 private:
  SessionManager& session_;
  std::unique_ptr<ObjectStore> object_store_;
  std::unique_ptr<DataEngine> data_engine_;
};

}  // namespace PJ
