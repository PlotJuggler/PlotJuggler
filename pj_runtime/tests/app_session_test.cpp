// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <gtest/gtest.h>

#include <QFile>
#include <QTemporaryDir>
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "event_pump_test_utils.h"
#include "marker_test_utils.h"
#include "pj_base/builtin/frame_transforms.hpp"
#include "pj_base/builtin/frame_transforms_codec.hpp"
#include "pj_base/builtin/plot_markers.hpp"
#include "pj_base/sdk/dataset_qualified_name.hpp"
#include "pj_base/sdk/plugin_data_api.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/marker_topic_metadata.hpp"
#include "pj_datastore/plugin_data_host.hpp"
#include "pj_datastore/query.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_datastore/topic_storage.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_marketplace/extension_manager.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/BatchEngine.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/CurveColorRegistry.h"
#include "pj_runtime/DataProcessorService.h"
#include "pj_runtime/DatasetQualifiedName.h"
#include "pj_runtime/DerivedTopics.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/PlaybackEngine.h"
#include "pj_runtime/ResultHistory.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/TopicDemandTracker.h"
#include "pj_runtime/TransformService.h"
#include "pj_scripting/filter_catalogue.h"
#include "pj_scripting/script_engine.h"
#include "pj_tf/tf_buffer.h"
using namespace Qt::StringLiterals;

namespace {

void addScalarSamples(
    PJ::AppSession& session, PJ::DatasetId dataset_id, std::string_view topic, std::vector<PJ::Timestamp> timestamps) {
  PJ::DataWriter writer = session.sessionManager().dataEngine().createWriter();
  auto handle_or = writer.registerScalarSeries(dataset_id, topic, PJ::NumericType::kFloat64);
  ASSERT_TRUE(handle_or.has_value()) << handle_or.error();
  for (PJ::Timestamp timestamp : timestamps) {
    writer.appendScalar(*handle_or, timestamp, 1.0);
  }
  const auto changed_topics = session.sessionManager().commitChunks(writer.flushAll());
  ASSERT_FALSE(changed_topics.empty());
}

TEST(AppSessionTest, PluginDirOverrideDoesNotShiftMarketplaceManager) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  PJ::AppSession session(dir.path());

  // The catalog reports the --plugin-dir override as its extensions dir — that
  // is the top LOAD-priority tier in buildScanHierarchy.
  EXPECT_EQ(session.extensionCatalog().extensionsDir(), dir.path());
  // The ExtensionManager, in contrast, stays anchored on the MANAGED marketplace
  // dir regardless of any --plugin-dir override: the marketplace UI must keep
  // tracking what it installs and manages. The two paths differ whenever
  // --plugin-dir is provided.
  EXPECT_NE(session.extensionCatalog().extensionManager().extensionsDir(), dir.path());
}

TEST(AppSessionTest, BuiltinPluginFoldersOrderedWithPluginDirOverride) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());

  // dir.path() is the --plugin-dir override (the install dir), distinct from the
  // marketplace default location.
  PJ::AppSession session(dir.path());

  const QStringList builtins = session.extensionCatalog().builtinPluginFolders();
  // Built-in scanned folders: install dir (= override) first, then the
  // marketplace dir. The bundled (share) dir is not listed — it is a seed
  // source, not a scanned folder.
  ASSERT_EQ(builtins.size(), 2);
  EXPECT_EQ(builtins.at(0), dir.path());
  EXPECT_NE(builtins.at(1), dir.path());  // marketplace location, distinct from the override
}

TEST(AppSessionTest, InvalidExtensionDirectoryReportsDiagnostic) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  const QString file_path = dir.filePath("not-a-directory");
  QFile file(file_path);
  ASSERT_TRUE(file.open(QIODevice::WriteOnly));
  file.close();

  std::vector<PJ::Diagnostic> diagnostics;
  PJ::AppSession session(
      file_path, [&diagnostics](const PJ::Diagnostic& diagnostic) { diagnostics.push_back(diagnostic); });

  const auto is_error = [](const PJ::Diagnostic& diagnostic) {
    return diagnostic.level == PJ::DiagnosticLevel::kError;
  };
  EXPECT_TRUE(std::any_of(diagnostics.begin(), diagnostics.end(), is_error));
}

TEST(AppSessionTest, SeedPlaybackUsesScalarAndObjectTimeBounds) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/imu/x", {100, 200});

  auto object_topic = session.sessionManager().objectStore().registerTopic(
      PJ::ObjectTopicDescriptor{
          .dataset_id = *dataset,
          .topic_name = "/camera/image",
          .metadata_json = R"({"builtin_object_type":"kImage"})",
      });
  ASSERT_TRUE(object_topic.has_value()) << object_topic.error();
  ASSERT_TRUE(
      session.sessionManager().objectStore().pushOwned(*object_topic, 900, std::vector<uint8_t>{1}).has_value());

  // Seeding reads the VISIBLE catalog (production rebuilds before seeding).
  session.catalogModel().rebuildFromDatastore();
  EXPECT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 100.0e-9);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 900.0e-9);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 100.0e-9);
}

TEST(AppSessionTest, ZeroTimeReferenceCloudDoesNotStretchRecordingPlaybackOrOrigin) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  auto& manager = session.sessionManager();
  const auto cloud_dataset = manager.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "map.ply"});
  ASSERT_TRUE(cloud_dataset);
  const auto cloud =
      manager.objectStore().registerTopic({*cloud_dataset, "/map", R"({"builtin_object_type":"kPointCloud"})"});
  ASSERT_TRUE(cloud);
  ASSERT_TRUE(manager.objectStore().pushOwned(*cloud, 0, std::vector<uint8_t>{1}));
  addScalarSamples(session, *cloud_dataset, "/point_count", {0});
  session.catalogModel().rebuildFromDatastore();
  EXPECT_FALSE(session.seedPlaybackFromSession());

  const auto recording = manager.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(recording);
  addScalarSamples(session, *recording, "/signal", {100'000'000'000LL, 110'000'000'000LL});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 100.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 110.0);
  EXPECT_FALSE(session.datasetRawTimeRange(*cloud_dataset).has_value());
  EXPECT_EQ(manager.objectStore().entryCount(*cloud), 1U);

  manager.setUseTimeOffset(true);
  session.recomputeRange();
  EXPECT_EQ(manager.globalTimeReference(), 100'000'000'000LL);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 0.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 10.0);

  manager.removeDataset(*recording);
  session.catalogModel().rebuildFromDatastore();
  session.recomputeRange();
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 0.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 0.0);
}

TEST(AppSessionTest, SeedPlaybackUsesDisplayRelativeSecondsForShiftedDataset) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // A dataset on a time domain shifted by +2 s (display_time = raw - 2e9).
  auto domain = session.sessionManager().dataEngine().createTimeDomain("shifted");
  ASSERT_TRUE(domain.has_value()) << domain.error();
  session.sessionManager().dataEngine().setDisplayOffset(*domain, 2'000'000'000LL);
  auto dataset = session.sessionManager().dataEngine().createDataset(
      PJ::DatasetDescriptor{.source_name = "shifted.mcap", .time_domain_id = *domain});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/imu/x", {5'000'000'000LL, 9'000'000'000LL});

  session.catalogModel().rebuildFromDatastore();
  EXPECT_TRUE(session.seedPlaybackFromSession());
  // Display seconds = (raw - 2e9)/1e9 -> [3, 7], not the offset-blind absolute [5, 9].
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 3.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 7.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 3.0);
}

TEST(AppSessionTest, SubsequentSeedPreservesCurrentTimeWhenNewRangeIsSubset) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto first_dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "first.mcap"});
  ASSERT_TRUE(first_dataset.has_value()) << first_dataset.error();
  addScalarSamples(session, *first_dataset, "/imu/x", {100, 200});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{150.0e-9});

  auto second_dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "second.mcap"});
  ASSERT_TRUE(second_dataset.has_value()) << second_dataset.error();
  addScalarSamples(session, *second_dataset, "/imu/x", {120, 180});

  session.catalogModel().rebuildFromDatastore();
  EXPECT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 100.0e-9);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 200.0e-9);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 150.0e-9);
}

// The DataEngine keeps a removed dataset's scalars (append-only tombstone),
// but the playback timeline must track the VISIBLE catalog: once dataset A is
// removed, loading dataset B must yield B's range, not A∪B.
TEST(AppSessionTest, RemovedDatasetStopsContributingToPlaybackRange) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto removed_dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "old.mcap"});
  ASSERT_TRUE(removed_dataset.has_value()) << removed_dataset.error();
  addScalarSamples(session, *removed_dataset, "/imu/x", {100, 10'000});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());

  ASSERT_TRUE(session.catalogModel().removeDataset(*removed_dataset));

  auto loaded_dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "new.mcap"});
  ASSERT_TRUE(loaded_dataset.has_value()) << loaded_dataset.error();
  addScalarSamples(session, *loaded_dataset, "/imu/x", {1'000, 2'000});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());

  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 1'000.0e-9)
      << "removed dataset still stretches the timeline start";
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 2'000.0e-9)
      << "removed dataset still stretches the timeline end";
}

// Visibility is per-CURVE, not just per-dataset: trashing all of a topic's
// curves must drop that topic's bounds from the playback range even while
// sibling topics keep the dataset itself visible.
TEST(AppSessionTest, TrashedCurvesStopContributingToPlaybackRange) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/imu/x", {100, 200});
  addScalarSamples(session, *dataset, "/gps/fix", {100, 1'000'000});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 1'000'000.0e-9);

  // Trash the long topic's curves (the dataset stays visible through /imu/x).
  std::vector<QString> trashed_keys;
  for (const PJ::CatalogItem& item : session.catalogModel().items()) {
    if (item.topic_name == "/gps/fix"_L1) {
      trashed_keys.push_back(item.key);
    }
  }
  ASSERT_FALSE(trashed_keys.empty());
  session.catalogModel().removeItems(trashed_keys);

  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 100.0e-9);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 200.0e-9)
      << "trashed topic's bounds must stop stretching the timeline";
}

// After a full catalog clear, the next seed behaves like a first load: range
// snaps to the new data only (no union with the cleared bounds) and the
// playhead snaps to the new start (no stale position carried over).
TEST(AppSessionTest, ClearAllThenSeedSnapsPlaybackToNewData) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto first_dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "first.mcap"});
  ASSERT_TRUE(first_dataset.has_value()) << first_dataset.error();
  addScalarSamples(session, *first_dataset, "/imu/x", {100, 200});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{150.0e-9});

  session.catalogModel().clearAll();

  auto second_dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "second.mcap"});
  ASSERT_TRUE(second_dataset.has_value()) << second_dataset.error();
  addScalarSamples(session, *second_dataset, "/imu/x", {10, 90});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());

  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 10.0e-9);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 90.0e-9)
      << "cleared dataset's bounds must not survive into the new range";
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 10.0e-9)
      << "playhead must snap to the new data's start after a full clear";
}

// Removing the LAST visible dataset must collapse the transport to the empty
// state: range reset to [0,0], cursor to 0, and playback stopped — not left
// pointing at (and "playing" over) the vanished data's stale range.
TEST(AppSessionTest, RemovingLastDatasetResetsPlaybackToEmptyAndStops) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto dataset = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "only.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/imu/x", {1'000, 2'000});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().play();
  ASSERT_TRUE(session.playbackEngine().isPlaying());

  // Removing the sole dataset empties the catalog (cleared()), which must reset
  // the transport through the AppSession cleared() hook.
  ASSERT_TRUE(session.catalogModel().removeDataset(*dataset));

  EXPECT_FALSE(session.playbackEngine().isPlaying()) << "playback must stop when the last dataset is removed";
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 0.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 0.0) << "empty timeline must reset to [0,0]";
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 0.0) << "cursor must reset to 0 when empty";
}

// A full catalog clear (Remove-all / trash-all) must likewise stop playback and
// reset the range to empty, not merely re-arm the first-seed snap.
TEST(AppSessionTest, ClearAllStopsPlaybackAndResetsRangeToEmpty) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto dataset = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "data.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/imu/x", {100, 900});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().play();
  ASSERT_TRUE(session.playbackEngine().isPlaying());

  session.catalogModel().clearAll();

  EXPECT_FALSE(session.playbackEngine().isPlaying()) << "playback must stop on a full clear";
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 0.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 0.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 0.0);
}

