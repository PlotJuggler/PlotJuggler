// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The playhead and time-origin policy, as a table the maintainer owns: where the playhead goes, what the playback range
// becomes and whether the transport runs, after each event. A changed row is a policy change and needs the maintainer.
// Each step does what the shell does for that event (a file load seeds the playback, a removal reseeds it). The
// time-origin shift (AppSession keeps the playhead on its instant) is not a row here.

#include <gtest/gtest.h>

#include <map>
#include <string>
#include <variant>
#include <vector>

#include "pj_base/sdk/plugin_data_api.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/PlaybackControlHost.h"
#include "pj_runtime/PlaybackEngine.h"
#include "pj_runtime/SessionManager.h"
#include "pj_test_store_dir.h"

namespace {

constexpr PJ::Timestamp kSecond = 1'000'000'000LL;

// A file holding one series from `first` to `last` seconds, on its own time domain, then the seeding a load ends with.
struct Load {
  std::string file;
  double first;
  double last;
};
// The same file brought by a toolbox import, which focuses the playhead on it.
struct Import {
  std::string file;
  double first;
  double last;
};
struct Seek {
  double seconds;
};
// A seek by a plugin or an MCP agent, through pj.playback.v1.
struct AgentSeek {
  double seconds;
};
struct Play {};
// A dataset removed through the catalog and the session, then what the shell does after a removal.
struct Remove {
  std::string file;
};
// The file's curves trashed from the catalog (its dataset stays), then what the shell does after a removal.
struct Trash {
  std::string file;
};
// "Remove all".
struct ClearAll {};
// The datasets merged into `anchor`.
struct Merge {
  std::string file;
  std::string anchor;
};
// A Source Timeline drag: the file's display offset, then the range recompute the drag triggers.
struct Drag {
  std::string file;
  double offset_seconds;
};
// The transport follows the file as a live stream, as the shell does when a stream starts.
struct Follow {
  std::string file;
};
// The transport follows no stream any more, as when the followed stream stops with none to take over.
struct Unfollow {};
using Step = std::variant<Load, Import, Seek, AgentSeek, Play, Remove, Trash, ClearAll, Merge, Drag, Follow, Unfollow>;

struct Expected {
  double playhead;
  double range_min;
  double range_max;
  bool playing;
};

struct Row {
  const char* id;
  std::vector<Step> steps;
  Expected then;
};

const std::vector<Row> kPolicy = {
    {"first file: playhead at its start",  //
     {Load{"A", 10, 20}},
     {.playhead = 10, .range_min = 10, .range_max = 20, .playing = false}},
    {"second file later: playhead kept",  //
     {Load{"A", 10, 20}, Seek{15}, Load{"B", 30, 40}},
     {.playhead = 15, .range_min = 10, .range_max = 40, .playing = false}},
    {"second file earlier: playhead kept",  //
     {Load{"A", 10, 20}, Seek{15}, Load{"B", 1, 5}},
     {.playhead = 15, .range_min = 1, .range_max = 20, .playing = false}},
    {"remove a file, the seeding one remains: playhead kept",  //
     {Load{"A", 10, 20}, Seek{15}, Load{"B", 30, 40}, Remove{"B"}},
     {.playhead = 15, .range_min = 10, .range_max = 20, .playing = false}},
    {"remove the seeding file, another remains: playhead to the new start",  //
     {Load{"A", 10, 20}, Seek{15}, Load{"B", 30, 40}, Remove{"A"}},
     {.playhead = 30, .range_min = 30, .range_max = 40, .playing = false}},
    {"remove the last file: empty and stopped",  //
     {Load{"A", 10, 20}, Seek{15}, Play{}, Remove{"A"}},
     {.playhead = 0, .range_min = 0, .range_max = 0, .playing = false}},
    {"remove all: empty and stopped",  //
     {Load{"A", 10, 20}, Load{"B", 30, 40}, Seek{15}, Play{}, ClearAll{}},
     {.playhead = 0, .range_min = 0, .range_max = 0, .playing = false}},
    {"load after remove all: playhead at the new start",  //
     {Load{"A", 10, 20}, Seek{15}, ClearAll{}, Load{"B", 30, 40}},
     {.playhead = 30, .range_min = 30, .range_max = 40, .playing = false}},
    {"merge into another file: the anchor keeps the seeding",  //
     {Load{"A", 1, 10}, Seek{5}, Load{"B", 0, 2}, Merge{"A", "B"}, Load{"C", 20, 30}},
     {.playhead = 5, .range_min = 0, .range_max = 30, .playing = false}},
    {"drag a file's offset: the data slides under the playhead",  //
     {Load{"A", 0, 10}, Seek{4}, Drag{"A", 2}},
     {.playhead = 4, .range_min = -2, .range_max = 8, .playing = false}},
    {"seek past the end: clamped to the range",  //
     {Load{"A", 10, 20}, Seek{100}},
     {.playhead = 20, .range_min = 10, .range_max = 20, .playing = false}},
    {"seek before the start: clamped to the range",  //
     {Load{"A", 10, 20}, Seek{1}},
     {.playhead = 10, .range_min = 10, .range_max = 20, .playing = false}},
    {"remove a file while playing: paused",  //
     {Load{"A", 10, 20}, Load{"B", 30, 40}, Seek{15}, Play{}, Remove{"B"}},
     {.playhead = 15, .range_min = 10, .range_max = 20, .playing = false}},
    {"trash a file's curves while playing: paused, as removing it",  //
     {Load{"A", 10, 20}, Load{"B", 30, 40}, Seek{15}, Play{}, Trash{"B"}},
     {.playhead = 15, .range_min = 10, .range_max = 20, .playing = false}},
    {"remove a file while following a stream: still playing",  //
     {Load{"A", 10, 20}, Load{"S", 30, 40}, Follow{"S"}, Play{}, Remove{"A"}},
     {.playhead = 30, .range_min = 30, .range_max = 40, .playing = true}},
    {"followed stream paused: the range is the stream's only",  //
     {Load{"A", 10, 20}, Load{"S", 30, 40}, Follow{"S"}, Drag{"A", 2}, Seek{15}},
     {.playhead = 30, .range_min = 30, .range_max = 40, .playing = false}},
    {"import: the range stays the union, the playhead goes to the import's start",  //
     {Load{"A", 10, 20}, Seek{15}, Import{"B", 30, 40}},
     {.playhead = 30, .range_min = 10, .range_max = 40, .playing = false}},
    {"remove the followed stream: the transport follows nothing",  //
     {Load{"A", 10, 20}, Load{"S", 30, 40}, Follow{"S"}, Play{}, Remove{"S"}, Play{}, Drag{"A", 2}},
     {.playhead = 10, .range_min = 8, .range_max = 18, .playing = true}},
    {"agent seek while following a live stream: refused",  //
     {Load{"A", 10, 20}, Load{"S", 30, 40}, Follow{"S"}, Play{}, Drag{"A", 0}, AgentSeek{35}},
     {.playhead = 30, .range_min = 30, .range_max = 40, .playing = true}},
    {"import while following a stream: the playhead stays on the stream",  //
     {Load{"A", 10, 20}, Load{"S", 30, 40}, Follow{"S"}, Seek{35}, Import{"B", 50, 60}},
     {.playhead = 35, .range_min = 30, .range_max = 40, .playing = false}},
    {"the follow ends: the range is the union again",  //
     {Load{"A", 10, 20}, Load{"S", 30, 40}, Follow{"S"}, Drag{"A", 0}, Unfollow{}},
     {.playhead = 30, .range_min = 10, .range_max = 40, .playing = false}},
    {"agent seek while a followed stream is paused: lands",  //
     {Load{"A", 10, 20}, Load{"S", 30, 40}, Follow{"S"}, Drag{"A", 0}, AgentSeek{35}},
     {.playhead = 35, .range_min = 30, .range_max = 40, .playing = false}},
};

class Driver {
 public:
  explicit Driver(PJ::AppSession& session) : session_(session) {}

