// SPDX-License-Identifier: MPL-2.0
#include "pj_scene3d_core/pointcloud_sampling.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstring>

namespace pj::scene3d {
namespace {

TEST(PointCloudSampling, PreservesPackedRecordsAndBoundsInEveryFormat) {
  const std::array<PointVertex, 5> points{
      {{8, 2, 0, 0xffabcdefU},
       {0, 2, 0, 0x7fc01234U},
       {0.5F, 2, 0, 0x80000000U},
       {7.5F, 2, 0, 0x0000ff00U},
       {4, 2, 0, 0x3f800000U}}};
  const AABB bounds{{0, 2, 0}, {8, 2, 0}, true};
  for (const auto format : {PointVertexFormat::kXyz, PointVertexFormat::kXyzScalar, PointVertexFormat::kXyzRgba}) {
    const auto stride = pointVertexStride(format);
    std::vector<std::byte> packed(points.size() * stride);
    for (std::size_t i = 0; i < points.size(); ++i) {
      std::memcpy(packed.data() + i * stride, &points[i], stride);
    }
    std::vector<std::byte> ordered(packed.size() + 16, std::byte{0xff});
    const auto blocks = partitionPointCloud(packed, format, bounds, ordered);
    ASSERT_EQ(blocks.size(), 3U);
    EXPECT_EQ(blocks.front().bounds.max.x, 0.5F);
    EXPECT_EQ(blocks.back().bounds.min.x, 7.5F);
    std::size_t next = 0;
    std::array<bool, points.size()> seen{};
    for (const auto& block : blocks) {
      ASSERT_EQ(block.first, next);
      ASSERT_LE(next + block.count, points.size());
      for (std::uint32_t j = 0; j < block.count; ++j) {
        const auto* record = ordered.data() + next++ * stride;
        const auto it = std::find_if(
            points.begin(), points.end(), [&](const auto& p) { return std::memcmp(&p, record, stride) == 0; });
        ASSERT_NE(it, points.end());
        EXPECT_GE(it->x, block.bounds.min.x);
        EXPECT_LE(it->x, block.bounds.max.x);
        auto& duplicate = seen[static_cast<std::size_t>(it - points.begin())];
        EXPECT_FALSE(duplicate);
        duplicate = true;
      }
    }
    EXPECT_EQ(next, points.size());
    EXPECT_TRUE(std::ranges::all_of(std::span(ordered).last(16), [](auto b) { return b == std::byte{}; }));
  }
}

TEST(PointCloudSampling, ShortPrefixesCoverRasterRowsAndAreRepeatable) {
  std::vector<PointVertex> points;
  for (int i = 0; i < 4096; ++i) {
    points.push_back({float(i % 64), float(i / 64), 0, static_cast<std::uint32_t>(i)});
  }
  std::vector<PointVertex> ordered(points.size()), repeat(points.size());
  const AABB bounds{{0, 0, 0}, {63, 63, 0}, true};
  const auto partition = [&](auto& out) {
    return partitionPointCloud(
        std::as_bytes(std::span(points)), PointVertexFormat::kXyzRgba, bounds, std::as_writable_bytes(std::span(out)));
  };
  const auto blocks = partition(ordered);
  ASSERT_EQ(blocks.size(), 64U);
  ASSERT_EQ(partition(repeat).size(), blocks.size());
  EXPECT_EQ(std::memcmp(ordered.data(), repeat.data(), ordered.size() * sizeof(PointVertex)), 0);
  int varied = 0;
  for (const auto& block : blocks) {
    ASSERT_EQ(block.count, 64U);
    const auto prefix = std::span(ordered).subspan(block.first, 8);
    const auto [low, high] = std::ranges::minmax_element(prefix, {}, &PointVertex::y);
    varied += high->y - low->y >= 4 ? 1 : 0;
  }
  EXPECT_GT(varied, 48);
}

TEST(PointCloudSampling, RejectsIncompleteRecordsAndShortDestinations) {
  const AABB bounds{{0, 0, 0}, {0, 0, 0}, true};
  std::array<std::byte, 12> one{};
  std::array<std::byte, 11> short_buffer{};
  EXPECT_TRUE(partitionPointCloud(short_buffer, PointVertexFormat::kXyz, bounds, one).empty());
  EXPECT_TRUE(partitionPointCloud(one, PointVertexFormat::kXyz, bounds, short_buffer).empty());
  EXPECT_TRUE(partitionPointCloud({}, PointVertexFormat::kXyz, bounds, one).empty());
}

TEST(PointCloudSampling, ProjectionControlsPrefixAndHonoursSpriteReach) {
  CubeCloudView view;
  view.pixels_per_metre = 20;
  PointCloudBlock block{.bounds = {{-0.5F, 0, 0}, {0.5F, 0, 0}, true}, .count = 1000};
  EXPECT_EQ(sampledPointCount(block, view, 0), 800U);
  EXPECT_EQ(sampledPointCount(block, view, 2), 400U);
  EXPECT_EQ(sampledPointCount(block, view, 8), 200U);
  view.pixels_per_metre = 100;
  EXPECT_EQ(sampledPointCount(block, view, 2), block.count);
  block.bounds = {{1.01F, 0, 0}, {1.01F, 0, 0}, true};
  EXPECT_EQ(sampledPointCount(block, view, 2), 0U);
  view.screen_reach_ndc.x = 0.02F;
  EXPECT_EQ(sampledPointCount(block, view, 2), 64U);
  block.count = 8;
  EXPECT_EQ(sampledPointCount(block, view, 2), 8U);
}

TEST(PointCloudSampling, NeverThinsAcrossTheEyePlane) {
  CubeCloudView view;
  view.clip_from_cloud[3][3] = 0;
  view.clip_from_cloud[2][3] = -1;
  view.pixels_per_metre = 1;
  const PointCloudBlock block{.bounds = {{0, 0, -0.0001F}, {0, 0, 0.0001F}, true}, .count = 1000};
  EXPECT_EQ(sampledPointCount(block, view, 2), block.count);
}

}  // namespace
}  // namespace pj::scene3d