// Removing the EARLIEST of several datasets while "Use time offset" is on must
// re-base the global time reference to the new earliest sample (the t0 cache
// cannot keep pointing at the vanished dataset's start). Uses the SessionManager
// removeDataset seam that invalidates the memoized origin.
TEST(AppSessionTest, RemovingEarliestDatasetRebasesGlobalTimeReference) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  session.sessionManager().setUseTimeOffset(true);

  auto early = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "early.mcap"});
  ASSERT_TRUE(early.has_value()) << early.error();
  addScalarSamples(session, *early, "/imu/x", {100, 500});
  auto late = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "late.mcap"});
  ASSERT_TRUE(late.has_value()) << late.error();
  addScalarSamples(session, *late, "/gps/x", {1'000, 2'000});
  session.catalogModel().rebuildFromDatastore();

  EXPECT_EQ(session.sessionManager().globalTimeReference(), 100) << "origin is the earliest sample across datasets";

  // The re-base must also signal a display reframe so surviving curve adapters
  // drop their now-stale cached offsets (QObject::connect counter — the test
  // links only Qt6::Core, not Qt6::Test/QSignalSpy).
  int reframe_count = 0;
  QObject::connect(
      &session.sessionManager(), qOverload<>(&PJ::SessionManager::displayOffsetChanged),
      [&reframe_count]() { ++reframe_count; });

  // Remove the earliest dataset through the session seam, then rebuild.
  ASSERT_TRUE(session.catalogModel().removeDataset(*early));
  session.sessionManager().removeDataset(*early);
  session.catalogModel().rebuildFromDatastore();

  EXPECT_EQ(session.sessionManager().globalTimeReference(), 1'000)
      << "removing the earliest dataset must re-base the global time reference";
  EXPECT_GE(reframe_count, 1) << "re-basing the origin must emit displayOffsetChanged() for a plot reframe";
}

TEST(AppSessionTest, ClearingCatalogForgetsRememberedCurveColors) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // Load data so the catalog is non-empty (clearAll() is a no-op, and emits
  // nothing, on an already-empty catalog).
  auto dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/imu/x", {100, 200});
  session.catalogModel().rebuildFromDatastore();

  // A remembered curve color...
  session.curveColorRegistry().setColor(u"/imu/x"_s, u"#1f77b4"_s);
  ASSERT_TRUE(session.curveColorRegistry().color(u"/imu/x"_s).has_value());

  // ...is forgotten when the catalog is cleared (data replaced), via the
  // AppSession wiring of CatalogModel::cleared -> CurveColorRegistry::clear.
  session.catalogModel().clearAll();

  EXPECT_FALSE(session.curveColorRegistry().color(u"/imu/x"_s).has_value());
}

TEST(AppSessionTest, DatasetRawTimeRangeReturnsRawBounds) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // One dataset spanning raw [1000, 9000] ns across two scalar topics.
  auto dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/imu/x", {1'000, 5'000});
  addScalarSamples(session, *dataset, "/gps/fix", {3'000, 9'000});
  session.catalogModel().rebuildFromDatastore();

  const auto range = session.datasetRawTimeRange(*dataset);
  ASSERT_TRUE(range.has_value());
  EXPECT_EQ(range->min, 1'000);  // RAW (pre-offset) union min
  EXPECT_EQ(range->max, 9'000);  // RAW (pre-offset) union max

  EXPECT_FALSE(session.datasetRawTimeRange(99999).has_value());  // unknown dataset
}

// Both run on every progress tick of a file load: they visit each topic once, not each of its series.
TEST(AppSessionTest, RangeQueriesDoNotWalkEveryCatalogItem) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  auto dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/imu/x", {1'000, 5'000});
  addScalarSamples(session, *dataset, "/gps/fix", {3'000, 9'000});
  session.catalogModel().rebuildFromDatastore();
  session.seedPlaybackFromSession();

  // The seed listed the catalog's topics once; they are kept until its items change.
  const std::size_t walks = session.catalogModel().wholeCatalogWalks();
  session.recomputeRange();
  session.recomputeRange();
  const auto range = session.datasetRawTimeRange(*dataset);
  ASSERT_TRUE(range.has_value());
  EXPECT_EQ(range->min, 1'000);
  EXPECT_EQ(range->max, 9'000);
  EXPECT_EQ(session.catalogModel().wholeCatalogWalks(), walks);
}

// datasetRawTimeRange is RAW (pre-offset): a display offset on the dataset's
// domain must not shift the reported bounds (the caller applies the offset).
TEST(AppSessionTest, DatasetRawTimeRangeIgnoresDisplayOffset) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto domain = session.sessionManager().dataEngine().createTimeDomain("shifted");
  ASSERT_TRUE(domain.has_value()) << domain.error();
  session.sessionManager().dataEngine().setDisplayOffset(*domain, 2'000'000'000LL);
  auto dataset = session.sessionManager().dataEngine().createDataset(
      PJ::DatasetDescriptor{.source_name = "shifted.mcap", .time_domain_id = *domain});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/imu/x", {5'000'000'000LL, 9'000'000'000LL});
  session.catalogModel().rebuildFromDatastore();

  const auto range = session.datasetRawTimeRange(*dataset);
  ASSERT_TRUE(range.has_value());
  EXPECT_EQ(range->min, 5'000'000'000LL);  // raw, NOT display (raw - 2e9)
  EXPECT_EQ(range->max, 9'000'000'000LL);
}

TEST(AppSessionTest, CurveColorRegistryIsOwnedBySessionManager) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // The registry is owned by SessionManager; AppSession's accessor delegates to
  // it. Plot widgets reach the same instance through their SessionManager
  // pointer, so it never has to be threaded through their constructors.
  EXPECT_EQ(&session.curveColorRegistry(), &session.sessionManager().curveColorRegistry());
}

namespace {

// Create a dataset on its own time domain shifted by `display_offset_ns`
// (display_time = raw - offset) and write one scalar topic into it.
PJ::DatasetId makeShiftedDataset(
    PJ::AppSession& session, const std::string& name, PJ::Timestamp display_offset_ns, const std::string& topic,
    std::vector<PJ::Timestamp> timestamps) {
  auto domain = session.sessionManager().dataEngine().createTimeDomain(name + "_domain");
  EXPECT_TRUE(domain.has_value());
  session.sessionManager().dataEngine().setDisplayOffset(*domain, display_offset_ns);
  auto dataset = session.sessionManager().dataEngine().createDataset(
      PJ::DatasetDescriptor{.source_name = name, .time_domain_id = *domain});
  EXPECT_TRUE(dataset.has_value());
  addScalarSamples(session, *dataset, topic, std::move(timestamps));
  return *dataset;
}

PJ::DatasetId makeEmptyShiftedDataset(
    PJ::AppSession& session, const std::string& name, PJ::Timestamp display_offset_ns) {
  auto domain = session.sessionManager().dataEngine().createTimeDomain(name + "_domain");
  EXPECT_TRUE(domain.has_value());
  session.sessionManager().dataEngine().setDisplayOffset(*domain, display_offset_ns);
  auto dataset = session.sessionManager().dataEngine().createDataset(
      PJ::DatasetDescriptor{.source_name = name, .time_domain_id = *domain});
  EXPECT_TRUE(dataset.has_value());
  return *dataset;
}

PJ::ObjectTopicId addObjectTopic(
    PJ::AppSession& session, PJ::DatasetId dataset_id, const std::string& topic_name,
    PJ::sdk::BuiltinObjectType object_type, PJ::Timestamp timestamp = 0, const std::string& payload_schema = {}) {
  // A non-empty payload_schema makes it a parser-backed topic (as ingest registers them).
  const std::string metadata =
      std::string{R"({"builtin_object_type":")"} + std::string(PJ::sdk::name(object_type)) +
      (payload_schema.empty() ? std::string{} : R"(","payload_encoding":"cdr","payload_schema":")" + payload_schema) +
      R"("})";
  auto& object_store = session.sessionManager().objectStore();
  auto topic = object_store.registerTopic(
      PJ::ObjectTopicDescriptor{.dataset_id = dataset_id, .topic_name = topic_name, .metadata_json = metadata});
  EXPECT_TRUE(topic.has_value()) << topic.error();
  if (!topic.has_value()) {
    return {};
  }
  EXPECT_TRUE(object_store.pushOwned(*topic, timestamp, std::vector<uint8_t>{1}).has_value());
  return *topic;
}

std::size_t mergedSampleCount(PJ::AppSession& session, PJ::DatasetId dataset, const std::string& topic) {
  for (const PJ::TopicId tid : session.sessionManager().dataEngine().listTopics(dataset)) {
    const auto* st = session.sessionManager().dataEngine().getTopicStorage(tid);
    if (st != nullptr && st->descriptor().name == topic) {
      auto series = session.sessionManager().createReader().series(tid, 0);
      return series.has_value() ? series->size() : 0;
    }
  }
  return 0;
}

}  // namespace

// A bulk import (cloud fetch) FOCUSES the playhead: it goes to the import's start, and the range stays the union of
// all data.
TEST(AppSessionTest, FocusPlaybackKeepsTheUnionAndStartsTheImport) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto old_dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "old-wide.mcap"});
  ASSERT_TRUE(old_dataset.has_value()) << old_dataset.error();
  addScalarSamples(session, *old_dataset, "/imu/x", {1'000, 1'000'000'000});
  ASSERT_TRUE(session.seedPlaybackFromSession());

  auto snippet =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "snippet.mcap"});
  ASSERT_TRUE(snippet.has_value()) << snippet.error();
  addScalarSamples(session, *snippet, "/odom/x", {500'000, 600'000});

  EXPECT_TRUE(session.focusPlaybackOnDatasets({*snippet}));
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 1'000.0e-9);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 1.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 500'000.0e-9);
}

// A playhead past the import's end is outside its span: it goes to the import's start, not to its end.
TEST(AppSessionTest, FocusPlaybackStartsAnImportThatEndsBeforeThePlayhead) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto late = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "late.mcap"});
  ASSERT_TRUE(late.has_value()) << late.error();
  addScalarSamples(session, *late, "/imu/x", {2'000'000'000, 3'000'000'000});
  ASSERT_TRUE(session.focusPlaybackOnDatasets({*late}));
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{2.5});

  auto early = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "early.mcap"});
  ASSERT_TRUE(early.has_value()) << early.error();
  addScalarSamples(session, *early, "/odom/x", {500'000'000, 600'000'000});

  EXPECT_TRUE(session.focusPlaybackOnDatasets({*early}));
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 3.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 0.5);
}

// A playhead inside a growing import stays where the user put it when the import re-focuses.
TEST(AppSessionTest, FocusPlaybackKeepsAPlayheadInsideTheGrowingRange) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto growing = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "grow.mcap"});
  ASSERT_TRUE(growing.has_value()) << growing.error();
  addScalarSamples(session, *growing, "/imu/x", {1'000'000'000, 2'000'000'000});
  ASSERT_TRUE(session.focusPlaybackOnDatasets({*growing}));
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{1.5});

  addScalarSamples(session, *growing, "/imu/y", {1'000'000'000, 3'000'000'000});
  EXPECT_TRUE(session.focusPlaybackOnDatasets({*growing}));
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 3.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 1.5);
}

// The range is the union of all data, so the user can scrub past a growing import's tip. The next focus leaves the
// playhead there instead of yanking it back to the import's start.
TEST(AppSessionTest, FocusPlaybackKeepsAPlayheadScrubbedPastAGrowingImport) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto later = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "later.mcap"});
  ASSERT_TRUE(later.has_value()) << later.error();
  addScalarSamples(session, *later, "/imu/x", {5'000'000'000, 9'000'000'000});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());

  auto growing = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "grow.mcap"});
  ASSERT_TRUE(growing.has_value()) << growing.error();
  addScalarSamples(session, *growing, "/odom/x", {1'000'000'000, 2'000'000'000});
  ASSERT_TRUE(session.focusPlaybackOnDatasets({*growing}));
  ASSERT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 1.0);

  session.catalogModel().rebuildFromDatastore();
  session.recomputeRange();
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{2.5});

  addScalarSamples(session, *growing, "/odom/y", {1'000'000'000, 2'200'000'000});
  EXPECT_TRUE(session.focusPlaybackOnDatasets({*growing}));
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 9.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 2.5);
}