  void operator()(const Load& step) {
    commit(step.file, step.first, step.last);
    (void)session_.seedPlaybackFromSession();
  }
  void operator()(const Import& step) {
    commit(step.file, step.first, step.last);
    ASSERT_TRUE(session_.focusPlaybackOnDatasets({datasets_.at(step.file)}));
  }
  void commit(const std::string& file, double first, double last) {
    PJ::DataEngine& engine = session_.sessionManager().dataEngine();
    auto domain = engine.createTimeDomain(file + "_domain");
    ASSERT_TRUE(domain.has_value());
    auto dataset = engine.createDataset(PJ::DatasetDescriptor{.source_name = file, .time_domain_id = *domain});
    ASSERT_TRUE(dataset.has_value());
    PJ::DataWriter writer = engine.createWriter();
    auto handle = writer.registerScalarSeries(*dataset, "/" + file, PJ::NumericType::kFloat64);
    ASSERT_TRUE(handle.has_value());
    writer.appendScalar(*handle, static_cast<PJ::Timestamp>(first * kSecond), 1.0);
    writer.appendScalar(*handle, static_cast<PJ::Timestamp>(last * kSecond), 2.0);
    ASSERT_FALSE(session_.sessionManager().commitChunks(writer.flushAll()).empty());
    datasets_[file] = *dataset;
    session_.catalogModel().rebuildFromDatastore();
  }
  void operator()(const Seek& step) {
    session_.playbackEngine().setCurrentTime(PJ::DisplaySeconds{step.seconds});
  }
  void operator()(const AgentSeek& step) {
    PJ::PlaybackControlHost host(session_.playbackEngine(), {});
    (void)PJ::sdk::PlaybackHostView(host.raw()).seek(step.seconds);
  }
  void operator()(const Play&) {
    session_.playbackEngine().play();
  }
  void operator()(const Remove& step) {
    const PJ::DatasetId dataset = datasets_.at(step.file);
    ASSERT_TRUE(session_.catalogModel().removeDataset(dataset));
    session_.sessionManager().removeDataset(dataset);
    session_.catalogModel().rebuildFromDatastore();
    session_.reseedPlaybackAfterRemoval();
  }
  void operator()(const Trash& step) {
    std::vector<QString> keys;
    for (const PJ::CatalogItem& item : session_.catalogModel().items()) {
      if (item.dataset_id == datasets_.at(step.file)) {
        keys.push_back(item.key);
      }
    }
    ASSERT_FALSE(keys.empty());
    session_.catalogModel().removeItems(keys);
    session_.reseedPlaybackAfterRemoval();
  }
  void operator()(const ClearAll&) {
    session_.catalogModel().clearAll();
  }
  void operator()(const Merge& step) {
    session_.catalogModel().rebuildFromDatastore();
    ASSERT_EQ(session_.mergeDatasets({datasets_.at(step.file), datasets_.at(step.anchor)}), datasets_.at(step.anchor));
  }
  void operator()(const Follow& step) {
    session_.setActiveStreamingDataset(datasets_.at(step.file));
  }
  void operator()(const Unfollow&) {
    session_.setActiveStreamingDataset(0);
  }
  void operator()(const Drag& step) {
    session_.sessionManager().setDisplayOffset(
        datasets_.at(step.file),
        PJ::DisplayOffset{PJ::Duration{static_cast<PJ::Timestamp>(step.offset_seconds * kSecond)}});
    (void)session_.recomputeRange();
  }

