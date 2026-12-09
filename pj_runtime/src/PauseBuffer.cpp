// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_runtime/PauseBuffer.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <unordered_set>
#include <utility>

#include "pj_base/dataset.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/log_entries.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_datastore/topic_storage.hpp"
#include "pj_runtime/DataSourceRuntimeHost.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/TransformService.h"

namespace PJ {

namespace {

// What the buffer holds that the primary cannot take: `datasets` the primary no longer lists or a merge consumed, and
// paused topics with no twin of the same dataset, name and storage kind.
struct Orphans {
  std::vector<DatasetId> datasets;
  std::vector<TopicId> topics;
  std::vector<ObjectTopicId> object_topics;
};

struct OrphanScan {
  /// Also list empty orphan topics (the drop); the audit reports only those holding rows or entries.
  bool with_empty = false;
  /// Also list the topics of the datasets the primary dropped (the audit); the drop removes those datasets whole.
  bool with_gone_datasets_topics = false;
  /// Gone datasets left alone, with their topics: a stream still writes into each.
  const std::vector<DatasetId>* in_use = nullptr;
};

[[nodiscard]] Orphans findOrphans(
    const DataEngine& primary, const ObjectStore& primary_objects, const DataEngine& paused,
    const ObjectStore& paused_objects, const OrphanScan& scan) {
  Orphans orphans;
  std::vector<DatasetId> skipped;
  {
    // Both engine locks at once, as lockEnginePair takes them for a host registering a topic on both sides; that also
    // covers getTopicStorage, which does not lock.
    auto primary_lock = primary.lockEngineDeferred();
    auto paused_lock = paused.lockEngineDeferred();
    std::lock(primary_lock, paused_lock);
    for (const DatasetId dataset_id : paused.listDatasets()) {
      const bool gone = primary.getDataset(dataset_id) == nullptr || primary.isMergedAway(dataset_id);
      if (gone) {
        if (scan.in_use != nullptr && std::ranges::find(*scan.in_use, dataset_id) != scan.in_use->end()) {
          skipped.push_back(dataset_id);
          continue;
        }
        orphans.datasets.push_back(dataset_id);
        if (!scan.with_gone_datasets_topics) {
          continue;
        }
      }
      std::unordered_set<std::string> primary_names;
      if (!gone) {
        for (const TopicId id : primary.listTopics(dataset_id)) {
          if (const TopicStorage* storage = primary.getTopicStorage(id); storage != nullptr) {
            primary_names.insert(storage->descriptor().name);
          }
        }
      }
      for (const TopicId topic_id : paused.listTopics(dataset_id)) {
        const TopicStorage* storage = paused.getTopicStorage(topic_id);
        if (storage == nullptr || (!scan.with_empty && storage->empty())) {
          continue;
        }
        if (!primary_names.contains(storage->descriptor().name)) {
          orphans.topics.push_back(topic_id);
        }
      }
    }
  }
  // The engine locks and the ObjectStore locks never nest.
  for (const ObjectTopicId topic_id : paused_objects.listTopics()) {
    if (!scan.with_empty && paused_objects.entryCount(topic_id) == 0) {
      continue;
    }
    const ObjectTopicDescriptor descriptor = paused_objects.descriptor(topic_id);
    const auto is_listed = [&](const std::vector<DatasetId>& ids) {
      return std::ranges::find(ids, descriptor.dataset_id) != ids.end();
    };
    if (is_listed(skipped) || (!scan.with_gone_datasets_topics && is_listed(orphans.datasets))) {
      continue;
    }
    // ObjectStore::flushTo also refuses a twin stored as a log on one side only.
    const auto twin = primary_objects.findTopic(descriptor.dataset_id, descriptor.topic_name);
    if (!twin.has_value() || isCanonicalLogMetadata(primary_objects.descriptor(*twin).metadata_json) !=
                                 isCanonicalLogMetadata(descriptor.metadata_json)) {
      orphans.object_topics.push_back(topic_id);
    }
  }
  return orphans;
}

}  // namespace

PauseBuffer::PauseBuffer(SessionManager& session)
    : session_(session), object_store_(std::make_unique<ObjectStore>()), data_engine_(std::make_unique<DataEngine>()) {}

PauseBuffer::~PauseBuffer() = default;

Status PauseBuffer::mirrorDataset(DatasetId dataset_id) {
  dropOrphans();
  DatasetDescriptor descriptor;
  std::string time_domain_name;
  {
    const auto lock = session_.dataEngine().lockEngine();
    const DatasetInfo* info = session_.dataEngine().getDataset(dataset_id);
    if (info == nullptr) {
      return unexpected("pause buffer: the primary has no dataset " + std::to_string(dataset_id));
    }
    descriptor = DatasetDescriptor{.source_name = info->source_name, .time_domain_id = info->time_domain.id};
    time_domain_name = info->time_domain.name;
  }
  // Forced ids: the engines' counters drift whenever the primary gets a domain or dataset the buffer does not (a file
  // load between streams).
  // Locked across the check and the create (the engine mutex is recursive): a worker's writer can mirror a time
  // domain into this engine meanwhile.
  const auto lock = data_engine_->lockEngine();
  if (data_engine_->getTimeDomain(descriptor.time_domain_id) == nullptr) {
    auto time_domain = data_engine_->createTimeDomain(time_domain_name, descriptor.time_domain_id);
    if (!time_domain.has_value()) {
      return unexpected("pause buffer: time domain: " + time_domain.error());
    }
    if (*time_domain != descriptor.time_domain_id) {
      return unexpected("pause buffer: time domain " + std::to_string(descriptor.time_domain_id) + " got another id");
    }
  }
  if (auto dataset = data_engine_->createDataset(descriptor, dataset_id); !dataset.has_value()) {
    return unexpected("pause buffer: dataset: " + dataset.error());
  }
  return {};
}

void PauseBuffer::applyWriteTargets(DataSourceRuntimeHost& host, bool paused) {
  if (paused) {
    if (TransformService* const transforms = session_.transformService(); transforms != nullptr) {
      transforms->pauseDataset(host.datasetId());
    }
    host.setObjectStoreTarget(object_store_.get());
    host.setDataEngineTarget(data_engine_.get());
  } else {
    host.setObjectStoreTarget(&session_.objectStore());
    host.setDataEngineTarget(&session_.dataEngine());
  }
}

PauseFlushResult PauseBuffer::flushInto() {
  dropOrphans();
  const auto add = [](std::vector<DatasetId>& datasets, DatasetId dataset_id) {
    if (std::ranges::find(datasets, dataset_id) == datasets.end()) {
      datasets.push_back(dataset_id);
    }
  };
  std::vector<DatasetId> scalar_datasets;
  {
    const DataReader reader(*data_engine_);
    for (const DatasetId dataset_id : data_engine_->listDatasets()) {
      for (const TopicId topic_id : data_engine_->listTopics(dataset_id)) {
        const auto meta = reader.getMetadata(topic_id);
        if (meta.has_value() && meta->total_row_count > 0) {
          add(scalar_datasets, dataset_id);
          break;
        }
      }
    }
  }
  std::vector<DatasetId> object_datasets;
  for (const ObjectTopicId topic_id : object_store_->listTopics()) {
    if (object_store_->entryCount(topic_id) > 0) {
      add(object_datasets, object_store_->descriptor(topic_id).dataset_id);
    }
  }

  // Both move chunk deques and entries; no payload bytes are copied and no lazy fetcher runs.
  PauseFlushResult result;
  QStringList errors;
  if (auto flushed = data_engine_->flushTo(session_.dataEngine()); flushed) {
    result.datasets = std::move(scalar_datasets);
  } else {
    errors << QString::fromStdString(flushed.error());
  }
  if (auto flushed = object_store_->flushTo(session_.objectStore()); flushed) {
    for (const DatasetId dataset_id : object_datasets) {
      add(result.datasets, dataset_id);
    }
  } else {
    errors << QString::fromStdString(flushed.error());
  }
  result.error = errors.join(u"; ");
  if (TransformService* const transforms = session_.transformService(); transforms != nullptr) {
    transforms->resumePausedDatasets();
  }
  return result;
}

void PauseBuffer::removeDataset(DatasetId dataset_id) {
  for (const ObjectTopicId topic_id : object_store_->listTopics(dataset_id)) {
    object_store_->removeTopic(topic_id);
  }
  data_engine_->removeDataset(dataset_id);
  if (TransformService* const transforms = session_.transformService(); transforms != nullptr) {
    transforms->dropPausedTransforms(dataset_id);
  }
}

void PauseBuffer::clearDatasetData(DatasetId dataset_id) {
  data_engine_->clearDatasetChunks(dataset_id);
  object_store_->clearDataset(dataset_id);
}

void PauseBuffer::enforceRetention(Timestamp window_ns, DatasetId dataset_id) {
  data_engine_->enforceRetention(window_ns, dataset_id);
}

void PauseBuffer::dropOrphans(const std::vector<DatasetId>& in_use) {
  const Orphans orphans = findOrphans(
      session_.dataEngine(), session_.objectStore(), *data_engine_, *object_store_,
      OrphanScan{.with_empty = true, .with_gone_datasets_topics = false, .in_use = &in_use});
  for (const DatasetId dataset_id : orphans.datasets) {
    removeDataset(dataset_id);
  }
  for (const TopicId topic_id : orphans.topics) {
    data_engine_->retireTopic(topic_id);
  }
  for (const ObjectTopicId topic_id : orphans.object_topics) {
    object_store_->removeTopic(topic_id);
  }
}

QStringList PauseBuffer::violations() const {
  const Orphans orphans = findOrphans(
      session_.dataEngine(), session_.objectStore(), *data_engine_, *object_store_,
      OrphanScan{.with_empty = false, .with_gone_datasets_topics = true, .in_use = nullptr});
  QStringList lines;
  const DataReader reader(*data_engine_);
  for (const TopicId topic_id : orphans.topics) {
    const auto meta = reader.getMetadata(topic_id);
    lines << QStringLiteral("paused topic %1 '%2' of dataset %3 has no twin in the main store")
                 .arg(topic_id)
                 .arg(QString::fromStdString(meta.has_value() ? meta->name : std::string{}))
                 .arg(meta.has_value() ? meta->dataset_id : 0);
  }
  for (const ObjectTopicId topic_id : orphans.object_topics) {
    const ObjectTopicDescriptor descriptor = object_store_->descriptor(topic_id);
    lines << QStringLiteral("paused object topic %1 '%2' of dataset %3 has no twin in the main store")
                 .arg(topic_id.id)
                 .arg(QString::fromStdString(descriptor.topic_name))
                 .arg(descriptor.dataset_id);
  }
  return lines;
}

}  // namespace PJ