// Latched/static objects (tf_static, stale markers) carry payload-embedded stamps far OUTSIDE an import's window: the
// playhead goes to the scalar series' start; objects place it only when the import has no scalar data at all.
TEST(AppSessionTest, FocusPlaybackPrefersScalarBoundsOverObjectStamps) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  auto dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "fetch.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  addScalarSamples(session, *dataset, "/odom/x", {500'000, 600'000});

  // A tf_static-shaped object entry stamped LONG before the window.
  auto object_topic = session.sessionManager().objectStore().registerTopic(
      PJ::ObjectTopicDescriptor{
          .dataset_id = *dataset,
          .topic_name = "/tf_static",
          .metadata_json = R"({"builtin_object_type":"kFrameTransforms"})",
      });
  ASSERT_TRUE(object_topic.has_value()) << object_topic.error();
  ASSERT_TRUE(session.sessionManager().objectStore().pushOwned(*object_topic, 7, std::vector<uint8_t>{1}).has_value());
  session.catalogModel().rebuildFromDatastore();

  EXPECT_TRUE(session.focusPlaybackOnDatasets({*dataset}));
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 500'000.0e-9);

  // Objects still seed when the import carries ONLY objects (a 3D-only fetch).
  auto objects_only =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "cloud-3d.mcap"});
  ASSERT_TRUE(objects_only.has_value()) << objects_only.error();
  auto cloud_topic = session.sessionManager().objectStore().registerTopic(
      PJ::ObjectTopicDescriptor{
          .dataset_id = *objects_only,
          .topic_name = "/points",
          .metadata_json = R"({"builtin_object_type":"kPointCloud"})",
      });
  ASSERT_TRUE(cloud_topic.has_value()) << cloud_topic.error();
  ASSERT_TRUE(
      session.sessionManager().objectStore().pushOwned(*cloud_topic, 42'000, std::vector<uint8_t>{1}).has_value());
  session.catalogModel().rebuildFromDatastore();

  EXPECT_TRUE(session.focusPlaybackOnDatasets({*objects_only}));
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 42'000.0e-9);
}

// A finding's entry sits at kFindingTimestamp, off the data clock: it never stretches the range.
TEST(AppSessionTest, FocusPlaybackSkipsDerivedFindings) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  auto& store = session.sessionManager().objectStore();

  auto dataset =
      session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "cloud-3d.mcap"});
  ASSERT_TRUE(dataset.has_value()) << dataset.error();
  auto cloud = store.registerTopic(
      PJ::ObjectTopicDescriptor{
          .dataset_id = *dataset,
          .topic_name = "/points",
          .metadata_json = R"({"builtin_object_type":"kPointCloud"})",
      });
  auto finding = store.registerTopic(
      PJ::ObjectTopicDescriptor{
          .dataset_id = *dataset,
          .topic_name = "owner/pin/cropped",
          .metadata_json = PJ::derivedTopicMetadata(PJ::sdk::BuiltinObjectType::kPointCloud),
      });
  ASSERT_TRUE(cloud.has_value() && finding.has_value());
  ASSERT_TRUE(store.pushOwned(*cloud, 42'000, std::vector<uint8_t>{1}).has_value());
  ASSERT_TRUE(store.pushOwned(*finding, PJ::kFindingTimestamp, std::vector<uint8_t>{2}).has_value());
  session.catalogModel().rebuildFromDatastore();

  EXPECT_TRUE(session.focusPlaybackOnDatasets({*dataset}));
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 42'000.0e-9);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 42'000.0e-9);
}

TEST(AppSessionMergeTest, CollapsesSelectionIntoMergedAnchor) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // A at display [0, 1e9]; B dragged to display [2e9, 3e9] (raw 5e9..6e9, offset 3e9).
  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 3'000'000'000LL, "/s", {5'000'000'000LL, 6'000'000'000LL});
  session.catalogModel().rebuildFromDatastore();
  // Loader metadata on both contributors: the destructive merge must invalidate
  // every contributor's document, the anchor's included — no single artifact
  // describes the merged result.
  ASSERT_TRUE(session.sessionManager().setDatasetMetadata(a, uR"({"from": "a"})"_s, u"loader"_s).has_value());
  ASSERT_TRUE(session.sessionManager().setDatasetMetadata(b, uR"({"from": "b"})"_s, u"loader"_s).has_value());

  session.mergeDatasets({a, b});
  session.catalogModel().rebuildFromDatastore();
  EXPECT_EQ(session.sessionManager().datasetMetadata(a), nullptr);
  EXPECT_EQ(session.sessionManager().datasetMetadata(b), nullptr);

  // Only the merged anchor remains, relabelled, spanning the arranged union.
  const auto datasets = session.catalogModel().datasets();
  ASSERT_EQ(datasets.size(), 1U);
  EXPECT_EQ(datasets.front().first, a);
  EXPECT_TRUE(datasets.front().second.endsWith("_merged")) << datasets.front().second.toStdString();
  const auto range = session.datasetRawTimeRange(a);
  ASSERT_TRUE(range.has_value());
  EXPECT_EQ(range->min, 0);                // anchor's absolute start
  EXPECT_EQ(range->max, 3'000'000'000LL);  // B folded in at display [2e9,3e9] -> raw 2e9..3e9
  EXPECT_EQ(mergedSampleCount(session, a, "/s"), 4U);
}

// One canonical FrameTransforms topic in `dataset` holding the edge parent->child, stamped `stamp_ns` in both the
// store and the payload.
void addTransformEdge(
    PJ::AppSession& session, PJ::DatasetId dataset, const std::string& parent, const std::string& child,
    PJ::Timestamp stamp_ns) {
  PJ::ObjectStore& store = session.sessionManager().objectStore();
  const auto topic = store.registerTopic(
      PJ::ObjectTopicDescriptor{
          .dataset_id = dataset,
          .topic_name = "/tf",
          .metadata_json = R"({"builtin_object_type":"kFrameTransforms"})",
      });
  ASSERT_TRUE(topic.has_value());
  PJ::sdk::FrameTransforms transforms;
  PJ::sdk::FrameTransform edge;
  edge.timestamp_ns = stamp_ns;
  edge.parent_frame_id = parent;
  edge.child_frame_id = child;
  edge.rotation = {0.0, 0.0, 0.0, 1.0};
  transforms.transforms.push_back(std::move(edge));
  ASSERT_TRUE(store.pushOwned(*topic, stamp_ns, PJ::serializeFrameTransforms(transforms)).has_value());
}

bool resolvesAt(PJ::AppSession& session, PJ::DatasetId dataset, const std::string& child, PJ::Timestamp stamp_ns) {
  return session.transformService()
      ->transformBuffer(dataset)
      ->tryLookupTransform("f0", child, pj::tf::TimePoint{std::chrono::nanoseconds(stamp_ns)}, pj::tf::Clock::kHeader)
      .has_value();
}

TEST(AppSessionTransformsTest, OffUntilEnabledThenSharedWithTheSessionManager) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  EXPECT_EQ(session.transformService(), nullptr);
  EXPECT_EQ(session.sessionManager().transformService(), nullptr);

  session.enableTransforms();
  PJ::TransformService* const transforms = session.transformService();
  ASSERT_NE(transforms, nullptr);
  EXPECT_EQ(session.sessionManager().transformService(), transforms);
  session.enableTransforms();
  EXPECT_EQ(session.transformService(), transforms);
}

