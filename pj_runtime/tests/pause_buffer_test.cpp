// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// PauseBuffer over a real SessionManager's stores: the mirror, the flush into the primary, dropping one dataset, the
// reconcile against what the primary still has, and the audit.

#include <gtest/gtest.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "pj_datastore/engine.hpp"
#include "pj_datastore/object_store.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_runtime/PauseBuffer.h"
#include "pj_runtime/SessionManager.h"

namespace PJ {
namespace {

[[nodiscard]] uint64_t rowCount(const DataEngine& engine, DatasetId dataset_id, const std::string& name) {
  const DataReader reader(engine);
  for (const TopicId topic_id : engine.listTopics(dataset_id)) {
    const auto meta = reader.getMetadata(topic_id);
    if (meta.has_value() && meta->name == name) {
      return meta->total_row_count;
    }
  }
  return 0;
}

[[nodiscard]] size_t entryCount(const ObjectStore& store, DatasetId dataset_id, const std::string& name) {
  const auto topic = store.findTopic(dataset_id, name);
  return topic.has_value() ? store.entryCount(*topic) : 0;
}

class PauseBufferTest : public ::testing::Test {
 protected:
  // A stream's dataset with scalar topics "a" and "b" and object topics "cloud" and "image", registered on the
  // primary and mirrored into the buffer the way DataSourceRuntimeHost mirrors a stream's topics.
  DatasetId addStream(const std::string& label) {
    DataEngine& primary = session_.dataEngine();
    const auto time_domain = primary.createTimeDomain(label);
    EXPECT_TRUE(time_domain.has_value());
    const auto dataset = primary.createDataset(DatasetDescriptor{.source_name = label, .time_domain_id = *time_domain});
    EXPECT_TRUE(dataset.has_value());
    const auto dataset_id = static_cast<DatasetId>(*dataset);
    const Status mirrored = buffer_.mirrorDataset(dataset_id);
    EXPECT_TRUE(mirrored.has_value()) << mirrored.error();
    DataWriter primary_writer = primary.createWriter();
    for (const char* name : {"a", "b"}) {
      EXPECT_TRUE(primary_writer.registerScalarSeries(dataset_id, name, NumericType::kFloat64).has_value());
      const auto paused = paused_writer_->registerScalarSeries(dataset_id, name, NumericType::kFloat64);
      EXPECT_TRUE(paused.has_value());
      paused_series_[{dataset_id, name}] = *paused;
    }
    for (ObjectStore* store : {&session_.objectStore(), &buffer_.objectStore()}) {
      for (const char* name : {"cloud", "image"}) {
        EXPECT_TRUE(store->findOrRegisterTopic({.dataset_id = dataset_id, .topic_name = name, .metadata_json = {}})
                        .has_value());
      }
    }
    return dataset_id;
  }

  // One row on topic `name` of `dataset_id`, written into the buffer as a paused stream writes it.
  void writePaused(DatasetId dataset_id, const std::string& name, int64_t timestamp_ns) {
    const auto series = paused_series_.find({dataset_id, name});
    ASSERT_NE(series, paused_series_.end());
    paused_writer_->appendScalar(series->second, timestamp_ns, 1.0);
    buffer_.dataEngine().commitChunks(paused_writer_->flushAll());
  }

  void pushPaused(DatasetId dataset_id, const std::string& name, int64_t timestamp_ns) {
    const auto topic = buffer_.objectStore().findTopic(dataset_id, name);
    ASSERT_TRUE(topic.has_value());
    ASSERT_TRUE(buffer_.objectStore().pushOwned(*topic, timestamp_ns, {1, 2, 3}).has_value());
  }

  // As every production eraser does: objects first, then the scalar storage.
  void eraseFromPrimary(DatasetId dataset_id) {
    session_.evictDatasetObjects(dataset_id);
    static_cast<void>(session_.removeDataset(dataset_id));
    ASSERT_EQ(session_.dataEngine().getDataset(dataset_id), nullptr);
  }

