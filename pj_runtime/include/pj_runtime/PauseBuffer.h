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
  /// The datasets whose paused rows or entries the flush merged into the primary, each once.
  std::vector<DatasetId> datasets;
  /// Empty on success; otherwise why a store refused the merge. A refused store changes neither side, so its paused
  /// rows stay in the buffer.
  QString error;
};

// The streaming pause buffer: a DataEngine and an ObjectStore that receive every stream's writes while the pause holds
// the primary stores (SessionManager's, what the views read) still, and the TF hand-off around them. Its datasets and
// time domains carry the primary's ids (mirrorDataset forces them), and DataSourceRuntimeHost registers each topic on
// both sides, so the flush matches topics by dataset and name with no translation.
//
// It keeps its own invariant: it holds nothing the primary lacks. Before each flush and each mirror it drops the
// datasets the primary no longer lists (or a merge consumed) and the paused topics holding rows with no topic of the
// same dataset and name in the primary, so a remover that forgets the buffer costs only its own paused rows, never
// another stream's merge. A remover still calls removeDataset to free them at once; violations() reports them until
// then.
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
  // dataset or an id is taken; then nothing is mirrored and the caller discards the dataset.
  [[nodiscard]] Status mirrorDataset(DatasetId dataset_id);

  // Points `host`'s write targets at this buffer while `paused`, at the primary otherwise. Pausing freezes the
  // dataset's TF first, so no push that already writes here still reaches the TF the 3D views read.
  void applyWriteTargets(DataSourceRuntimeHost& host, bool paused);

  // Moves every paused row and entry into the primary, then hands the paused TF back (TransformService::
  // resumePausedDatasets). Call after every host targets the primary again (applyWriteTargets(host, false)), so no
  // push lands here during the move. Registrations stay, so the next pause does not re-mirror.
  [[nodiscard]] PauseFlushResult flushInto();

  // Drops what `dataset_id` holds here, its paused TF included. Idempotent.
  void removeDataset(DatasetId dataset_id);

  // Trims `dataset_id`'s paused rows to `window_ns`, as a stream's tick trims the store it writes.
  void enforceRetention(Timestamp window_ns, DatasetId dataset_id);

  // The runtime audit (pj_app RuntimeAudit.h): one line per paused topic holding rows or entries with no topic of the
  // same dataset and name in the primary; empty when consistent. Empty paused topics are skipped: a stream worker
  // registers a paused topic before its primary twin, so one can be caught between the two; rows come after both.
  [[nodiscard]] QStringList violations() const;

 private:
  // Drops what the primary no longer has (see the class comment).
  void reconcile();

  SessionManager& session_;
  std::unique_ptr<ObjectStore> object_store_;
  std::unique_ptr<DataEngine> data_engine_;
};

}  // namespace PJ