// The merge rebuilds the anchor's TF tree from the merged objects: a consumed dataset's edge resolves at its shifted
// time in the anchor, not at its old one.
TEST(AppSessionMergeTest, MergeRebuildsTheAnchorsTransformsWithTheShift) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  session.enableTransforms();

  // A at display [0, 1e9]; B at raw [5e9, 6e9] shown at display [2e9, 3e9]: B folds in 3 s earlier.
  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 3'000'000'000LL, "/s", {5'000'000'000LL, 6'000'000'000LL});
  addTransformEdge(session, a, "f0", "f1", 500'000'000LL);
  addTransformEdge(session, b, "f0", "f2", 5'500'000'000LL);
  session.catalogModel().rebuildFromDatastore();
  ASSERT_FALSE(resolvesAt(session, a, "f2", 2'500'000'000LL));

  ASSERT_EQ(session.mergeDatasets({a, b}), a);

  EXPECT_TRUE(resolvesAt(session, a, "f1", 500'000'000LL));
  EXPECT_TRUE(resolvesAt(session, a, "f2", 2'500'000'000LL));
  EXPECT_FALSE(resolvesAt(session, a, "f2", 2'400'000'000LL)) << "the edge moved to its shifted time";
}

TEST(AppSessionMergeTest, AnchorIsLeftmostInDisplayNotRaw) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // Same raw [0,1e9], but B is dragged 5 s LEFT (offset 5e9 -> display [-5e9,-4e9]),
  // so B is the leftmost-in-display anchor even though A shares its raw start.
  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 5'000'000'000LL, "/s", {0, 1'000'000'000LL});
  session.catalogModel().rebuildFromDatastore();

  session.mergeDatasets({a, b});
  session.catalogModel().rebuildFromDatastore();

  const auto datasets = session.catalogModel().datasets();
  ASSERT_EQ(datasets.size(), 1U);
  EXPECT_EQ(datasets.front().first, b);  // B is the anchor (leftmost in display)
  const auto range = session.datasetRawTimeRange(b);
  ASSERT_TRUE(range.has_value());
  EXPECT_EQ(range->min, 0);  // B's absolute start (A folded in after, shifted +5e9)
  EXPECT_EQ(mergedSampleCount(session, b, "/s"), 4U);
}

TEST(AppSessionMergeTest, NoConflictWhenSharedObjectTopicsSameType) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {2'000'000'000LL, 3'000'000'000LL});
  addObjectTopic(session, a, "/img", PJ::sdk::BuiltinObjectType::kImage);
  addObjectTopic(session, b, "/img", PJ::sdk::BuiltinObjectType::kImage, 2'000'000'000LL);
  session.catalogModel().rebuildFromDatastore();

  EXPECT_TRUE(session.objectMergeConflicts({a, b}).empty());
}

TEST(AppSessionMergeTest, DetectsConflictBetweenSameTypeTopicsWithDifferentPayloadFormats) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // Both "/img" topics are images, but one stores ROS messages and the other canonical
  // serialized images: fused, one side's bytes would reach the other side's decoder.
  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {2'000'000'000LL, 3'000'000'000LL});
  const PJ::DatasetId c = makeShiftedDataset(session, "C", 0, "/s", {4'000'000'000LL, 5'000'000'000LL});
  addObjectTopic(session, a, "/img", PJ::sdk::BuiltinObjectType::kImage, 0, "sensor_msgs/msg/Image");
  addObjectTopic(session, b, "/img", PJ::sdk::BuiltinObjectType::kImage, 2'000'000'000LL);
  addObjectTopic(session, c, "/img", PJ::sdk::BuiltinObjectType::kImage, 4'000'000'000LL, "sensor_msgs/msg/Image");
  session.catalogModel().rebuildFromDatastore();

  const auto conflicts = session.objectMergeConflicts({a, b});
  ASSERT_EQ(conflicts.size(), 1U);
  EXPECT_EQ(conflicts[0].topic_name, "/img");
  EXPECT_EQ(conflicts[0].anchor_format, "cdr:sensor_msgs/msg/Image");
  EXPECT_EQ(conflicts[0].source_format, "");
  // Same format on both sides merges fine.
  EXPECT_TRUE(session.objectMergeConflicts({a, c}).empty());
}

TEST(AppSessionMergeTest, DetectsConflictBetweenTwoSourceOnlyTopics) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // Anchor Z is leftmost-in-display and has NO "/objects"; sources A and B both have "/objects" but
  // disagree on canonical type. The gate must catch this source-vs-source clash even though the anchor
  // lacks the name (else ObjectStore::mergeDatasets would silently fuse incompatible types).
  const PJ::DatasetId z = makeShiftedDataset(session, "Z", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {5'000'000'000LL, 6'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {7'000'000'000LL, 8'000'000'000LL});
  addObjectTopic(session, a, "/objects", PJ::sdk::BuiltinObjectType::kImage, 5'000'000'000LL);
  addObjectTopic(session, b, "/objects", PJ::sdk::BuiltinObjectType::kPointCloud, 7'000'000'000LL);
  session.catalogModel().rebuildFromDatastore();

  const auto conflicts = session.objectMergeConflicts({z, a, b});
  ASSERT_EQ(conflicts.size(), 1U);
  EXPECT_EQ(conflicts[0].topic_name, "/objects");
  EXPECT_EQ(conflicts[0].source_dataset_id, b);
  EXPECT_EQ(conflicts[0].anchor_type, PJ::sdk::BuiltinObjectType::kImage);  // A (first source) set the type
  EXPECT_EQ(conflicts[0].source_type, PJ::sdk::BuiltinObjectType::kPointCloud);
}

TEST(AppSessionMergeTest, DirectMergeWithObjectTypeConflictIsRefused) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {2'000'000'000LL, 3'000'000'000LL});
  const PJ::ObjectTopicId a_topic = addObjectTopic(session, a, "/x", PJ::sdk::BuiltinObjectType::kImage, 100);
  const PJ::ObjectTopicId b_topic =
      addObjectTopic(session, b, "/x", PJ::sdk::BuiltinObjectType::kPointCloud, 2'000'000'100LL);
  session.catalogModel().rebuildFromDatastore();

  EXPECT_EQ(session.mergeDatasets({a, b}), 0U);

  const auto datasets = session.catalogModel().datasets();
  ASSERT_EQ(datasets.size(), 2U);
  EXPECT_TRUE(std::any_of(datasets.begin(), datasets.end(), [a](const auto& dataset) { return dataset.first == a; }));
  EXPECT_TRUE(std::any_of(datasets.begin(), datasets.end(), [b](const auto& dataset) { return dataset.first == b; }));
  for (const auto& [id, label] : datasets) {
    (void)id;
    EXPECT_FALSE(label.endsWith("_merged")) << label.toStdString();
  }
  EXPECT_EQ(mergedSampleCount(session, a, "/s"), 2U);
  EXPECT_EQ(mergedSampleCount(session, b, "/s"), 2U);

  auto& store = session.sessionManager().objectStore();
  const auto a_after = store.findTopic(a, "/x");
  const auto b_after = store.findTopic(b, "/x");
  ASSERT_TRUE(a_after.has_value());
  ASSERT_TRUE(b_after.has_value());
  EXPECT_EQ(a_after->id, a_topic.id);
  EXPECT_EQ(b_after->id, b_topic.id);
  EXPECT_EQ(store.entryCount(*a_after), 1U);
  EXPECT_EQ(store.entryCount(*b_after), 1U);
  const auto a_entry = store.at(*a_after, std::size_t{0});
  const auto b_entry = store.at(*b_after, std::size_t{0});
  ASSERT_TRUE(a_entry.has_value());
  ASSERT_TRUE(b_entry.has_value());
  EXPECT_EQ(a_entry->timestamp, 100);
  EXPECT_EQ(b_entry->timestamp, 2'000'000'100LL);
}

TEST(AppSessionMergeTest, MergeFoldsObjectTopicsIntoAnchor) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {2'000'000'000LL, 3'000'000'000LL});
  addObjectTopic(session, a, "/img", PJ::sdk::BuiltinObjectType::kImage, 100);
  addObjectTopic(session, b, "/img", PJ::sdk::BuiltinObjectType::kImage, 2'000'000'100LL);
  addObjectTopic(session, b, "/cloud", PJ::sdk::BuiltinObjectType::kPointCloud, 4'000'000'000LL);
  session.catalogModel().rebuildFromDatastore();

  PJ::DatasetId emitted_anchor = 0;
  std::vector<PJ::DatasetId> emitted_consumed;
  QObject::connect(
      &session, &PJ::AppSession::datasetsMerged, &session,
      [&](PJ::DatasetId anchor, const QList<PJ::DatasetId>& consumed) {
        emitted_anchor = anchor;
        emitted_consumed.assign(consumed.begin(), consumed.end());
      });

  const PJ::DatasetId anchor = session.mergeDatasets({a, b});
  ASSERT_EQ(anchor, a);

  auto& object_store = session.sessionManager().objectStore();
  const auto img = object_store.findTopic(anchor, "/img");
  ASSERT_TRUE(img.has_value());
  EXPECT_EQ(object_store.entryCount(*img), 2u);
  EXPECT_TRUE(object_store.findTopic(anchor, "/cloud").has_value());
  EXPECT_TRUE(object_store.listTopics(b).empty());

  const auto datasets = session.catalogModel().datasets();
  ASSERT_EQ(datasets.size(), 1U);
  EXPECT_EQ(datasets.front().first, a);
  EXPECT_TRUE(datasets.front().second.endsWith("_merged")) << datasets.front().second.toStdString();
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 4.0);
  EXPECT_EQ(emitted_anchor, a);
  EXPECT_EQ(emitted_consumed, (std::vector<PJ::DatasetId>{b}));
}

TEST(AppSessionMergeTest, MergeRefusedWhileSelectedDatasetStreaming) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {2'000'000'000LL, 3'000'000'000LL});
  session.catalogModel().rebuildFromDatastore();
  session.setActiveStreamingDataset(b);

  EXPECT_EQ(session.activeStreamingDataset(), b);
  EXPECT_EQ(session.mergeDatasets({a, b}), 0U);

  const auto datasets = session.catalogModel().datasets();
  ASSERT_EQ(datasets.size(), 2U);
  EXPECT_TRUE(std::any_of(datasets.begin(), datasets.end(), [a](const auto& dataset) { return dataset.first == a; }));
  EXPECT_TRUE(std::any_of(datasets.begin(), datasets.end(), [b](const auto& dataset) { return dataset.first == b; }));
  for (const auto& [id, label] : datasets) {
    (void)id;
    EXPECT_FALSE(label.endsWith("_merged")) << label.toStdString();
  }
  EXPECT_EQ(mergedSampleCount(session, a, "/s"), 2U);
  EXPECT_EQ(mergedSampleCount(session, b, "/s"), 2U);
}

TEST(AppSessionMergeTest, ObjectOnlyMergeRefreshesRangeWithTimeOffset) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  constexpr PJ::Timestamp kSecond = 1'000'000'000LL;
  const PJ::DatasetId a = makeEmptyShiftedDataset(session, "A", 100 * kSecond);
  const PJ::DatasetId b = makeEmptyShiftedDataset(session, "B", -100 * kSecond);

  auto& store = session.sessionManager().objectStore();
  const PJ::ObjectTopicId a_topic =
      addObjectTopic(session, a, "/obj", PJ::sdk::BuiltinObjectType::kImage, 100 * kSecond);
  ASSERT_TRUE(store.pushOwned(a_topic, 200 * kSecond, std::vector<uint8_t>{2}).has_value());
  const PJ::ObjectTopicId b_topic = addObjectTopic(session, b, "/obj", PJ::sdk::BuiltinObjectType::kImage, 0);
  ASSERT_TRUE(store.pushOwned(b_topic, 10 * kSecond, std::vector<uint8_t>{3}).has_value());

  session.catalogModel().rebuildFromDatastore();
  session.sessionManager().setUseTimeOffset(true);
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 0.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 110.0);

  const PJ::DatasetId anchor = session.mergeDatasets({a, b});
  ASSERT_EQ(anchor, a);

  const auto raw_range = session.datasetRawTimeRange(anchor);
  ASSERT_TRUE(raw_range.has_value());
  EXPECT_EQ(raw_range->min, 100 * kSecond);
  EXPECT_EQ(raw_range->max, 210 * kSecond);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, -100.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 10.0);
}

// Byte-exact numerical check of the merged object data through the full runtime
// merge path: distinct payloads at known timestamps, with B display-shifted +2s
// so the merge rebases B's raw object timestamps by -2s. The merged topic must be
// the union of both sources' entries, ordered by (shifted) timestamp, with every
// payload value preserved.
TEST(AppSessionMergeTest, MergedObjectDataIsNumericallyCorrect) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // A is the anchor (display start 0); B is shifted +2s in display, so the merge
  // applies raw_shift = anchor_offset - B_offset = -2s to B's object timestamps.
  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 10'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 2'000'000'000LL, "/s", {5'000'000'000LL, 6'000'000'000LL});

  auto& store = session.sessionManager().objectStore();
  const auto reg = [&store](PJ::DatasetId ds) {
    auto id = store.registerTopic(
        PJ::ObjectTopicDescriptor{
            .dataset_id = ds, .topic_name = "/obj", .metadata_json = R"({"builtin_object_type":"kImage"})"});
    EXPECT_TRUE(id.has_value()) << (id.has_value() ? "" : id.error());
    return *id;
  };
  const auto push = [&store](PJ::ObjectTopicId id, PJ::Timestamp ts, uint8_t byte) {
    EXPECT_TRUE(store.pushOwned(id, ts, std::vector<uint8_t>{byte}).has_value());
  };
  const auto a_obj = reg(a);
  push(a_obj, 4'000'000'000LL, 0xA1);
  push(a_obj, 8'000'000'000LL, 0xA2);
  const auto b_obj = reg(b);
  push(b_obj, 7'000'000'000LL, 0xB1);  // -2s shift -> 5s
  push(b_obj, 9'000'000'000LL, 0xB2);  // -2s shift -> 7s

  session.catalogModel().rebuildFromDatastore();
  const PJ::DatasetId anchor = session.mergeDatasets({a, b});
  ASSERT_EQ(anchor, a);

  const auto merged = store.findTopic(anchor, "/obj");
  ASSERT_TRUE(merged.has_value());
  ASSERT_EQ(store.entryCount(*merged), 4u);

  struct Expected {
    PJ::Timestamp ts;
    uint8_t byte;
  };
  const std::vector<Expected> expected = {
      {4'000'000'000LL, 0xA1},  // A @ 4s
      {5'000'000'000LL, 0xB1},  // B raw 7s, rebased -2s
      {7'000'000'000LL, 0xB2},  // B raw 9s, rebased -2s
      {8'000'000'000LL, 0xA2},  // A @ 8s
  };
  for (std::size_t i = 0; i < expected.size(); ++i) {
    const auto entry = store.at(*merged, i);
    ASSERT_TRUE(entry.has_value()) << "missing merged entry " << i;
    EXPECT_EQ(entry->timestamp, expected[i].ts) << "timestamp mismatch at index " << i;
    ASSERT_EQ(entry->payload.bytes.size(), 1u);
    EXPECT_EQ(entry->payload.bytes[0], expected[i].byte) << "payload mismatch at index " << i;
  }
  // The non-anchor source's /obj is folded away after the fuse.
  EXPECT_FALSE(store.findTopic(b, "/obj").has_value());
}

TEST(AppSessionMergeTest, DetectsConflictOnSharedNameDifferentType) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {2'000'000'000LL, 3'000'000'000LL});
  addObjectTopic(session, a, "/x", PJ::sdk::BuiltinObjectType::kImage);
  addObjectTopic(session, b, "/x", PJ::sdk::BuiltinObjectType::kPointCloud, 2'000'000'000LL);
  session.catalogModel().rebuildFromDatastore();

  const auto conflicts = session.objectMergeConflicts({b, a});
  ASSERT_EQ(conflicts.size(), 1U);
  EXPECT_EQ(conflicts[0].topic_name, "/x");
  EXPECT_EQ(conflicts[0].source_dataset_id, b);
  EXPECT_EQ(conflicts[0].anchor_type, PJ::sdk::BuiltinObjectType::kImage);
  EXPECT_EQ(conflicts[0].source_type, PJ::sdk::BuiltinObjectType::kPointCloud);
}

// Merging concatenates same-named marker topics under the anchor's description, so two
// that describe different sets (another target or owner) are a conflict; equal ones merge.
TEST(AppSessionMergeTest, DetectsConflictBetweenSameNamedMarkerTopicsWithDifferentDescriptions) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {2'000'000'000LL, 3'000'000'000LL});
  const PJ::DatasetId c = makeShiftedDataset(session, "C", 0, "/s", {4'000'000'000LL, 5'000'000'000LL});
  auto& object_store = session.sessionManager().objectStore();
  const std::string name = PJ::sdk::markerObjectTopicName("x");
  const auto register_marker_topic = [&](PJ::DatasetId dataset, const PJ::MarkerTopicInfo& info) {
    EXPECT_TRUE(object_store
                    .registerTopic(
                        {.dataset_id = dataset, .topic_name = name, .metadata_json = PJ::markerTopicMetadataJson(info)})
                    .has_value());
  };
  register_marker_topic(a, {PJ::MarkerScopeKind::kSeries, "x", "plug/g"});
  register_marker_topic(b, {PJ::MarkerScopeKind::kSeries, "y", "plug/g"});
  register_marker_topic(c, {PJ::MarkerScopeKind::kSeries, "x", "plug/g"});
  session.catalogModel().rebuildFromDatastore();

  const auto conflicts = session.objectMergeConflicts({a, b});
  ASSERT_EQ(conflicts.size(), 1U);
  EXPECT_EQ(conflicts[0].topic_name, name);
  EXPECT_EQ(conflicts[0].source_dataset_id, b);
  EXPECT_TRUE(conflicts[0].marker_description_differs);
  EXPECT_TRUE(session.objectMergeConflicts({a, c}).empty());
}

TEST(AppSessionMergeTest, SingleSelectionIsNoOp) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  session.catalogModel().rebuildFromDatastore();

  session.mergeDatasets({a});  // < 2 datasets -> nothing happens
  session.catalogModel().rebuildFromDatastore();

  const auto datasets = session.catalogModel().datasets();
  ASSERT_EQ(datasets.size(), 1U);
  EXPECT_FALSE(datasets.front().second.endsWith("_merged"));
}

TEST(AppSessionMergeTest, DataLessDatasetInSelectionIsIgnoredForAnchor) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});  // display [0,1]
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {2'000'000'000LL, 3'000'000'000LL});  // [2,3]
  // C is registered but carries NO samples -> no time-bearing data (exercises the
  // datasetRawTimeRange-returns-nullopt continue branch in the anchor pick).
  auto c_domain = session.sessionManager().dataEngine().createTimeDomain("C_domain");
  ASSERT_TRUE(c_domain.has_value());
  auto c = session.sessionManager().dataEngine().createDataset(
      PJ::DatasetDescriptor{.source_name = "C", .time_domain_id = *c_domain});
  ASSERT_TRUE(c.has_value());
  session.catalogModel().rebuildFromDatastore();

  const PJ::DatasetId anchor = session.mergeDatasets({a, *c, b});
  session.catalogModel().rebuildFromDatastore();

  EXPECT_EQ(anchor, a);                                // A is leftmost-in-display; data-less C can never anchor
  EXPECT_EQ(mergedSampleCount(session, a, "/s"), 4U);  // A's 2 + B's 2; C adds nothing
}

