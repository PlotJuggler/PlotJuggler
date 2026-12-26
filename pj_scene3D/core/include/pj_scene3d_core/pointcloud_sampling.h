// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

#include "pj_scene3d_core/cube_draw_policy.h"
#include "pj_scene3d_core/pointcloud.h"

namespace pj::scene3d {

struct PointCloudBlock {
  AABB bounds;
  std::uint32_t first = 0;
  std::uint32_t count = 0;
};

// Packed finite vertices from pointcloud_convert, without upload padding. The separate output
// may have trailing padding, which is zeroed. Empty blocks mean use the original order.
[[nodiscard]] std::vector<PointCloudBlock> partitionPointCloud(
    std::span<const std::byte> records, PointVertexFormat format, const AABB& bounds, std::span<std::byte> ordered);

// Length of the visible prefix, zero for a culled block. A zero pixel size denotes world-sized geometry.
[[nodiscard]] std::uint32_t sampledPointCount(const PointCloudBlock& block, CubeCloudView view, float point_size_px);

}  // namespace pj::scene3d
