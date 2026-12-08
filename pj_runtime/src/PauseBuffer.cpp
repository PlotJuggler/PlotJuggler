// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_runtime/PauseBuffer.h"

#include <algorithm>
#include <mutex>
#include <string>
#include <utility>

#include "pj_base/dataset.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_runtime/DataSourceRuntimeHost.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/TransformService.h"

namespace PJ {

namespace {

// What the buffer holds that the primary cannot take: `datasets` the primary no longer lists or a merge consumed, and
// paused topics of the other datasets that hold rows or entries and have no twin of the same dataset and name.
struct Orphans {
  std::vector<DatasetId> datasets;
  std::vector<TopicId> topics;
  std::vector<ObjectTopicId> object_topics;
};

[[nodiscard]] bool primaryHasDataset(const DataEngine& primary, DatasetId dataset_id) {
  return primary.getDataset(dataset_id) != nullptr && !primary.isMergedAway(dataset_id);
}

// Only paused topics holding rows: see PauseBuffer::violations. `with_gone_datasets` also lists those topics of
// datasets the primary dropped, for the audit; the reconcile drops those datasets whole.
[[nodiscard]] Orphans findOrphans(
    const DataEngine& primary, const ObjectStore& primary_objects, const DataEngine& paused,
    const ObjectStore& paused_objects, bool with_gone_datasets) {
  Orphans orphans;
  {
    // Both engine locks at once, as lockEnginePair takes them for a host registering a topic on both sides.
    auto primary_lock = primary.lockEngineDeferred();
    auto paused_lock = paused.lockEngineDeferred();
    std::lock(primary_lock, paused_lock);
    const DataReader paused_reader(paused);
    const DataReader primary_reader(primary);
    for (const DatasetId dataset_id : paused.listDatasets()) {
      const bool gone = !primaryHasDataset(primary, dataset_id);
      if (gone) {
        orphans.datasets.push_back(dataset_id);
        if (!with_gone_datasets) {
          continue;
        }
      }
      const std::vector<TopicId> primary_topics = gone ? std::vector<TopicId>{} : primary.listTopics(dataset_id);
      for (const TopicId topic_id : paused.listTopics(dataset_id)) {
        const auto meta = paused_reader.getMetadata(topic_id);
        if (!meta.has_value() || meta->total_row_count == 0) {
          continue;
        }
        const bool has_twin = std::ranges::any_of(primary_topics, [&](TopicId id) {
          const auto twin = primary_reader.getMetadata(id);
          return twin.has_value() && twin->name == meta->name;
        });
        if (!has_twin) {
          orphans.topics.push_back(topic_id);
        }
      }
    }
  }
  // The engine locks and the ObjectStore locks never nest.
  for (const ObjectTopicId topic_id : paused_objects.listTopics()) {
    if (paused_objects.entryCount(topic_id) == 0) {
      continue;
    }
    const ObjectTopicDescriptor descriptor = paused_objects.descriptor(topic_id);
    if (!with_gone_datasets && std::ranges::find(orphans.datasets, descriptor.dataset_id) != orphans.datasets.end()) {
      continue;
    }
    if (!primary_objects.findTopic(descriptor.dataset_id, descriptor.topic_name).has_value()) {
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
  reconcile();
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
  reconcile();
  PauseFlushResult result;
  const auto add = [&result](DatasetId dataset_id) {
    if (std::ranges::find(result.datasets, dataset_id) == result.datasets.end()) {
      result.datasets.push_back(dataset_id);
    }
  };
  {
    const DataReader reader(*data_engine_);
    for (const DatasetId dataset_id : data_engine_->listDatasets()) {
      for (const TopicId topic_id : data_engine_->listTopics(dataset_id)) {
        const auto meta = reader.getMetadata(topic_id);
        if (meta.has_value() && meta->total_row_count > 0) {
          add(dataset_id);
          break;
        }
      }
    }
  }
  for (const ObjectTopicId topic_id : object_store_->listTopics()) {
    if (object_store_->entryCount(topic_id) > 0) {
      add(object_store_->descriptor(topic_id).dataset_id);
    }
  }

  // Both move chunk deques and entries; no payload bytes are copied and no lazy fetcher runs.
  QStringList errors;
  if (auto flushed = data_engine_->flushTo(session_.dataEngine()); !flushed) {
    errors << QString::fromStdString(flushed.error());
  }
  if (auto flushed = object_store_->flushTo(session_.objectStore()); !flushed) {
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

void PauseBuffer::enforceRetention(Timestamp window_ns, DatasetId dataset_id) {
  data_engine_->enforceRetention(window_ns, dataset_id);
}

void PauseBuffer::reconcile() {
  const Orphans orphans = findOrphans(
      session_.dataEngine(), session_.objectStore(), *data_engine_, *object_store_, /*with_gone_datasets=*/false);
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
      session_.dataEngine(), session_.objectStore(), *data_engine_, *object_store_, /*with_gone_datasets=*/true);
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