TEST(AppSessionMergeTest, RejectedMergeLeavesCatalogConsistentWithStore) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId a = makeShiftedDataset(session, "A", 0, "/s", {0, 1'000'000'000LL});
  const PJ::DatasetId b = makeShiftedDataset(session, "B", 0, "/s", {2'000'000'000LL, 3'000'000'000LL});
  session.catalogModel().rebuildFromDatastore();

  // A duplicated source makes the engine REJECT the merge (nothing mutated in the
  // store). The catalog must be left intact rather than removing B — otherwise B
  // would vanish from the UI while its data still lives in the store.
  const PJ::DatasetId anchor = session.mergeDatasets({a, b, b});
  session.catalogModel().rebuildFromDatastore();

  EXPECT_EQ(anchor, 0U);  // no-op
  const auto datasets = session.catalogModel().datasets();
  EXPECT_EQ(datasets.size(), 2U);  // both datasets still present
  for (const auto& [id, label] : datasets) {
    EXPECT_FALSE(label.endsWith("_merged")) << label.toStdString();
  }
  EXPECT_TRUE(session.datasetRawTimeRange(b).has_value());  // B's data still live
}

TEST(AppSessionTest, RecomputeRangeMovesRangeButNeverCurrentTime) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // Seed a dataset (display [0,10]) and park the playhead at an interior 4.0 s.
  const PJ::DatasetId ds = makeShiftedDataset(session, "A", 0, "/s", {0, 10'000'000'000LL});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{4.0});
  ASSERT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 4.0);

  // Shift the offset so the union range moves to display [-2,8] (still around 4.0).
  // recomputeRange is the live-drag path: it must move the RANGE and return the
  // new min, but NEVER re-snap currentTime (the property the whole design guards).
  session.sessionManager().setDisplayOffset(ds, PJ::DisplayOffset{PJ::Duration{2'000'000'000LL}});
  const auto new_min = session.recomputeRange();
  ASSERT_TRUE(new_min.has_value());
  EXPECT_DOUBLE_EQ(new_min->value, -2.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, -2.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 8.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 4.0);  // unchanged: no snap
}

namespace {

constexpr PJ::Timestamp kSecond = 1'000'000'000LL;

void removeDatasetEverywhere(PJ::AppSession& session, PJ::DatasetId dataset_id) {
  ASSERT_TRUE(session.catalogModel().removeDataset(dataset_id));
  session.sessionManager().removeDataset(dataset_id);
  session.catalogModel().rebuildFromDatastore();
}

// Counts the origin moves; AppSession shifts the playhead on each.
void countOriginMoves(PJ::AppSession& session, int* reframes) {
  QObject::connect(
      &session.sessionManager(), qOverload<>(&PJ::SessionManager::displayOffsetChanged), &session,
      [reframes]() { ++*reframes; });
}

constexpr PJ::Timestamp kEpoch = 1'700'000'000LL * kSecond;

// Catalog keys of `topic`'s items in `dataset`, for trashing them.
std::vector<QString> catalogKeysOf(PJ::AppSession& session, PJ::DatasetId dataset, QLatin1StringView topic) {
  std::vector<QString> keys;
  for (const PJ::CatalogItem& item : session.catalogModel().items()) {
    if (item.dataset_id == dataset && item.topic_name == topic) {
      keys.push_back(item.key);
    }
  }
  return keys;
}

}  // namespace

// A replacing reload empties its dataset until the refill lands; the range recomputed meanwhile (every ingest notify
// does) must not shrink to the other datasets' extent, or the playhead is clamped there and stays after the refill.
TEST(AppSessionTest, RefillKeepsPlayheadInsideAnotherDatasetsShorterRange) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  makeShiftedDataset(session, "short", 0, "/s", {0, 2 * kSecond});
  const PJ::DatasetId reloaded = makeShiftedDataset(session, "long", 0, "/s", {0, 1000 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{500.0});

  {
    PJ::RefillGuard refill = session.sessionManager().beginRefill(reloaded);
    EXPECT_TRUE(session.sessionManager().refillOpen(reloaded));
    session.recomputeRange();
    EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 1000.0);
    EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 500.0);
    addScalarSamples(session, reloaded, "/s", {0, 1000 * kSecond});
    refill.commit();
  }
  EXPECT_FALSE(session.sessionManager().refillOpen(reloaded));
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 1000.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 500.0);
}

// A large single file refills progressively: a progress tick that has landed only the start of the data must not
// clamp the playhead to it.
TEST(AppSessionTest, RefillKeepsPlayheadPastAPartialRefillOfTheOnlyDataset) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId reloaded = makeShiftedDataset(session, "only", 0, "/s", {0, 1000 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{500.0});

  {
    PJ::RefillGuard refill = session.sessionManager().beginRefill(reloaded);
    session.recomputeRange();
    addScalarSamples(session, reloaded, "/s", {0, 50 * kSecond});
    session.recomputeRange();
    EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 500.0);
    addScalarSamples(session, reloaded, "/s", {1000 * kSecond});
    refill.commit();
  }
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 1000.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 500.0);
}

// The held extent ends at the commit, which recomputes the range itself: a reload into a shorter file shrinks the
// range and clamps the playhead.
TEST(AppSessionTest, RefillCommitShrinksToAShorterReload) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  makeShiftedDataset(session, "short", 0, "/s", {0, 2 * kSecond});
  const PJ::DatasetId reloaded = makeShiftedDataset(session, "long", 0, "/s", {0, 1000 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{500.0});

  {
    PJ::RefillGuard refill = session.sessionManager().beginRefill(reloaded);
    session.recomputeRange();
    addScalarSamples(session, reloaded, "/s", {0, 300 * kSecond});
    refill.commit();
  }
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 300.0) << "the commit recomputes the range";
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 300.0);
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 300.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 300.0);
}

// A rollback closes the refill and recomputes the range itself, without an ingest notify (an object-only dataset's
// rollback notifies none). The stale range set below is what nothing else would correct.
TEST(AppSessionTest, RefillRollbackClosesTheRefillAndRecomputesTheRange) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  makeShiftedDataset(session, "short", 0, "/s", {0, 2 * kSecond});
  const PJ::DatasetId reloaded = makeShiftedDataset(session, "long", 0, "/s", {0, 1000 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{500.0});

  {
    PJ::RefillGuard refill = session.sessionManager().beginRefill(reloaded);
    session.recomputeRange();
    addScalarSamples(session, reloaded, "/s", {0, 100 * kSecond});
    session.playbackEngine().setRange(PJ::displayRange(0.0, 5.0));  // a range nothing recomputed since
  }
  EXPECT_FALSE(session.sessionManager().refillOpen(reloaded));
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 1000.0) << "the rollback recomputes the range";

  removeDatasetEverywhere(session, reloaded);
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 2.0);
}

// Only the refilled dataset's own extent is held: another dataset removed during the refill stops counting.
TEST(AppSessionTest, RefillDoesNotHoldARemovedDatasetsExtent) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId reloaded = makeShiftedDataset(session, "short", 0, "/s", {0, 2 * kSecond});
  const PJ::DatasetId removed = makeShiftedDataset(session, "long", 0, "/s", {0, 1000 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{1.0});

  PJ::RefillGuard refill = session.sessionManager().beginRefill(reloaded);
  removeDatasetEverywhere(session, removed);
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 2.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 1.0);
  addScalarSamples(session, reloaded, "/s", {0, 2 * kSecond});
  refill.commit();
}

// With "Use time offset" on, emptying the earliest dataset must not move the time origin to another dataset's start:
// AppSession shifts the playhead by every origin move.
TEST(AppSessionTest, RefillKeepsTheTimeOriginAndThePlayhead) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::SessionManager& manager = session.sessionManager();
  PJ::PlaybackEngine& engine = session.playbackEngine();
  manager.setUseTimeOffset(true);

  const PJ::DatasetId reloaded = makeShiftedDataset(session, "long", 0, "/s", {kEpoch, kEpoch + 1000 * kSecond});
  makeShiftedDataset(session, "late", 0, "/s", {kEpoch + 900 * kSecond, kEpoch + 902 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  ASSERT_EQ(manager.globalTimeReference(), kEpoch);
  engine.setCurrentTime(PJ::DisplaySeconds{500.0});

  int reframes = 0;
  countOriginMoves(session, &reframes);

  {
    PJ::RefillGuard refill = manager.beginRefill(reloaded);
    EXPECT_EQ(manager.globalTimeReference(), kEpoch);
    session.recomputeRange();
    EXPECT_DOUBLE_EQ(engine.currentTime().value, 500.0);
    addScalarSamples(session, reloaded, "/s", {kEpoch, kEpoch + 1000 * kSecond});
    refill.commit();
  }
  manager.refreshDatasetTimeReference(reloaded);  // FileLoader's commit seam
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_EQ(manager.globalTimeReference(), kEpoch);
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 500.0);
  EXPECT_EQ(reframes, 0);
}