 private:
  PJ::AppSession& session_;
  std::map<std::string, PJ::DatasetId> datasets_;
};

// Following a stream parks the playhead on its newest sample while playing; ending the follow, or removing the
// stream's dataset, lets playback run again.
TEST(PlayheadPolicy, TheFollowHoldsThePlayheadAtTheTip) {
  PJ::test::StoreTempDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  Driver driver(session);
  const PJ::PlaybackEngine& engine = session.playbackEngine();
  for (const Step& step : std::vector<Step>{Load{"S", 30, 40}, Follow{"S"}}) {
    std::visit(driver, step);
  }
  EXPECT_TRUE(engine.holdsAtRangeMax());
  driver(Unfollow{});
  EXPECT_FALSE(engine.holdsAtRangeMax());
  driver(Follow{"S"});
  driver(Remove{"S"});
  EXPECT_FALSE(engine.holdsAtRangeMax());
}

// The refusal tells the agent why, naming the stream it follows.
TEST(PlayheadPolicy, RefusedAgentSeekNamesTheStream) {
  PJ::test::StoreTempDir dir;
  ASSERT_TRUE(dir.isValid());
  PJ::AppSession session(dir.path());
  Driver driver(session);
  for (const Step& step : std::vector<Step>{Load{"lidar_live", 30, 40}, Follow{"lidar_live"}, Play{}}) {
    std::visit(driver, step);
  }
  PJ::PlaybackControlHost host(session.playbackEngine(), {});
  const PJ::Status status = PJ::sdk::PlaybackHostView(host.raw()).seek(35);
  ASSERT_FALSE(status);
  EXPECT_NE(status.error().find("lidar_live"), std::string::npos) << status.error();
}

TEST(PlayheadPolicy, EveryRowHolds) {
  for (const Row& row : kPolicy) {
    SCOPED_TRACE(row.id);
    PJ::test::StoreTempDir dir;
    ASSERT_TRUE(dir.isValid());
    PJ::AppSession session(dir.path());
    Driver driver(session);
    for (const Step& step : row.steps) {
      std::visit(driver, step);
    }
    const PJ::PlaybackEngine& engine = session.playbackEngine();
    EXPECT_DOUBLE_EQ(engine.currentTime().value, row.then.playhead);
    EXPECT_DOUBLE_EQ(engine.rangeMin().value, row.then.range_min);
    EXPECT_DOUBLE_EQ(engine.rangeMax().value, row.then.range_max);
    EXPECT_EQ(engine.isPlaying(), row.then.playing);
  }
}

}  // namespace