  SessionManager session_;
  PauseBuffer buffer_{session_};
  std::unique_ptr<DataWriter> paused_writer_ = std::make_unique<DataWriter>(buffer_.dataEngine().createWriter());
  std::map<std::pair<DatasetId, std::string>, ScalarSeriesHandle> paused_series_;
};

TEST_F(PauseBufferTest, AMirroredDatasetHasThePrimarysIdAndTimeDomain) {
  const DatasetId dataset_id = addStream("[stream] one");

  const DatasetInfo* primary = session_.dataEngine().getDataset(dataset_id);
  const DatasetInfo* mirrored = buffer_.dataEngine().getDataset(dataset_id);
  ASSERT_NE(primary, nullptr);
  ASSERT_NE(mirrored, nullptr);
  EXPECT_EQ(mirrored->time_domain.id, primary->time_domain.id);
  EXPECT_EQ(mirrored->source_name, primary->source_name);
}

TEST_F(PauseBufferTest, AFlushMergesThePausedRowsAndEntriesIntoThePrimary) {
  const DatasetId one = addStream("[stream] one");
  const DatasetId two = addStream("[stream] two");
  const DatasetId quiet = addStream("[stream] quiet");
  writePaused(one, "a", 10);
  writePaused(one, "a", 20);
  pushPaused(two, "cloud", 30);

  const PauseFlushResult result = buffer_.flushInto();

  EXPECT_TRUE(result.error.isEmpty()) << result.error.toStdString();
  EXPECT_EQ(rowCount(session_.dataEngine(), one, "a"), 2U);
  EXPECT_EQ(entryCount(session_.objectStore(), two, "cloud"), 1U);
  EXPECT_EQ(rowCount(buffer_.dataEngine(), one, "a"), 0U) << "the flush leaves the rows in the buffer too";
  EXPECT_EQ(entryCount(buffer_.objectStore(), two, "cloud"), 0U);
  std::vector<DatasetId> merged = result.datasets;
  std::ranges::sort(merged);
  EXPECT_EQ(merged, (std::vector<DatasetId>{one, two})) << "the quiet dataset " << quiet << " has nothing to catch up";
  EXPECT_TRUE(buffer_.flushInto().datasets.empty()) << "a second flush finds the buffer empty";
}

// The primary erased a dataset whose paused rows nobody dropped: the flush drops them and still merges the others'.
// DataEngine::flushTo and ObjectStore::flushTo refuse as a whole when one source topic has no destination.
TEST_F(PauseBufferTest, AFlushAfterThePrimaryErasedADatasetMergesTheOthers) {
  const DatasetId gone = addStream("[stream] gone");
  const DatasetId kept = addStream("[stream] kept");
  writePaused(gone, "a", 10);
  pushPaused(gone, "cloud", 10);
  writePaused(kept, "a", 20);
  pushPaused(kept, "cloud", 20);
  eraseFromPrimary(gone);
  ASSERT_FALSE(buffer_.violations().isEmpty()) << "the audit sees the orphan rows";

  const PauseFlushResult result = buffer_.flushInto();

  EXPECT_TRUE(result.error.isEmpty()) << result.error.toStdString();
  EXPECT_EQ(result.datasets, (std::vector<DatasetId>{kept}));
  EXPECT_EQ(rowCount(session_.dataEngine(), kept, "a"), 1U);
  EXPECT_EQ(entryCount(session_.objectStore(), kept, "cloud"), 1U);
  EXPECT_EQ(buffer_.dataEngine().getDataset(gone), nullptr) << "the erased dataset's mirror outlived the flush";
  EXPECT_TRUE(buffer_.objectStore().listTopics(gone).empty());
  EXPECT_TRUE(buffer_.violations().isEmpty());
}

// One object topic of a dataset went from the primary (a trash evicts it) while its stream was paused.
TEST_F(PauseBufferTest, AFlushAfterThePrimaryEvictedOneObjectTopicMergesTheRest) {
  const DatasetId dataset_id = addStream("[stream] one");
  pushPaused(dataset_id, "cloud", 10);
  pushPaused(dataset_id, "image", 10);
  writePaused(dataset_id, "a", 10);
  session_.evictObjectTopics({*session_.objectStore().findTopic(dataset_id, "cloud")});

  const PauseFlushResult result = buffer_.flushInto();

  EXPECT_TRUE(result.error.isEmpty()) << result.error.toStdString();
  EXPECT_EQ(entryCount(session_.objectStore(), dataset_id, "image"), 1U);
  EXPECT_EQ(rowCount(session_.dataEngine(), dataset_id, "a"), 1U);
  EXPECT_FALSE(session_.objectStore().findTopic(dataset_id, "cloud").has_value()) << "the evicted topic came back";
  EXPECT_EQ(entryCount(buffer_.objectStore(), dataset_id, "cloud"), 0U);
}

// Mirroring a new stream drops what the buffer holds for datasets the primary erased, so orphans do not wait for a
// resume to go.
TEST_F(PauseBufferTest, MirroringANewDatasetDropsDatasetsThePrimaryErased) {
  const DatasetId gone = addStream("[stream] gone");
  writePaused(gone, "a", 10);
  pushPaused(gone, "cloud", 10);
  eraseFromPrimary(gone);

  const DatasetId next = addStream("[stream] next");

  EXPECT_EQ(buffer_.dataEngine().getDataset(gone), nullptr);
  EXPECT_TRUE(buffer_.objectStore().listTopics(gone).empty());
  EXPECT_NE(buffer_.dataEngine().getDataset(next), nullptr);
}

TEST_F(PauseBufferTest, RemoveDatasetDropsOnlyThatDataset) {
  const DatasetId dropped = addStream("[stream] dropped");
  const DatasetId kept = addStream("[stream] kept");
  writePaused(dropped, "a", 10);
  pushPaused(dropped, "cloud", 10);
  writePaused(kept, "a", 10);

  buffer_.removeDataset(dropped);

  EXPECT_EQ(buffer_.dataEngine().getDataset(dropped), nullptr);
  EXPECT_TRUE(buffer_.objectStore().listTopics(dropped).empty());
  EXPECT_EQ(rowCount(buffer_.dataEngine(), kept, "a"), 1U);
  EXPECT_EQ(buffer_.flushInto().datasets, (std::vector<DatasetId>{kept}));
  EXPECT_EQ(rowCount(session_.dataEngine(), dropped, "a"), 0U);
}

TEST_F(PauseBufferTest, TheAuditNamesEachPausedTopicWithRowsAndNoTwin) {
  const DatasetId dataset_id = addStream("[stream] one");
  writePaused(dataset_id, "a", 10);
  pushPaused(dataset_id, "image", 10);
  EXPECT_TRUE(buffer_.violations().isEmpty());

  eraseFromPrimary(dataset_id);

  const QStringList violations = buffer_.violations();
  ASSERT_EQ(violations.size(), 2) << violations.join(u'\n').toStdString();
  EXPECT_TRUE(violations.join(u'\n').contains(u"'a'")) << violations.join(u'\n').toStdString();
  EXPECT_TRUE(violations.join(u'\n').contains(u"'image'")) << violations.join(u'\n').toStdString();
}

// An empty paused topic with no twin is no violation: a stream worker registers the paused topic before its primary
// twin, so the audit can catch one between the two.
TEST_F(PauseBufferTest, TheAuditIgnoresAnEmptyPausedTopic) {
  const DatasetId dataset_id = addStream("[stream] one");
  DataWriter writer = buffer_.dataEngine().createWriter();
  ASSERT_TRUE(writer.registerScalarSeries(dataset_id, "only_paused", NumericType::kFloat64).has_value());

  EXPECT_TRUE(buffer_.violations().isEmpty());
}

TEST_F(PauseBufferTest, RetentionTrimsOnlyTheBuffer) {
  const DatasetId dataset_id = addStream("[stream] one");
  writePaused(dataset_id, "a", 1);
  writePaused(dataset_id, "a", 3'000'000'000);

  buffer_.enforceRetention(1'000'000'000, dataset_id);

  EXPECT_EQ(rowCount(buffer_.dataEngine(), dataset_id, "a"), 1U) << "the row outside the window was not trimmed";
  ASSERT_TRUE(buffer_.flushInto().error.isEmpty());
  EXPECT_EQ(rowCount(session_.dataEngine(), dataset_id, "a"), 1U);
}

}  // namespace
}  // namespace PJ