// A reload that starts later moves the origin once, at the commit, and the playhead stays on the same instant.
TEST(AppSessionTest, RefillCommitThatMovesTheOriginReframesOnce) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::SessionManager& manager = session.sessionManager();
  PJ::PlaybackEngine& engine = session.playbackEngine();
  manager.setUseTimeOffset(true);

  const PJ::DatasetId reloaded = makeShiftedDataset(session, "long", 0, "/s", {kEpoch, kEpoch + 1000 * kSecond});
  makeShiftedDataset(session, "late", 0, "/s", {kEpoch + 900 * kSecond, kEpoch + 902 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  engine.setCurrentTime(PJ::DisplaySeconds{500.0});
  int reframes = 0;
  countOriginMoves(session, &reframes);

  {
    PJ::RefillGuard refill = manager.beginRefill(reloaded);
    session.recomputeRange();
    addScalarSamples(session, reloaded, "/s", {kEpoch + 100 * kSecond, kEpoch + 1000 * kSecond});
    EXPECT_EQ(reframes, 0) << "the origin is held until the refill closes";
    refill.commit();
  }
  manager.refreshDatasetTimeReference(reloaded);  // FileLoader's commit seam
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_EQ(manager.globalTimeReference(), kEpoch + 100 * kSecond);
  EXPECT_EQ(reframes, 1);
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 400.0) << "the same instant in the new frame";
}

// A rollback restores the prior data without reframing: while it restores, the dataset's earliest sample (an object
// entry here) is momentarily missing, and re-pinning the origin from that state would move it twice.
TEST(AppSessionTest, RefillRollbackDoesNotReframe) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::SessionManager& manager = session.sessionManager();
  PJ::PlaybackEngine& engine = session.playbackEngine();
  manager.setUseTimeOffset(true);

  const PJ::DatasetId reloaded =
      makeShiftedDataset(session, "long", 0, "/s", {kEpoch + 10 * kSecond, kEpoch + 1000 * kSecond});
  const auto camera = manager.objectStore().registerTopic(
      PJ::ObjectTopicDescriptor{
          .dataset_id = reloaded, .topic_name = "/camera", .metadata_json = R"({"builtin_object_type":"kImage"})"});
  ASSERT_TRUE(camera.has_value()) << camera.error();
  ASSERT_TRUE(manager.objectStore().pushOwned(*camera, kEpoch, std::vector<uint8_t>{1}).has_value());
  manager.refreshDatasetTimeReference(reloaded);  // a direct store write notifies nothing; a loader re-pins
  makeShiftedDataset(session, "late", 0, "/s", {kEpoch + 900 * kSecond, kEpoch + 902 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  ASSERT_EQ(manager.globalTimeReference(), kEpoch);
  engine.setCurrentTime(PJ::DisplaySeconds{500.0});
  int reframes = 0;
  countOriginMoves(session, &reframes);

  {
    PJ::RefillGuard refill = manager.beginRefill(reloaded);
    const auto added = manager.objectStore().registerTopic(
        PJ::ObjectTopicDescriptor{
            .dataset_id = reloaded, .topic_name = "/added", .metadata_json = R"({"builtin_object_type":"kImage"})"});
    ASSERT_TRUE(added.has_value()) << added.error();
    ASSERT_TRUE(manager.objectStore().pushOwned(*added, kEpoch + 50 * kSecond, std::vector<uint8_t>{1}).has_value());
  }
  EXPECT_EQ(manager.globalTimeReference(), kEpoch);
  EXPECT_EQ(reframes, 0);
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 500.0);
}

// A static reference (a point cloud at [0,0]) never sets the origin or the range; emptying it for a reload must not
// make it count.
TEST(AppSessionTest, RefillOfAStaticReferenceKeepsTheOriginAndTheRange) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  auto& manager = session.sessionManager();
  const auto cloud_dataset = manager.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "map.ply"});
  ASSERT_TRUE(cloud_dataset);
  const auto cloud =
      manager.objectStore().registerTopic({*cloud_dataset, "/map", R"({"builtin_object_type":"kPointCloud"})"});
  ASSERT_TRUE(cloud);
  ASSERT_TRUE(manager.objectStore().pushOwned(*cloud, 0, std::vector<uint8_t>{1}));
  addScalarSamples(session, *cloud_dataset, "/point_count", {0});
  const auto recording = manager.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "drive.mcap"});
  ASSERT_TRUE(recording);
  addScalarSamples(session, *recording, "/signal", {100 * kSecond, 110 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  manager.setUseTimeOffset(true);
  session.recomputeRange();
  ASSERT_EQ(manager.globalTimeReference(), 100 * kSecond);
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{5.0});

  {
    PJ::RefillGuard refill = manager.beginRefill(*cloud_dataset);
    session.recomputeRange();
    EXPECT_EQ(manager.globalTimeReference(), 100 * kSecond);
    EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMin().value, 0.0);
    EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 10.0);
    EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 5.0);
  }
  EXPECT_EQ(manager.globalTimeReference(), 100 * kSecond);
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 10.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 5.0);
}

// The held extent is what the timeline showed: a trashed topic of the reloading dataset does not stretch it.
TEST(AppSessionTest, RefillHoldsOnlyTheVisibleExtent) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  makeShiftedDataset(session, "short", 0, "/s", {0, 2 * kSecond});
  const PJ::DatasetId reloaded = makeShiftedDataset(session, "long", 0, "/a", {0, 300 * kSecond});
  addScalarSamples(session, reloaded, "/b", {0, 1000 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  session.catalogModel().removeItems(catalogKeysOf(session, reloaded, "/b"_L1));
  ASSERT_TRUE(session.seedPlaybackFromSession());
  ASSERT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 300.0);
  session.playbackEngine().setCurrentTime(PJ::DisplaySeconds{100.0});

  PJ::RefillGuard refill = session.sessionManager().beginRefill(reloaded);
  session.recomputeRange();
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 300.0);
  EXPECT_DOUBLE_EQ(session.playbackEngine().currentTime().value, 100.0);
  refill.commit();
}

// The reloading dataset itself removed mid-refill stops counting.
TEST(AppSessionTest, RefillDoesNotHoldTheExtentOfTheReloadingDatasetOnceRemoved) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  makeShiftedDataset(session, "short", 0, "/s", {0, 2 * kSecond});
  const PJ::DatasetId reloaded = makeShiftedDataset(session, "long", 0, "/s", {0, 1000 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());

  PJ::RefillGuard refill = session.sessionManager().beginRefill(reloaded);
  removeDatasetEverywhere(session, reloaded);
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 2.0);
  refill.commit();
}

// A merge waits for a refill: it would consume or re-anchor the dataset the refill writes into. Refused, the reloading
// dataset keeps counting with its held extent.
TEST(AppSessionTest, AMergeOfADatasetUnderRefillIsRefused) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  const PJ::DatasetId anchor = makeShiftedDataset(session, "short", 0, "/s", {0, 2 * kSecond});
  const PJ::DatasetId reloaded = makeShiftedDataset(session, "long", 0, "/t", {0, 1000 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());

  PJ::RefillGuard refill = session.sessionManager().beginRefill(reloaded);
  EXPECT_EQ(session.mergeDatasets({anchor, reloaded}), 0U);
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(session.playbackEngine().rangeMax().value, 1000.0);
  refill.commit();
}

