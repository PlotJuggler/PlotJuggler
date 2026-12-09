// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#include "frame_transforms_ops.h"

#include <utility>

#include "../tf_math.h"
#include "pj_tf/transform.h"

namespace PJ::scripting::native {

static_assert(
    detail::kStaticTransformTimestamp == pj::tf::kStaticTransformTimestamp,
    "pj_scripting and pj_tf must agree on kStaticTransformTimestamp");

Expected<FrameTransformsBuilder> FrameTransformsBuilder::create(std::shared_ptr<MemoryBudget> budget) {
  MemoryReservation charge(std::move(budget));
  if (Status reserved = charge.grow(sizeof(sdk::FrameTransforms)); !reserved) {
    return unexpected(reserved.error());
  }
  return FrameTransformsBuilder(sdk::FrameTransforms{}, std::move(charge));
}

Status FrameTransformsBuilder::add(
    std::string parent, std::string child, sdk::Vector3 translation, sdk::Quaternion rotation, Timestamp timestamp_ns) {
  Expected<sdk::FrameTransform> validated =
      detail::makeValidatedTransform(std::move(parent), std::move(child), translation, rotation, timestamp_ns);
  if (!validated) {
    return unexpected(std::move(validated.error()));
  }
  const std::size_t bytes =
      sizeof(sdk::FrameTransform) + validated->parent_frame_id.size() + validated->child_frame_id.size();
  if (Status reserved = charge_.grow(bytes); !reserved) {
    return reserved;
  }
  batch_.transforms.push_back(std::move(*validated));
  return okStatus();
}

Charged<sdk::FrameTransforms> FrameTransformsBuilder::finish() && {
  return Charged<sdk::FrameTransforms>{std::move(batch_), std::move(charge_)};
}

}  // namespace PJ::scripting::native
