// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_runtime/ToolboxRuntimeHost.h"

#include <QMetaObject>
#include <algorithm>
#include <chrono>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "pj_base/sdk/plugin_data_api.hpp"
#include "pj_base/sdk/service_traits.hpp"
#include "pj_base/sdk/toolbox_plugin_base.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_plugins/host/message_parser_handle.hpp"
#include "pj_plugins/host/service_registry_builder.hpp"
#include "pj_runtime/CatalogModel.h"  // objectTypeFromMetadata
#include "pj_runtime/DataSourceRuntimeHost.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/ServiceRegistration.h"
#ifndef __EMSCRIPTEN__
#include "pj_runtime/SourceCaptureService.h"
#endif

namespace PJ {

namespace {

// The datasets of the `topics` whose builtin object type is kFrameTransforms, each once. A topic removed since its
// push has an empty descriptor and is skipped.
std::vector<DatasetId> datasetsWithTransforms(const ObjectStore& store, const std::vector<ObjectTopicId>& topics) {
  std::vector<DatasetId> datasets;
  for (const ObjectTopicId topic : topics) {
    const ObjectTopicDescriptor descriptor = store.descriptor(topic);
    if (descriptor.topic_name.empty() ||
        objectTypeFromMetadata(descriptor.metadata_json) != sdk::BuiltinObjectType::kFrameTransforms) {
      continue;
    }
    if (std::find(datasets.begin(), datasets.end(), descriptor.dataset_id) == datasets.end()) {
      datasets.push_back(descriptor.dataset_id);
    }
  }
  return datasets;
}

}  // namespace

// Holds the armed capture of one parser-ingest context. Empty on wasm, where
// SourceCaptureService does not exist and captures_ simply stays empty.
struct ToolboxRuntimeHost::CaptureSlot {
#ifndef __EMSCRIPTEN__
  std::unique_ptr<SourceCaptureService::Capture> capture;
#endif
};

void ToolboxRuntimeHost::abortCapture(std::unique_ptr<CaptureSlot> slot) {
  // ~Capture unhooks the host, wakes any blocked producer and aborts the
  // cache transaction — the whole discard/teardown semantic.
  slot.reset();
}

void ToolboxRuntimeHost::finalizeCapture(
    uint32_t data_source_id, std::unique_ptr<CaptureSlot> slot, DataSourceRuntimeHost& host) {
#ifdef __EMSCRIPTEN__
  static_cast<void>(data_source_id);
  static_cast<void>(slot);
  static_cast<void>(host);
#else
  if (slot == nullptr || slot->capture == nullptr || parser_ingest_deps_.capture_service == nullptr) {
    return;
  }
  SourceCaptureService& service = *parser_ingest_deps_.capture_service;
  // A host-side stop is a cancellation the capture may not have observed
  // (the hook only wakes producers); release itself is the commit.
  const bool cancelled = host.stopRequested();
  auto result = service.finalize(std::move(slot->capture), /*transaction_committed=*/true, cancelled);
  if (result.published) {
    // Budget enforcement rides the publish, on this (plugin worker) thread —
    // never the GUI thread, and the store never evicts pinned artifacts.
    static_cast<void>(service.store().cleanup());
  }
  // Record-worthiness is independent of publication: an attached descriptor
  // with a clean COMPLETED terminal can re-obtain the dataset even when the
  // capture itself was refused (e.g. pure-lazy holes).
  const auto descriptor = host.sourceRecordDescriptor();
  const auto completion = host.ingestCompletion();
  const bool record_worthy = descriptor.has_value() && completion.has_value() &&
                             completion->outcome == sdk::IngestOutcome::kCompleted &&
                             host.captureVetoReason().empty() && !cancelled;
  if (record_worthy && parser_ingest_deps_.on_capture_finalized) {
    const std::string& provider = parser_ingest_deps_.capture_provider_id;
    parser_ingest_deps_.on_capture_finalized(
        static_cast<DatasetId>(data_source_id), provider, *descriptor, sourceCacheIdentityDigest(provider, *descriptor),
        result.published, result.reason, result.artifact.has_value() ? result.artifact->path : std::filesystem::path{});
  }
  // result.artifact's pin drops here: the ingested dataset is eager and does
  // not read the artifact, so nothing needs it kept beyond the publish.
#endif
}

ToolboxRuntimeHost::ToolboxRuntimeHost(
    DataEngine& engine, ObjectStore& object_store, sdk::SettingsBackend& settings, Callbacks callbacks)
    : ToolboxRuntimeHost(engine, object_store, settings, std::move(callbacks), ParserIngestDeps{}) {}

ToolboxRuntimeHost::ToolboxRuntimeHost(
    DataEngine& engine, ObjectStore& object_store, sdk::SettingsBackend& settings, Callbacks callbacks,
    ParserIngestDeps parser_ingest)
    : write_host_(engine, object_store),
      read_host_(object_store),
      settings_host_(settings),
      callbacks_(std::move(callbacks)),
      engine_(engine),
      object_store_(object_store),
      parser_ingest_deps_(std::move(parser_ingest)),
      runtime_vtable_{
          PJ_TOOLBOX_PLUGIN_PROTOCOL_VERSION,         sizeof(PJ_toolbox_runtime_host_vtable_t),
          &ToolboxRuntimeHost::onReportMessage,       &ToolboxRuntimeHost::onNotifyDataChanged,
          &ToolboxRuntimeHost::onCreateParserIngest,  &ToolboxRuntimeHost::onReleaseParserIngest,
          &ToolboxRuntimeHost::onDiscardParserIngest,
      },
      runtime_{this, &runtime_vtable_} {}

ToolboxRuntimeHost::~ToolboxRuntimeHost() {
  // Flush anything a toolbox left unreleased so rows aren't lost on teardown.
  // Mirror the release path: take the contexts out under the lock, run plugin
  // parser destructors and engine flushes outside it.
  std::unordered_map<uint32_t, std::unique_ptr<DataSourceRuntimeHost>> contexts;
  std::unordered_map<uint32_t, std::unique_ptr<CaptureSlot>> captures;
  std::unordered_map<uint32_t, std::shared_ptr<IngestProgress>> progress;
  {
    std::lock_guard lock(parser_ingest_mu_);
    contexts.swap(parser_ingests_);
    captures.swap(captures_);
    progress.swap(ingest_progress_);
  }
  // A capture must never outlive its host: abort every unreleased capture
  // FIRST (their host is still alive in `contexts`), and never publish from a
  // teardown — an unreleased ingest never committed.
  for (auto& [id, slot] : captures) {
    abortCapture(std::move(slot));
  }
  // Rows sealed before the finished below, as on release; the drain at the end publishes them.
  for (auto& [id, host] : contexts) {
    host->flushAll();
  }
  // Close any import the plugin never finished AND deliver any terminal queued but not yet pumped: the shell's
  // started/finished callbacks must stay paired or its progress UI / SessionManager lifecycle wedges on a mid-import
  // panel close. Direct call: teardown runs on the construction thread (the contract every marshalled callback
  // assumes) and a queued metacall is purged with marshaller_ before delivery. The phase exchange is the sweep's claim:
  // kActive (never finished) and kFinishQueued (queued but unpumped) both fire; a DELIVERED terminal already returned
  // to kIdle, so exactly-once holds in both directions. A swept finish whose BEGIN was still queued (it dies with
  // marshaller_) lands on an absent key at the consumer, endIngest's documented silent no-op, so the pairing degrades
  // safely rather than wedging.
  for (auto& [id, state] : progress) {
    const uint64_t prior = state->state.exchange(0);
    if ((prior & IngestProgress::kPhaseMask) != IngestProgress::kPhaseIdle && callbacks_.on_ingest_finished) {
      callbacks_.on_ingest_finished(static_cast<DatasetId>(id));
    }
  }
  // Every flushed context, a swept one too: a finish whose begin died with marshaller_ finds no token and publishes
  // nothing. Also the releases whose queued drain died with marshaller_. A second publish of the same rows is a no-op.
  {
    std::lock_guard lock(parser_ingest_mu_);
    for (const auto& [id, host] : contexts) {
      flushed_datasets_.push_back(static_cast<DatasetId>(id));
    }
  }
  publishFlushedRows();
  // Write-surface TF pushed since the last notify: a dataset with no rows to publish gets no other drain.
  publishWrittenTransforms();
}

void ToolboxRuntimeHost::publishWrittenTransforms() {
  std::vector<DatasetId> datasets = datasetsWithTransforms(object_store_, write_host_.takeObjectWrittenTopics());
  if (callbacks_.on_transforms_written && !datasets.empty()) {
    callbacks_.on_transforms_written(std::move(datasets));
  }
}

void ToolboxRuntimeHost::publishFlushedRows() {
  std::vector<DatasetId> datasets;
  std::vector<TopicId> topics;
  {
    std::lock_guard lock(parser_ingest_mu_);
    datasets.swap(flushed_datasets_);
    topics.swap(flushed_topics_);
  }
  const DataReader reader(engine_);
  for (const TopicId topic : topics) {
    if (const auto meta = reader.getMetadata(topic); meta.has_value()) {
      datasets.push_back(meta->dataset_id);
    }
  }
  std::sort(datasets.begin(), datasets.end());
  datasets.erase(std::unique(datasets.begin(), datasets.end()), datasets.end());
  if (!datasets.empty() && callbacks_.on_rows_flushed) {
    callbacks_.on_rows_flushed(std::move(datasets));
  }
}

uint64_t ToolboxRuntimeHost::claimIngestFinish(IngestProgress& progress) {
  // Pairing gate: only an ACTIVE sequence emits finished. progressFinish without a start is a documented safe no-op
  // (the SDK's finite-import pattern calls it unconditionally), and release after a clean finish must add nothing: an
  // unpaired finished would disturb the shell's bookkeeping for another import. Single-shot on the loaded word, NEVER
  // retried: a failed CAS means the sequence was already terminated or superseded by a re-arm, and retrying against a
  // re-armed word would claim the NEWER sequence's terminal.
  uint64_t expected = progress.state.load(std::memory_order_acquire);
  if ((expected & IngestProgress::kPhaseMask) != IngestProgress::kPhaseActive) {
    return 0;
  }
  const uint64_t claimed = (expected & ~IngestProgress::kPhaseMask) | IngestProgress::kPhaseFinishQueued;
  return progress.state.compare_exchange_strong(expected, claimed) ? claimed : 0;
}

void ToolboxRuntimeHost::postIngestFinished(
    DatasetId dataset_id, const std::shared_ptr<IngestProgress>& progress, uint64_t claimed_word) {
  QMetaObject::invokeMethod(
      &marshaller_,
      [self = this, dataset_id, progress, claimed_word]() {
        // Delivery consumes exactly the claimed word (same generation, same phase). A re-armed sequence changed the
        // generation and the sweep zeroed the word, so either makes this CAS fail: a stale delivery can neither
        // double-fire nor steal a newer sequence's terminal.
        uint64_t expected = claimed_word;
        const uint64_t idle = claimed_word & ~IngestProgress::kPhaseMask;
        if (!progress->state.compare_exchange_strong(expected, idle)) {
          return;
        }
        if (self->callbacks_.on_ingest_finished) {
          self->callbacks_.on_ingest_finished(dataset_id);
        }
        // Deliberately NO map cleanup here: a re-created context for the same dataset holds this exact entry
        // (onCreateParserIngest reuses the slot) and may still be idle-phase, indistinguishable from a dead slot.
        // Erasing would untrack that live context: its release would find no entry, its finished would never queue, and
        // the shell's keyed pairing would wedge. Entries are retained until host teardown.
      },
      // QueuedConnection, never Auto: release is a [thread-safe] slot, so this post may run ON the marshaller thread
      // while the sequence's begin (queued by an off-thread progress_start) is still in flight. A direct delivery would
      // emit finish BEFORE begin: the end lands on an absent key (endIngest's silent no-op) and the late begin
      // re-inserts an entry nothing erases. Forced queuing keeps every terminal FIFO behind its own sequence's begin
      // through marshaller_, since the begin is enqueued no later than the claim that produced this post.
      Qt::QueuedConnection);
}

bool ToolboxRuntimeHost::hasIngestForDataset(DatasetId dataset_id) const {
  const std::lock_guard lock(parser_ingest_mu_);
  return ingest_progress_.find(dataset_id) != ingest_progress_.end();
}

bool ToolboxRuntimeHost::hasActiveIngests() const {
  const std::lock_guard lock(parser_ingest_mu_);
  // parser_ingests_ holds only live contexts: entries appear on create and are
  // erased on release, unlike the ingest_progress_ bookkeeping above.
  return !parser_ingests_.empty();
}

void ToolboxRuntimeHost::requestStopActiveIngests() {
  std::lock_guard lock(parser_ingest_mu_);
  for (auto& [id, host] : parser_ingests_) {
    // Flag-only overload: safe from this (GUI) thread against a worker that
    // may be inside fail()/last_error_ right now.
    host->requestStop();
  }
}

bool ToolboxRuntimeHost::requestStopIngestForDataset(DatasetId dataset_id) {
  std::lock_guard lock(parser_ingest_mu_);
  const auto it = parser_ingests_.find(static_cast<uint32_t>(dataset_id));
  if (it == parser_ingests_.end()) {
    return false;  // no live context for this dataset
  }
  it->second->requestStop();  // flag-only, same thread-safety as above
  return true;
}

Status ToolboxRuntimeHost::registerServices(ServiceRegistryBuilder& registry) {
  if (auto status = registerRequiredService<sdk::ToolboxHostService>(registry, write_host_.raw()); !status) {
    return status;
  }
  registerOptionalService<sdk::ToolboxObjectReadHostService>(registry, read_host_.raw());
  if (auto status = registerRequiredService<sdk::ToolboxRuntimeHostService>(registry, runtime_); !status) {
    return status;
  }
  registerOptionalService<sdk::SettingsStoreService>(registry, settings_host_.view());
  return {};
}

void ToolboxRuntimeHost::onReportMessage(
    void* ctx, PJ_toolbox_message_level_t level, PJ_string_view_t message) noexcept {
  auto* self = static_cast<ToolboxRuntimeHost*>(ctx);
  if (self == nullptr || !self->callbacks_.on_message) {
    return;
  }
  try {
    std::string text = message.data != nullptr ? std::string(message.data, message.size) : std::string();
    // Marshal to the host thread (AutoConnection: direct when already there,
    // queued from a worker thread) so on_message can touch Qt UI safely.
    QMetaObject::invokeMethod(
        &self->marshaller_,
        [self, level, text = std::move(text)]() mutable {
          if (self->callbacks_.on_message) {
            self->callbacks_.on_message(level, std::move(text));
          }
        },
        Qt::AutoConnection);
  } catch (...) {
    // noexcept C-ABI boundary: never let an exception escape into the plugin.
  }
}

void ToolboxRuntimeHost::onNotifyDataChanged(void* ctx) noexcept {
  auto* self = static_cast<ToolboxRuntimeHost*>(ctx);
  if (self == nullptr) {
    return;
  }
  try {
    // Marshal to the host thread (AutoConnection: direct when already there,
    // queued from a worker thread). Commit buffered writes so the freshly written
    // rows/objects are visible before the host rebuilds its catalog — flush and
    // rebuild then always run together on the GUI thread.
    QMetaObject::invokeMethod(
        &self->marshaller_,
        [self]() {
          try {
            const std::vector<TopicId> written = self->write_host_.flushPending();
            // Report the bulk-import datasets: created/released contexts are drained per notify, while a MID-IMPORT
            // context (active progress sequence) re-reports on EVERY notify so the shell's playback focus follows the
            // growing import instead of collapsing back to the union between ticks. Composed here (GUI thread) so the
            // set and the callback observing it stay ordered.
            std::vector<DatasetId> ingested;
            {
              std::lock_guard lock(self->parser_ingest_mu_);
              self->flushed_topics_.insert(self->flushed_topics_.end(), written.begin(), written.end());
              ingested.swap(self->pending_ingest_datasets_);
              for (const auto& [id, progress] : self->ingest_progress_) {
                const auto ds_id = static_cast<DatasetId>(id);
                if ((progress->state.load() & IngestProgress::kPhaseMask) == IngestProgress::kPhaseActive &&
                    std::find(ingested.begin(), ingested.end(), ds_id) == ingested.end()) {
                  ingested.push_back(ds_id);
                }
              }
            }
            self->publishFlushedRows();
            if (self->callbacks_.on_data_changed) {
              self->callbacks_.on_data_changed(std::move(ingested));
            }
            self->publishWrittenTransforms();
          } catch (...) {}
        },
        Qt::AutoConnection);
  } catch (...) {
    // noexcept C-ABI boundary.
  }
}

namespace {
// Same error taxonomy as DataSourceRuntimeHost::fail (the sibling ingest
// surface), under this host's own domain.
bool parserIngestFail(PJ_error_t* out_error, const char* msg) noexcept {
  sdk::fillError(out_error, 1, "pj.runtime.toolbox_ingest", msg);
  return false;
}
}  // namespace

bool ToolboxRuntimeHost::onCreateParserIngest(
    void* ctx, uint32_t data_source_id, PJ_data_source_runtime_host_t* out_host, PJ_error_t* out_error) noexcept {
  auto* self = static_cast<ToolboxRuntimeHost*>(ctx);
  if (self == nullptr || out_host == nullptr) {
    return parserIngestFail(out_error, "invalid arguments");
  }
  try {
    if (self->parser_ingest_deps_.catalog == nullptr) {
      return parserIngestFail(out_error, "parser ingest is not configured on this host");
    }
    // Same validation the toolbox write host applies to object topics
    // (plugin_data_host.cpp toolboxRegisterObjectTopic): the id must be a
    // live dataset.
    if (self->engine_.getDataset(static_cast<DatasetId>(data_source_id)) == nullptr) {
      return parserIngestFail(out_error, "data source not found — call createDataSource first");
    }
    std::lock_guard lock(self->parser_ingest_mu_);
    // Construct first, insert only on success: a throwing constructor must not
    // leave a null entry in the map (the release path dereferences entries).
    auto it = self->parser_ingests_.find(data_source_id);
    if (it == self->parser_ingests_.end()) {
      auto host = std::make_unique<DataSourceRuntimeHost>(
          self->engine_, *self->parser_ingest_deps_.catalog, static_cast<DatasetId>(data_source_id),
          PJ_data_source_handle_t{data_source_id}, self->object_store_,
          "toolbox-ingest-" + std::to_string(data_source_id), self->parser_ingest_deps_.register_object_parser,
          // No secondary store/engine (toolbox ingest writes straight into the
          // primary), and no plugin-DSO keepalive — the toolbox isn't a
          // DataSource plugin; its render parsers come from the catalog, which
          // owns their .so lifetime and outlives every ingest context.
          /*secondary_object_store=*/nullptr, /*secondary_data_engine=*/nullptr,
          /*library_keepalive=*/std::shared_ptr<void>{}, self->parser_ingest_deps_.ingest_taps);

      // Arm the source capture BEFORE publishing the context into the maps, so a throw in between leaves neither map
      // with a half-built entry (the slot and the host die with their locals). Binding at creation keys the capture to
      // THIS host generation: a re-created context arms a fresh capture, and the old one was finalized/aborted with
      // its own context, so stale evidence can never publish under a replacement.
      std::unique_ptr<CaptureSlot> capture_slot;
#ifndef __EMSCRIPTEN__
      // captureEnabled() is the Preferences toggle: it gates arming only,
      // applies immediately to the NEXT context, and never touches a capture
      // already in flight.
      if (self->parser_ingest_deps_.capture_service != nullptr &&
          !self->parser_ingest_deps_.capture_provider_id.empty() &&
          self->parser_ingest_deps_.capture_service->captureEnabled()) {
        capture_slot = std::make_unique<CaptureSlot>();
        capture_slot->capture =
            self->parser_ingest_deps_.capture_service->arm(*host, self->parser_ingest_deps_.capture_provider_id);
      }
#endif
      it = self->parser_ingests_.emplace(data_source_id, std::move(host)).first;
      if (capture_slot != nullptr) {
        try {
          self->captures_[data_source_id] = std::move(capture_slot);
        } catch (...) {
          // Keep the two maps consistent: an unarmed context must not linger.
          self->parser_ingests_.erase(data_source_id);
          throw;
        }
      }

      // Progress hooks: the plugin's progress_start/update/finish calls on the fat pointer drive the shell's
      // progressive-import surface. They run on the plugin's ingest thread (flushes are engine-lock-safe there) and
      // UI-facing callbacks marshal through marshaller_ like every other callback. `raw` is the invoking context, so it
      // outlives every invocation; `self` outlives the plugin per the teardown contract.
      DataSourceRuntimeHost* raw = it->second.get();
      // REUSE the dataset's progress entry across release/re-create: a replaced entry would orphan a still-undelivered
      // terminal (Phase::kFinishQueued) from the previous context, hiding it from the destructor's sweep. phase/total
      // are re-armed by progress_start.
      auto& progress_slot = self->ingest_progress_[data_source_id];
      if (progress_slot == nullptr) {
        progress_slot = std::make_shared<IngestProgress>();
      }
      auto progress = progress_slot;
      const auto hook_ds = static_cast<DatasetId>(data_source_id);
      raw->on_progress_start = [self, hook_ds, progress](std::string_view label, uint64_t total, bool cancellable) {
        try {
          progress->total.store(total);
          // Re-arm: bump the generation and go active in ONE atomic word, so
          // any finish still queued for the PREVIOUS sequence is structurally
          // superseded (its delivery CAS carries the old generation).
          uint64_t prev = progress->state.load(std::memory_order_relaxed);
          uint64_t armed;
          do {
            armed =
                ((prev & ~IngestProgress::kPhaseMask) + IngestProgress::kGenerationStep) | IngestProgress::kPhaseActive;
          } while (!progress->state.compare_exchange_weak(prev, armed, std::memory_order_acq_rel));
          QMetaObject::invokeMethod(
              &self->marshaller_,
              [self, hook_ds, label = std::string(label), total, cancellable]() {
                if (self->callbacks_.on_ingest_started) {
                  self->callbacks_.on_ingest_started(hook_ds, label, total, cancellable);
                }
              },
              Qt::AutoConnection);
        } catch (...) {}
      };
      raw->on_progress_update = [self, hook_ds, progress, raw](uint64_t current) -> bool {
        try {
          const auto now = std::chrono::steady_clock::now();
          if (now - progress->last_flush < std::chrono::milliseconds(self->flush_throttle_ms_)) {
            return true;
          }
          progress->last_flush = now;
          // Commit both write surfaces so the marshalled on_ingest_progress can treat "this tick" as "these rows are
          // reader-visible": the context's own parser-binding writers AND the toolbox write host the plugin may be
          // appending through.
          raw->flushPending();
          // Write-surface rows may belong to other datasets, which on_ingest_progress does not publish: the drain does.
          if (const std::vector<TopicId> written = self->write_host_.flushPending(); !written.empty()) {
            std::lock_guard lock(self->parser_ingest_mu_);
            self->flushed_topics_.insert(self->flushed_topics_.end(), written.begin(), written.end());
          }
          QMetaObject::invokeMethod(
              &self->marshaller_,
              [self, hook_ds, current, total = progress->total.load()]() {
                if (self->callbacks_.on_ingest_progress) {
                  self->callbacks_.on_ingest_progress(hook_ds, current, total);
                }
                self->publishFlushedRows();
              },
              Qt::AutoConnection);
        } catch (...) {}
        return true;  // host-side stop travels via stop_requested_, checked before this hook
      };
      raw->on_progress_finish = [self, hook_ds, progress]() {
        try {
          // Exactly-once terminal via the generation-tagged word: the claim
          // takes THIS sequence's word (or no-ops if it already terminated or
          // was superseded), and the posted delivery consumes exactly that
          // word — surviving host teardown before the metacall is pumped.
          if (const uint64_t claimed = claimIngestFinish(*progress); claimed != 0) {
            self->postIngestFinished(hook_ds, progress, claimed);
          }
        } catch (...) {}
      };
    }
    // Remember the dataset for the next notify_data_changed: an ingest context
    // marks a bulk import the host will want to focus playback on.
    const auto ds_id = static_cast<DatasetId>(data_source_id);
    auto& pending = self->pending_ingest_datasets_;
    if (std::find(pending.begin(), pending.end(), ds_id) == pending.end()) {
      pending.push_back(ds_id);
    }
    *out_host = it->second->hostHandle();  // out_host written ONLY on success (documented contract)
    return true;
  } catch (const std::exception& e) {
    return parserIngestFail(out_error, e.what());
  } catch (...) {
    return parserIngestFail(out_error, "unknown exception in create_parser_ingest");
  }
}

bool ToolboxRuntimeHost::onReleaseParserIngest(void* ctx, uint32_t data_source_id, PJ_error_t* out_error) noexcept {
  auto* self = static_cast<ToolboxRuntimeHost*>(ctx);
  if (self == nullptr) {
    return parserIngestFail(out_error, "invalid arguments");
  }
  try {
    std::unique_ptr<DataSourceRuntimeHost> victim;
    std::unique_ptr<CaptureSlot> capture;
    std::shared_ptr<IngestProgress> progress;
    uint64_t claimed_word = 0;
    {
      std::lock_guard lock(self->parser_ingest_mu_);
      auto it = self->parser_ingests_.find(data_source_id);
      if (it == self->parser_ingests_.end()) {
        return true;  // idempotent
      }
      victim = std::move(it->second);
      self->parser_ingests_.erase(it);
      if (auto cap_it = self->captures_.find(data_source_id); cap_it != self->captures_.end()) {
        capture = std::move(cap_it->second);
        self->captures_.erase(cap_it);
      }
      // COPY, don't erase: the entry must outlive this release so a finished
      // metacall queued below that teardown then purges is still visible to
      // the destructor's sweep (see IngestProgress::Phase). Entries are
      // retained until teardown — see the ingest_progress_ member doc.
      if (auto pit = self->ingest_progress_.find(data_source_id); pit != self->ingest_progress_.end()) {
        progress = pit->second;
        // CLAIM the terminal while still under the lock: a re-arm needs this same mutex (create) before its
        // progress_start can bump the generation, so the claim can only take THIS context's sequence; a claim after
        // unlock could race a re-create and steal the newer sequence's terminal. The marshalled post waits until after
        // the terminal flush below, preserving rows-sealed-before-finished.
        claimed_word = claimIngestFinish(*progress);
      }
    }
    // Seal rows BEFORE destruction so the next notify_data_changed/catalog
    // rebuild sees everything the parsers wrote.
    victim->flushAll();
    // Release IS the commit: evaluate the capture's publication gate on this
    // thread (the plugin's own release call — its pushes have quiesced) while
    // the context is still alive.
    self->finalizeCapture(data_source_id, std::move(capture), *victim);
    victim.reset();
    {
      // A released context marks a COMPLETED bulk import: report it on the
      // next notify so the shell runs its terminal focus/reconcile pass over
      // the finished dataset (the create-time report was drained long ago on
      // a progressive import). Published only AFTER the terminal flush above —
      // release and notify are both [thread-safe], so a concurrent notifier
      // must not drain this marker while the parser writers are half-flushed.
      std::lock_guard lock(self->parser_ingest_mu_);
      const auto ds_id = static_cast<DatasetId>(data_source_id);
      auto& pending = self->pending_ingest_datasets_;
      if (std::find(pending.begin(), pending.end(), ds_id) == pending.end()) {
        pending.push_back(ds_id);
      }
      // No finish claimed here, so none publishes the rows just sealed (a progress_finish before the release may
      // have published before them): the drain does, queued as the finish is.
      if (claimed_word == 0) {
        self->flushed_datasets_.push_back(ds_id);
      }
    }
    if (claimed_word == 0) {
      QMetaObject::invokeMethod(&self->marshaller_, [self]() { self->publishFlushedRows(); }, Qt::QueuedConnection);
    }
    // Releasing without progress_finish must still pair the shell's
    // started/finished callbacks, or its progress UI never hides. Marshalled
    // (release is a [thread-safe] slot) with the word claimed under the lock
    // above; the delivery consumes exactly that word and survives a teardown
    // that purges the queued metacall (the sweep sees kFinishQueued).
    if (progress != nullptr && claimed_word != 0) {
      self->postIngestFinished(static_cast<DatasetId>(data_source_id), progress, claimed_word);
    }
    return true;
  } catch (const std::exception& e) {
    return parserIngestFail(out_error, e.what());
  } catch (...) {
    return parserIngestFail(out_error, "unknown exception in release_parser_ingest");
  }
}

bool ToolboxRuntimeHost::onDiscardParserIngest(void* ctx, uint32_t data_source_id, PJ_error_t* out_error) noexcept {
  auto* self = static_cast<ToolboxRuntimeHost*>(ctx);
  if (self == nullptr) {
    return parserIngestFail(out_error, "invalid arguments");
  }
  try {
    std::unique_ptr<DataSourceRuntimeHost> victim;
    std::unique_ptr<CaptureSlot> capture;
    std::shared_ptr<IngestProgress> progress;
    uint64_t claimed_word = 0;
    {
      std::lock_guard lock(self->parser_ingest_mu_);
      auto it = self->parser_ingests_.find(data_source_id);
      if (it == self->parser_ingests_.end()) {
        return true;  // idempotent
      }
      victim = std::move(it->second);
      self->parser_ingests_.erase(it);
      if (auto cap_it = self->captures_.find(data_source_id); cap_it != self->captures_.end()) {
        capture = std::move(cap_it->second);
        self->captures_.erase(cap_it);
      }
      if (auto pit = self->ingest_progress_.find(data_source_id); pit != self->ingest_progress_.end()) {
        progress = pit->second;
        claimed_word = claimIngestFinish(*progress);
      }
      // Also retract the create-time marker: a discarded dataset must not be
      // reported as a completed bulk import on the next notify.
      auto& pending = self->pending_ingest_datasets_;
      pending.erase(std::remove(pending.begin(), pending.end(), static_cast<DatasetId>(data_source_id)), pending.end());
    }
    // The whole point of discard: NO flushAll — pending rows die with the
    // writers, and no completed-import marker is queued for the shell. The
    // capture aborts the same way (before its host dies): a discarded ingest
    // never publishes, whatever the plugin reported.
    abortCapture(std::move(capture));
    victim.reset();
    if (progress != nullptr && claimed_word != 0) {
      self->postIngestFinished(static_cast<DatasetId>(data_source_id), progress, claimed_word);
    }
    return true;
  } catch (const std::exception& e) {
    return parserIngestFail(out_error, e.what());
  } catch (...) {
    return parserIngestFail(out_error, "unknown exception in discard_parser_ingest");
  }
}

}  // namespace PJ