// Data replaced without the catalog ever emptying (a browser preset loads the next one's files, then removes the
// previous ones): once no dataset the playhead was seeded on is left, the next seed snaps it to the new data's start
// instead of clamping a stale time to the new range's edge.
TEST(AppSessionTest, PlayheadSnapsToNewDataOnceItsSeedDatasetsAreGone) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::PlaybackEngine& engine = session.playbackEngine();

  const PJ::DatasetId first = makeShiftedDataset(session, "first", 0, "/s", {100 * kSecond, 200 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  engine.setCurrentTime(PJ::DisplaySeconds{150.0});

  makeShiftedDataset(session, "earlier", 0, "/s", {10 * kSecond, 20 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 150.0) << "a second dataset does not move the playhead";

  removeDatasetEverywhere(session, first);
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(engine.rangeMin().value, 10.0);
  EXPECT_DOUBLE_EQ(engine.rangeMax().value, 20.0);
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 10.0) << "not clamped to the new data's end";
}

// A merge keeps the playhead's seeding: the anchor carries on for the datasets it consumed.
TEST(AppSessionTest, MergeKeepsThePlayheadSeededOnTheAnchor) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::PlaybackEngine& engine = session.playbackEngine();

  const PJ::DatasetId seeded = makeShiftedDataset(session, "seeded", 0, "/s", {1 * kSecond, 10 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  engine.setCurrentTime(PJ::DisplaySeconds{5.0});
  const PJ::DatasetId anchor = makeShiftedDataset(session, "anchor", 0, "/t", {0, 2 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_EQ(session.mergeDatasets({seeded, anchor}), anchor);

  makeShiftedDataset(session, "later", 0, "/u", {20 * kSecond, 30 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 5.0);
}

// The shell does not seed while a stream is followed (live-follow drives the playhead), so the followed stream joins
// the seeding: removing the file seeded before it, then loading another, keeps the playhead.
TEST(AppSessionTest, FollowedStreamKeepsThePlayheadSeeded) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::PlaybackEngine& engine = session.playbackEngine();

  const PJ::DatasetId file = makeShiftedDataset(session, "file", 0, "/s", {0, 50 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  const PJ::DatasetId stream = makeShiftedDataset(session, "stream", 0, "/live", {100 * kSecond, 200 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  session.setActiveStreamingDataset(stream);
  session.recomputeRange();
  engine.setCurrentTime(PJ::DisplaySeconds{150.0});

  removeDatasetEverywhere(session, file);
  session.setActiveStreamingDataset(0);
  makeShiftedDataset(session, "next", 0, "/s", {300 * kSecond, 400 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 150.0) << "an added dataset does not move the playhead";
}

// A stopped stream still holds the playhead's seeding: removing the file seeded before it keeps the playhead.
TEST(AppSessionTest, StoppedStreamKeepsThePlayheadSeeded) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::PlaybackEngine& engine = session.playbackEngine();

  const PJ::DatasetId file = makeShiftedDataset(session, "file", 0, "/s", {0, 50 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  const PJ::DatasetId stream = makeShiftedDataset(session, "stream", 0, "/live", {100 * kSecond, 200 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  session.setActiveStreamingDataset(stream);
  session.setActiveStreamingDataset(0);
  ASSERT_TRUE(session.seedPlaybackFromSession());
  engine.setCurrentTime(PJ::DisplaySeconds{200.0});

  removeDatasetEverywhere(session, file);
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 200.0) << "not moved from the stream's tip to its start";
}

// A stream-only session is not seeded: the first file loaded after it still snaps the playhead to the data's start.
TEST(AppSessionTest, StreamOnlySessionStillSnapsOnItsFirstFile) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::PlaybackEngine& engine = session.playbackEngine();

  const PJ::DatasetId stream = makeShiftedDataset(session, "stream", 0, "/live", {100 * kSecond, 200 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  session.setActiveStreamingDataset(stream);
  session.setActiveStreamingDataset(0);
  engine.setCurrentTime(PJ::DisplaySeconds{180.0});

  makeShiftedDataset(session, "file", 0, "/s", {50 * kSecond, 60 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 50.0) << "snapped to the union's start";
}

// A followed stream that has received no data yet (only advertised topics) does not hold the seeding: data replaced
// under it still starts at the new data.
TEST(AppSessionTest, FollowedStreamWithoutDataDoesNotHoldTheSeeding) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::PlaybackEngine& engine = session.playbackEngine();

  const PJ::DatasetId file = makeShiftedDataset(session, "file", 0, "/s", {0, 50 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  ASSERT_TRUE(session.seedPlaybackFromSession());
  const PJ::DatasetId stream = makeEmptyShiftedDataset(session, "stream", 0);
  session.catalogModel().setAdvertisedTopics(stream, {{.topic_name = "/odom"}});
  session.setActiveStreamingDataset(stream);
  engine.setCurrentTime(PJ::DisplaySeconds{40.0});

  removeDatasetEverywhere(session, file);
  makeShiftedDataset(session, "next", 0, "/s", {30 * kSecond, 80 * kSecond});
  session.catalogModel().rebuildFromDatastore();
  session.catalogModel().setAdvertisedTopics(stream, {{.topic_name = "/odom"}});
  ASSERT_TRUE(session.seedPlaybackFromSession());
  EXPECT_DOUBLE_EQ(engine.currentTime().value, 30.0) << "the new data's start, not the old time clamped into it";
}

// Automatic marker runs follow demand: a generator on a demand-capable streaming
// dataset stays stale while nothing displays that dataset, and runs as soon as a
// display reference arrives, with no further ingest.
TEST(AppSessionTest, MarkerRulesRunWhenTheirStreamingDatasetBecomesDemanded) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  constexpr PJ::DatasetId kStream = 7;
  session.catalogModel().setPerTopicPauseCapable(kStream, true);
  PJ::BatchEngine& engine = session.sessionManager().batchEngine();
  engine.setResolver(
      [](PJ::DatasetId, const std::string& key,
         const PJ::BatchEngine::Window&) -> std::optional<PJ::BatchEngine::ResolvedSeries> {
        if (key != "in") {
          return std::nullopt;
        }
        return PJ::BatchEngine::ResolvedSeries{.timestamps = {0.0}, .values = {1.0}};
      });
  engine.setReloadHz(20.0);  // 50 ms period
  PJ::BatchEngine::GeneratorRecipe recipe;
  recipe.id = "plug/gen";
  recipe.dataset_id = kStream;
  recipe.inputs = {"in"};
  recipe.outputs = {"in"};
  recipe.script = "createMarker(0.0)\n";
  ASSERT_TRUE(engine.upsertGenerator(recipe).has_value());
  ASSERT_EQ(engine.recomputeForChangedInputs({"in"}, kStream).size(), 1u);

  PJ::test::pumpFor(200);
  EXPECT_TRUE(engine.isStale("plug/gen")) << "nothing displays the stream";

  session.topicDemandTracker().addReference(kStream, u"in"_s);
  PJ::test::pumpUntil([&engine] { return !engine.isStale("plug/gen"); });
  EXPECT_FALSE(engine.isStale("plug/gen")) << "a display reference arrived";
}

// A display reference on a topic that already streams (forced, or infrastructure)
// leaves the active set unchanged, yet it is what makes the dataset demanded: the
// stale rule must wake on it.
TEST(AppSessionTest, MarkerRulesWakeWhenAnAlreadyActiveTopicGetsDisplayed) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  constexpr PJ::DatasetId kStream = 7;
  session.catalogModel().setPerTopicPauseCapable(kStream, true);
  PJ::BatchEngine& engine = session.sessionManager().batchEngine();
  engine.setResolver(
      [](PJ::DatasetId, const std::string& key,
         const PJ::BatchEngine::Window&) -> std::optional<PJ::BatchEngine::ResolvedSeries> {
        if (key != "in") {
          return std::nullopt;
        }
        return PJ::BatchEngine::ResolvedSeries{.timestamps = {0.0}, .values = {1.0}};
      });
  engine.setReloadHz(20.0);  // 50 ms period
  PJ::BatchEngine::GeneratorRecipe recipe;
  recipe.id = "plug/gen";
  recipe.dataset_id = kStream;
  recipe.inputs = {"in"};
  recipe.outputs = {"in"};
  recipe.script = "createMarker(0.0)\n";
  ASSERT_TRUE(engine.upsertGenerator(recipe).has_value());
  session.topicDemandTracker().setTopicForced(kStream, u"in"_s, true);
  ASSERT_EQ(engine.recomputeForChangedInputs({"in"}, kStream).size(), 1u);
  PJ::test::pumpFor(200);
  ASSERT_TRUE(engine.isStale("plug/gen")) << "forced streaming is not a display";

  session.topicDemandTracker().addReference(kStream, u"in"_s);
  PJ::test::pumpUntil([&engine] { return !engine.isStale("plug/gen"); });
  EXPECT_FALSE(engine.isStale("plug/gen")) << "the topic is displayed now";
}

// The marker-input resolver AppSession installs reads a series across its chunks in
// time order, as the plots do, and only the recipe's window when it has one.
TEST(AppSessionTest, MarkerResolverReadsAMultiChunkSeriesAndItsWindow) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  PJ::SessionManager& manager = session.sessionManager();
  const auto dataset = manager.dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "a.mcap"});
  ASSERT_TRUE(dataset.has_value());
  PJ::DataWriter writer = manager.dataEngine().createWriter();
  auto handle = writer.registerScalarSeries(*dataset, "/sig", PJ::NumericType::kFloat64);
  ASSERT_TRUE(handle.has_value()) << handle.error();
  constexpr int kChunks = 3;
  constexpr int kRowsPerChunk = 10;
  for (int chunk = 0; chunk < kChunks; ++chunk) {
    for (int row = 0; row < kRowsPerChunk; ++row) {
      const int sample = chunk * kRowsPerChunk + row;
      writer.appendScalar(*handle, sample, sample * 0.5);
    }
    ASSERT_FALSE(manager.commitChunks(writer.flushAll()).empty());
  }
  session.catalogModel().rebuildFromDatastore();

  PJ::BatchEngine::GeneratorRecipe recipe;
  recipe.id = "plug/every";
  recipe.dataset_id = *dataset;
  recipe.inputs = {PJ::sdk::markerSeriesKey("/sig", "value")};
  recipe.outputs = {"marks"};
  recipe.script = R"(
    local s = series("/sig/value")
    for i = 0, s:size() - 1 do
      local p = s:at(i)
      createMarker(p.t, p.v)
    end
  )";
  const auto expect_samples = [&](int first, int last) {
    const auto markers = PJ::test::readMarkerUnion(manager.objectStore(), *dataset, "marks").markers;
    ASSERT_EQ(markers.size(), static_cast<std::size_t>(last - first + 1));
    for (int sample = first; sample <= last; ++sample) {
      EXPECT_EQ(markers[sample - first].t_start, sample);
      EXPECT_DOUBLE_EQ(markers[sample - first].value_low, sample * 0.5);
    }
  };

  const auto whole = manager.batchEngine().upsertGenerator(recipe);
  ASSERT_TRUE(whole.has_value()) << whole.error();
  expect_samples(0, kChunks * kRowsPerChunk - 1);

  recipe.window = std::pair<PJ::Timestamp, PJ::Timestamp>{5, 24};  // spans all three chunks
  const auto windowed = manager.batchEngine().upsertGenerator(recipe);
  ASSERT_TRUE(windowed.has_value()) << windowed.error();
  expect_samples(5, 24);
}

// --- Rows a load publishes as it goes ---

// A file load or a toolbox import writes its rows straight into the engine (the write host's flush), then reports
// progress through updateIngest, which publishes them. The rows reach the eager filters and the marker rules as a
// commitChunks would hand them, or a filter applied mid-load stops at the rows present when it was applied. The
// filters advance in time slices, so the checks read their outputs once the derived series settled.
class ProgressivePublishTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(dir_.isValid());
    session_ = std::make_unique<PJ::AppSession>(dir_.path());
    const auto dataset = manager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = "big.mcap"});
    ASSERT_TRUE(dataset.has_value());
    dataset_ = *dataset;
    writer_.emplace(manager().dataEngine());
    auto handle = writer_->registerScalarSeries(dataset_, "/sig", PJ::NumericType::kFloat64);
    ASSERT_TRUE(handle.has_value()) << handle.error();
    handle_ = *handle;
    token_ = manager().beginIngest(dataset_, u"big.mcap"_s, kRows, /*cancellable=*/false, {});
  }

  [[nodiscard]] PJ::SessionManager& manager() const {
    return session_->sessionManager();
  }

  // Rows [first, last) land as a write host's flush lands them, then the load reports its progress.
  void loadRows(int first, int last) {
    for (int row = first; row < last; ++row) {
      writer_->appendScalar(handle_, row, -static_cast<double>(row));
    }
    (void)manager().dataEngine().commitChunks(writer_->flushAll());
    manager().updateIngest(token_, static_cast<quint64>(last), kRows);
    PJ::test::pumpUntil([this] { return manager().derivedSettled(); });
    ASSERT_TRUE(manager().derivedSettled());
  }

  // A marker on every sample of /sig.
  [[nodiscard]] PJ::BatchEngine::GeneratorRecipe markerOnEverySample() const {
    PJ::BatchEngine::GeneratorRecipe recipe;
    recipe.id = "plug/every";
    recipe.dataset_id = dataset_;
    recipe.inputs = {PJ::sdk::markerSeriesKey("/sig", "value")};
    recipe.outputs = {"marks"};
    recipe.script = R"(
    local s = series("/sig/value")
    for i = 0, s:size() - 1 do
      createMarker(s:at(i).t)
    end
    )";
    return recipe;
  }

  [[nodiscard]] uint64_t rows(PJ::TopicId topic) const {
    PJ::DataReader reader(manager().dataEngine());
    const auto meta = reader.getMetadata(topic);
    return meta.has_value() ? meta->total_row_count : 0;
  }

  static constexpr quint64 kRows = 20;
  QTemporaryDir dir_;
  std::unique_ptr<PJ::AppSession> session_;
  PJ::DatasetId dataset_ = 0;
  std::optional<PJ::DataWriter> writer_;
  PJ::ScalarSeriesHandle handle_{};
  PJ::IngestToken token_{};
};

TEST_F(ProgressivePublishTest, AFilterAppliedMidLoadTakesTheRowsTheLoadPublishesAfterIt) {
  // The bundled catalogue is a resource this headless binary does not link; an inline twin is enough.
  auto catalogue = std::make_shared<PJ::scripting::FilterCatalogue>(PJ::scripting::makeLuauEngine());
  ASSERT_TRUE(catalogue
                  ->addBundledSource(
                      R"LUAU(return { { id="absolute", name="Absolute", output="same",
                        create = function(p) return { calculate = function(t, v) return math.abs(v) end } end } })LUAU",
                      "bundled")
                  .has_value());
  manager().dataProcessorService().setFilterCatalogue(std::move(catalogue));

  loadRows(0, 10);
  const auto filter = manager().dataProcessorService().applyFilter(handle_.topic_id, dataset_, "absolute", "/sig[Abs]");
  ASSERT_TRUE(filter.has_value()) << filter.error();
  ASSERT_EQ(rows(filter->output_topic_id), 10U);

  loadRows(10, 20);
  EXPECT_EQ(rows(filter->output_topic_id), 20U) << "the filtered curve stops where the filter was applied";
}

TEST_F(ProgressivePublishTest, AMarkerRuleTakesTheRowsTheLoadPublishesAfterIt) {
  loadRows(0, 10);
  session_->catalogModel().rebuildFromDatastore();
  const PJ::BatchEngine::GeneratorRecipe recipe = markerOnEverySample();
  manager().batchEngine().setReloadHz(20.0);  // 50 ms brake
  ASSERT_TRUE(manager().batchEngine().upsertGenerator(recipe).has_value());
  const auto markers = [&] {
    return PJ::test::readMarkerUnion(manager().objectStore(), dataset_, "marks").markers.size();
  };
  ASSERT_EQ(markers(), 10U);

  loadRows(10, 20);
  PJ::test::pumpUntil([&] { return markers() == 20U; });
  EXPECT_EQ(markers(), 20U) << "the rule's markers stop where the load stood when it last ran";
}

// A producer's final flush lands after its last progress tick (a fan-out entry, a toolbox import, a headless
// provider); the ingest's end publishes it.
TEST_F(ProgressivePublishTest, TheIngestsEndPublishesTheRowsOfItsFinalFlush) {
  auto catalogue = std::make_shared<PJ::scripting::FilterCatalogue>(PJ::scripting::makeLuauEngine());
  ASSERT_TRUE(catalogue
                  ->addBundledSource(
                      R"LUAU(return { { id="absolute", name="Absolute", output="same",
                        create = function(p) return { calculate = function(t, v) return math.abs(v) end } end } })LUAU",
                      "bundled")
                  .has_value());
  manager().dataProcessorService().setFilterCatalogue(std::move(catalogue));
  loadRows(0, 10);
  session_->catalogModel().rebuildFromDatastore();
  const auto filter = manager().dataProcessorService().applyFilter(handle_.topic_id, dataset_, "absolute", "/sig[Abs]");
  ASSERT_TRUE(filter.has_value()) << filter.error();
  const PJ::BatchEngine::GeneratorRecipe recipe = markerOnEverySample();
  manager().batchEngine().setReloadHz(20.0);  // 50 ms brake
  ASSERT_TRUE(manager().batchEngine().upsertGenerator(recipe).has_value());
  const auto markers = [&] {
    return PJ::test::readMarkerUnion(manager().objectStore(), dataset_, "marks").markers.size();
  };

  for (int row = 10; row < 20; ++row) {
    writer_->appendScalar(handle_, row, -static_cast<double>(row));
  }
  (void)manager().dataEngine().commitChunks(writer_->flushAll());
  manager().endIngest(token_, PJ::IngestOutcome::kCompleted);
  PJ::test::pumpUntil([this] { return manager().derivedSettled(); });
  ASSERT_TRUE(manager().derivedSettled());

  EXPECT_EQ(rows(filter->output_topic_id), 20U) << "the filtered curve misses the final flush";
  PJ::test::pumpUntil([&] { return markers() == 20U; });
  EXPECT_EQ(markers(), 20U) << "the rule's markers miss the final flush";
}

