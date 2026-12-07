// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <gtest/gtest.h>

#include <cmath>
#include <limits>

#include "pj_base/dataset.hpp"
#include "pj_base/types.hpp"
#include "pj_datastore/writer.hpp"
#include "pj_plotting/CurveStats.h"
#include "pj_runtime/CurveDescriptor.h"
#include "pj_runtime/SessionManager.h"

namespace PJ {
namespace {

constexpr Timestamp kNs = 1000000000;
// Display time is raw time minus this offset: the sample at raw 2 s sits at display 0 s.
constexpr Timestamp kDisplayOffset = 2 * kNs;

// Five samples at raw 0..4 s holding 1..5.
class CurveStatsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    auto domain_or = session_.dataEngine().createTimeDomain("test");
    ASSERT_TRUE(domain_or.has_value()) << domain_or.error();
    session_.dataEngine().setDisplayOffset(*domain_or, kDisplayOffset);
    auto dataset_or =
        session_.dataEngine().createDataset(DatasetDescriptor{.source_name = "test", .time_domain_id = *domain_or});
    ASSERT_TRUE(dataset_or.has_value()) << dataset_or.error();

    DataWriter writer = session_.dataEngine().createWriter();
    auto handle_or = writer.registerScalarSeries(*dataset_or, "/series", NumericType::kFloat64);
    ASSERT_TRUE(handle_or.has_value()) << handle_or.error();
    for (int i = 0; i < 5; ++i) {
      writer.appendScalar(*handle_or, static_cast<Timestamp>(i) * kNs, static_cast<double>(i + 1));
    }
    ASSERT_FALSE(session_.commitChunks(writer.flushAll()).empty());

    curve_ = CurveDescriptor{
        .name = "/series/value",
        .topic_id = handle_or->topic_id,
        .dataset_id = *dataset_or,
        .column_index = 0,
        .field_path = "value",
    };
  }

  SessionManager session_;
  CurveDescriptor curve_;
};

TEST_F(CurveStatsTest, WholeSeriesCoversEveryRowWhateverTheAxisShows) {
  const auto stats = computeCurveStats(session_, curve_, CurveStatsRange::kWholeSeries, 100.0, 200.0);
  ASSERT_TRUE(stats.has_value());
  EXPECT_EQ(stats->count, 5U);
  EXPECT_DOUBLE_EQ(stats->min, 1.0);
  EXPECT_DOUBLE_EQ(stats->max, 5.0);
  EXPECT_DOUBLE_EQ(stats->mean, 3.0);
}

TEST_F(CurveStatsTest, VisibleRangeIsInDisplaySecondsThroughTheDatasetOffset) {
  // Display 0..1 s is raw 2..3 s: the samples holding 3 and 4.
  const auto stats = computeCurveStats(session_, curve_, CurveStatsRange::kVisible, 0.0, 1.0);
  ASSERT_TRUE(stats.has_value());
  EXPECT_EQ(stats->count, 2U);
  EXPECT_DOUBLE_EQ(stats->min, 3.0);
  EXPECT_DOUBLE_EQ(stats->max, 4.0);
  EXPECT_DOUBLE_EQ(stats->mean, 3.5);
}

TEST_F(CurveStatsTest, VisibleRangeAcceptsReversedEdges) {
  const auto stats = computeCurveStats(session_, curve_, CurveStatsRange::kVisible, 1.0, 0.0);
  ASSERT_TRUE(stats.has_value());
  EXPECT_EQ(stats->count, 2U);
}

TEST_F(CurveStatsTest, VisibleRangeWithNoSampleHasNoValues) {
  const auto stats = computeCurveStats(session_, curve_, CurveStatsRange::kVisible, 50.0, 60.0);
  ASSERT_TRUE(stats.has_value());
  EXPECT_EQ(stats->count, 0U);
  EXPECT_FALSE(stats->has_values);
}

TEST_F(CurveStatsTest, NonFiniteVisibleEdgeReadsEveryRow) {
  const double nan = std::numeric_limits<double>::quiet_NaN();
  const auto stats = computeCurveStats(session_, curve_, CurveStatsRange::kVisible, nan, 1.0);
  ASSERT_TRUE(stats.has_value());
  EXPECT_EQ(stats->count, 5U);
}

TEST_F(CurveStatsTest, VanishedTopicIsNullNotAnEmptySeries) {
  CurveDescriptor missing = curve_;
  missing.topic_id = curve_.topic_id + 1000;
  EXPECT_FALSE(computeCurveStats(session_, missing, CurveStatsRange::kWholeSeries).has_value());
  EXPECT_FALSE(computeCurveStats(session_, missing, CurveStatsRange::kVisible, 0.0, 1.0).has_value());
}

}  // namespace
}  // namespace PJ
