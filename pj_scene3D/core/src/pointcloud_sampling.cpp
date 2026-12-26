// SPDX-License-Identifier: MPL-2.0

#include "pj_scene3d_core/pointcloud_sampling.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <random>

namespace pj::scene3d {

// Counting sort into spatial cells. An inside-out Fisher-Yates shuffle per cell
// keeps even short prefixes distributed across raster-ordered scans.
std::vector<PointCloudBlock> partitionPointCloud(
    std::span<const std::byte> records, PointVertexFormat format, const AABB& bounds, std::span<std::byte> ordered) {
  constexpr unsigned side = 8;
  constexpr unsigned cells = side * side * side;
  const auto stride = pointVertexStride(format);
  if (!bounds.valid || records.empty() || records.size() % stride != 0 || ordered.size() < records.size() ||
      records.size() / stride > std::numeric_limits<std::uint32_t>::max()) {
    return {};
  }
  const auto count = records.size() / stride;
  std::vector<PointCloudBlock> blocks;
  const glm::dvec3 extent = glm::dvec3(bounds.max) - glm::dvec3(bounds.min);
  const glm::dvec3 scale = double(side) / glm::max(extent, glm::dvec3(1e-20));
  const auto position = [](const std::byte* record) {
    std::array<float, 3> xyz;
    std::memcpy(xyz.data(), record, sizeof(xyz));
    return glm::vec3(xyz[0], xyz[1], xyz[2]);
  };
  const auto cell = [&](glm::dvec3 pos) {
    const auto index = glm::uvec3(glm::clamp((pos - glm::dvec3(bounds.min)) * scale, 0.0, double(side - 1)));
    return index.x + side * (index.y + side * index.z);
  };
  std::array<PointCloudBlock, cells> bins{};
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::byte* record = records.data() + stride * i;
    const auto pos = position(record);
    auto& block = bins[cell(pos)];
    expandAABB(block.bounds, pos);
    ++block.count;
  }
  std::array<std::uint32_t, cells> written{};
  std::uint32_t first = 0;
  for (auto& block : bins) {
    if (!block.count) {
      continue;
    }
    block.first = first;
    first += block.count;
    blocks.push_back(block);
  }
  auto* dst = ordered.data();
  std::mt19937 random(42);
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::byte* src = records.data() + stride * i;
    const auto id = cell(position(src));
    const auto& block = bins[id];
    const std::uint32_t j = written[id]++;
    const auto offset = static_cast<std::uint32_t>((static_cast<std::uint64_t>(random()) * (j + 1U)) >> 32U);
    auto* dest = dst + stride * (block.first + offset);
    if (offset != j) {
      std::memcpy(dst + stride * (block.first + j), dest, stride);
    }
    std::memcpy(dest, src, stride);
  }
  std::ranges::fill(ordered.subspan(records.size()), std::byte{});
  return blocks;
}

std::uint32_t sampledPointCount(const PointCloudBlock& block, CubeCloudView view, float point_size_px) {
  view.centre_bounds = block.bounds;
  if (chooseCubeDrawMode(view, {.fan = true}) == CubeDrawMode::kSkip) {
    return 0;
  }
  const float w = aabbClipWRange(block.bounds, view.clip_from_cloud).first;
  if (w <= 0.0F) {
    return block.count;  // A block crossing the eye has no bounded projection.
  }
  const float side = aabbDiagonal(block.bounds) * view.pixels_per_metre / std::max(w, 0.001F);
  const float density = point_size_px > 0 ? std::clamp(4.0F / (point_size_px * point_size_px), 0.5F, 2.0F) : 2.0F;
  const float budget = std::max(64.0F, density * side * side);
  return budget < static_cast<float>(block.count) ? static_cast<std::uint32_t>(budget) : block.count;
}

}  // namespace pj::scene3d