// A stale end (a newer ingest superseded it) publishes nothing.
TEST_F(ProgressivePublishTest, AStaleEndPublishesNothing) {
  loadRows(0, 10);
  const PJ::IngestToken successor = manager().beginIngest(dataset_, u"big.mcap"_s, kRows, false, {});
  int announcements = 0;
  QObject context;
  QObject::connect(&manager(), &PJ::SessionManager::samplesIngested, &context, [&] { ++announcements; });
  manager().endIngest(token_, PJ::IngestOutcome::kCompleted);
  EXPECT_EQ(announcements, 0);
  manager().endIngest(successor, PJ::IngestOutcome::kCompleted);
}

// A failed reload rolls back and re-runs its rules over the restored rows; the load's end then finds the rules' inputs
// where that replay left them, so no rule runs a second time.
TEST_F(ProgressivePublishTest, AFailedReloadsEndDoesNotRunItsReplayedRulesAgain) {
  loadRows(0, 10);
  session_->catalogModel().rebuildFromDatastore();
  const PJ::BatchEngine::GeneratorRecipe recipe = markerOnEverySample();
  ASSERT_TRUE(manager().batchEngine().upsertGenerator(recipe).has_value());
  {
    PJ::RefillGuard refill = manager().beginRefill(dataset_);
    for (int row = 0; row < 5; ++row) {
      writer_->appendScalar(handle_, row, static_cast<double>(row));
    }
    (void)manager().dataEngine().commitChunks(writer_->flushAll());
  }  // never committed: rolls back
  ASSERT_FALSE(manager().batchEngine().isStale(recipe.id));

  manager().endIngest(token_, PJ::IngestOutcome::kFailed);
  EXPECT_FALSE(manager().batchEngine().isStale(recipe.id)) << "the rule runs again over the rows its replay covered";
}

// A reload replays its rules over the new data when its refill commits; the load's final publication then finds the
// rules' inputs where that replay left them, so no rule runs a second time over the same rows.
TEST_F(ProgressivePublishTest, AReloadsFinalPublicationDoesNotRunItsReplayedRulesAgain) {
  loadRows(0, 10);
  session_->catalogModel().rebuildFromDatastore();
  const PJ::BatchEngine::GeneratorRecipe recipe = markerOnEverySample();
  ASSERT_TRUE(manager().batchEngine().upsertGenerator(recipe).has_value());

  PJ::RefillGuard refill = manager().beginRefill(dataset_);
  for (int row = 0; row < 20; ++row) {
    writer_->appendScalar(handle_, row, static_cast<double>(row));
  }
  (void)manager().dataEngine().commitChunks(writer_->flushAll());
  ASSERT_TRUE(refill.recomputeProcessors().has_value());
  refill.commit();
  ASSERT_FALSE(manager().batchEngine().isStale(recipe.id));

  manager().updateIngest(token_, kRows, kRows);
  EXPECT_FALSE(manager().batchEngine().isStale(recipe.id)) << "the rule runs again over the rows its replay covered";
}

TEST_F(ProgressivePublishTest, AReloadPublishesItsRowsWithoutRunningRulesOverThemBeforeItEnds) {
  loadRows(0, 10);
  session_->catalogModel().rebuildFromDatastore();
  const PJ::BatchEngine::GeneratorRecipe recipe = markerOnEverySample();
  ASSERT_TRUE(manager().batchEngine().upsertGenerator(recipe).has_value());

  PJ::RefillGuard refill = manager().beginRefill(dataset_);
  for (int row = 0; row < 5; ++row) {
    writer_->appendScalar(handle_, row, static_cast<double>(row));
  }
  (void)manager().dataEngine().commitChunks(writer_->flushAll());
  manager().updateIngest(token_, 5, kRows);
  EXPECT_FALSE(manager().batchEngine().isStale(recipe.id)) << "the rule would run over a half-reloaded series";
}

// --- One dataset label on every surface ---

// What each surface calls `dataset`, checked against `expected`: the tree (catalog items and datasets(), which
// get_status lists), the plugin catalog snapshot (PJ_data_source_info_t.name, which the agent tools list and match),
// and the host resolvers (CatalogModel::datasetByLabel behind plot tabs and scene views, resolveMarkerDataset behind
// marker generators; transforms and on-demand inputs split against the same DataEngine labels).
void expectOneLabel(PJ::AppSession& session, PJ::DatasetId id, const std::string& expected) {
  PJ::CatalogModel& catalog = session.catalogModel();
  catalog.rebuildFromDatastore();
  const QString label = QString::fromStdString(expected);

  const auto listed = catalog.datasets();
  const auto row = std::find_if(listed.begin(), listed.end(), [id](const auto& entry) { return entry.first == id; });
  ASSERT_NE(row, listed.end()) << expected;
  EXPECT_EQ(row->second, label) << "tree / get_status";
  std::optional<PJ::CatalogItem> scalar;
  for (const PJ::CatalogItem& item : catalog.items()) {
    if (item.dataset_id == id) {
      EXPECT_EQ(item.dataset_name, label) << "tree row " << item.key.toStdString();
      if (PJ::asScalarField(item) != nullptr) {
        scalar = item;
      }
    }
  }

  PJ::DataEngine& engine = session.sessionManager().dataEngine();
  PJ::DatastoreToolboxHost host(engine, session.sessionManager().objectStore());
  PJ::sdk::ToolboxHostView view(host.raw());
  auto snapshot = view.catalogSnapshotV2();
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error();
  int named = 0;
  for (const PJ_data_source_info_t& source : snapshot->dataSources()) {
    if (source.handle.id == id) {
      EXPECT_EQ(PJ::sdk::toStringView(source.name), expected) << "catalog snapshot";
    }
    named += PJ::sdk::toStringView(source.name) == expected ? 1 : 0;
  }
  EXPECT_EQ(named, 1) << "one snapshot entry carries " << expected;

  EXPECT_EQ(catalog.datasetLabel(id), std::optional<QString>(label));
  EXPECT_EQ(catalog.datasetByLabel(label), std::optional<PJ::DatasetId>(id));
  ASSERT_TRUE(scalar.has_value()) << expected;
  const PJ::ScalarFieldPayload* field = PJ::asScalarField(*scalar);
  const std::string key = PJ::sdk::markerSeriesKey(scalar->topic_name.toStdString(), field->field_path.toStdString());
  std::vector<std::string> inputs = {PJ::sdk::qualifiedSeriesName(expected, key)};
  std::vector<std::string> outputs;
  const PJ::Expected<PJ::DatasetId> bound = PJ::resolveMarkerDataset(inputs, outputs, catalog.items(), engine);
  ASSERT_TRUE(bound.has_value()) << bound.error();
  EXPECT_EQ(*bound, id) << "marker qualifier";
}

PJ::DatasetId loadDataset(PJ::AppSession& session, const std::string& source, bool with_data = true) {
  auto dataset = session.sessionManager().dataEngine().createDataset(PJ::DatasetDescriptor{.source_name = source});
  EXPECT_TRUE(dataset.has_value());
  if (with_data) {
    addScalarSamples(session, *dataset, "/s", {0, 1'000'000'000LL});
  }
  return *dataset;
}

TEST(AppSessionDatasetLabelTest, EverySurfaceShowsAndAcceptsTheSameLabel) {
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());

  // Plain duplicates.
  const PJ::DatasetId dup_a = loadDataset(session, "dup.csv");
  const PJ::DatasetId dup_b = loadDataset(session, "dup.csv");
  // An item-less older copy (a stream that has produced nothing yet) still holds the bare name.
  (void)loadDataset(session, "ghost.csv", /*with_data=*/false);
  const PJ::DatasetId ghost = loadDataset(session, "ghost.csv");
  // '/' reads as '_', an empty source name as "Dataset".
  const PJ::DatasetId slashed = loadDataset(session, "logs/drive.mcap");
  const PJ::DatasetId unnamed = loadDataset(session, "");
  // A display name is a relabel, made unique like any label.
  const PJ::DatasetId pretty_a = loadDataset(session, "info.json");
  const PJ::DatasetId pretty_b = loadDataset(session, "info.json");
  session.catalogModel().setDatasetDisplayName(pretty_a, u"lerobot/pusht"_s);
  session.catalogModel().setDatasetDisplayName(pretty_b, u"lerobot/pusht"_s);
  // A merge relabels its anchor; the consumed dataset keeps its label, so a new dataset of its name takes " (2)" (the
  // loader opens the consumed file again as a new dataset: FileLoaderTest.ReopeningAMergedAwayFileLoadsANewDataset).
  const PJ::DatasetId anchor = loadDataset(session, "m.csv");
  const PJ::DatasetId consumed = loadDataset(session, "n.csv");
  ASSERT_EQ(session.mergeDatasets({anchor, consumed}), anchor);
  const PJ::DatasetId reloaded = loadDataset(session, "n.csv");

  expectOneLabel(session, dup_a, "dup.csv");
  expectOneLabel(session, dup_b, "dup.csv (2)");
  expectOneLabel(session, ghost, "ghost.csv (2)");
  expectOneLabel(session, slashed, "logs_drive.mcap");
  expectOneLabel(session, unnamed, "Dataset");
  expectOneLabel(session, pretty_a, "lerobot_pusht");
  expectOneLabel(session, pretty_b, "lerobot_pusht (2)");
  expectOneLabel(session, anchor, "m.csv_merged");
  expectOneLabel(session, reloaded, "n.csv (2)");
  // The merged-away dataset holds "n.csv" but no surface lists it.
  for (const auto& [id, label] : session.catalogModel().datasets()) {
    EXPECT_NE(id, consumed) << label.toStdString();
  }
  PJ::DatastoreToolboxHost host(session.sessionManager().dataEngine(), session.sessionManager().objectStore());
  auto snapshot = PJ::sdk::ToolboxHostView(host.raw()).catalogSnapshotV2();
  ASSERT_TRUE(snapshot.has_value()) << snapshot.error();
  for (const PJ_data_source_info_t& source : snapshot->dataSources()) {
    EXPECT_NE(source.handle.id, consumed) << PJ::sdk::toStringView(source.name);
  }
  // Its label still addresses its data, now on the anchor, in every resolver (they share DataEngine::datasetByLabel).
  EXPECT_EQ(session.catalogModel().datasetByLabel(u"n.csv"_s), std::optional<PJ::DatasetId>(anchor));
  const std::vector<PJ::CatalogItem> items = session.catalogModel().items();
  const auto merged_scalar = std::find_if(items.begin(), items.end(), [anchor](const PJ::CatalogItem& item) {
    return item.dataset_id == anchor && PJ::asScalarField(item) != nullptr;
  });
  ASSERT_NE(merged_scalar, items.end());
  std::vector<std::string> merged_inputs = {PJ::sdk::qualifiedSeriesName(
      "n.csv",
      PJ::sdk::markerSeriesKey(
          merged_scalar->topic_name.toStdString(), PJ::asScalarField(*merged_scalar)->field_path.toStdString()))};
  std::vector<std::string> no_outputs;
  const PJ::Expected<PJ::DatasetId> merged_bound =
      PJ::resolveMarkerDataset(merged_inputs, no_outputs, items, session.sessionManager().dataEngine());
  ASSERT_TRUE(merged_bound.has_value()) << merged_bound.error();
  EXPECT_EQ(*merged_bound, anchor);

  // Removing the older copy renames nothing, and its label addresses nothing until a new dataset takes it.
  session.sessionManager().removeDataset(dup_a);
  session.catalogModel().removeDataset(dup_a, /*tombstone=*/false);
  expectOneLabel(session, dup_b, "dup.csv (2)");
  EXPECT_FALSE(session.catalogModel().datasetByLabel(u"dup.csv"_s).has_value());
}

}  // namespace
