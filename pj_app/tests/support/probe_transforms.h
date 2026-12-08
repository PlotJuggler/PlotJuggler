#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Canonical FrameTransforms entries the test producers write (loader probes, the toolbox producer, the scripted
// import provider), for the producer conformance suite's TF contract.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "pj_base/builtin/frame_transforms.hpp"
#include "pj_base/builtin/frame_transforms_codec.hpp"
#include "pj_base/types.hpp"

namespace pj_app_test {

inline constexpr const char* kProbeTransformsMetadata = R"({"builtin_object_type":"kFrameTransforms"})";

// A canonical FrameTransforms entry with one edge, "world" -> "c<index>" at `stamp`: one child frame per entry, so a
// lookup at the stamp finds the entry only when the buffer received it.
inline std::vector<std::uint8_t> probeTransformPayload(std::uint64_t index, PJ::Timestamp stamp) {
  PJ::sdk::FrameTransforms transforms;
  PJ::sdk::FrameTransform edge;
  edge.timestamp_ns = stamp;
  edge.parent_frame_id = "world";
  edge.child_frame_id = "c" + std::to_string(index);
  edge.rotation = {0.0, 0.0, 0.0, 1.0};
  transforms.transforms.push_back(std::move(edge));
  return PJ::serializeFrameTransforms(transforms);
}

}  // namespace pj_app_test
