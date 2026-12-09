// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#pragma once

// Pure, pj_tf-free validation and Euler-to-quaternion helpers for scripted FrameTransforms, shared by
// pj_scripting_core (stateful filter/transform scripts) and pj_scripting (on-demand object builders).

#include <cmath>
#include <limits>
#include <string>
#include <string_view>
#include <utility>

#include "pj_base/builtin/frame_transforms.hpp"
#include "pj_base/expected.hpp"
#include "pj_base/types.hpp"

namespace PJ::scripting::detail {

/// Matches `pj::tf::kStaticTransformTimestamp` (`pj_tf/transform.h`): marks a timeless static transform
/// (ROS `/tf_static` equivalent).
inline constexpr Timestamp kStaticTransformTimestamp = std::numeric_limits<Timestamp>::min();

/// Intrinsic Z-Y-X / extrinsic X-Y-Z (ROS `tf2::Quaternion::setRPY`, aerospace 3-2-1) Euler angles in radians.
[[nodiscard]] inline Expected<sdk::Quaternion> quatFromRpy(
    double roll, double pitch, double yaw, std::string_view field = "tf: 'rpy'") {
  if (!std::isfinite(roll) || !std::isfinite(pitch) || !std::isfinite(yaw)) {
    return unexpected(std::string(field) + " must be finite");
  }
  const double cr = std::cos(roll * 0.5);
  const double sr = std::sin(roll * 0.5);
  const double cp = std::cos(pitch * 0.5);
  const double sp = std::sin(pitch * 0.5);
  const double cy = std::cos(yaw * 0.5);
  const double sy = std::sin(yaw * 0.5);
  return sdk::Quaternion{
      sr * cp * cy - cr * sp * sy,
      cr * sp * cy + sr * cp * sy,
      cr * cp * sy - sr * sp * cy,
      cr * cp * cy + sr * sp * sy,
  };
}

/// Validates and normalizes a quaternion (`{x, y, z, w}`), matching `pj::tf::TransformBuffer`'s norm threshold.
[[nodiscard]] inline Expected<sdk::Quaternion> normalizeQuaternion(sdk::Quaternion q, std::string_view field) {
  if (!std::isfinite(q.x) || !std::isfinite(q.y) || !std::isfinite(q.z) || !std::isfinite(q.w)) {
    return unexpected(std::string(field) + " must be finite");
  }
  const double norm_sq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
  if (!std::isfinite(norm_sq) || norm_sq < 1e-12) {
    return unexpected(std::string(field) + " must be a non-zero quaternion");
  }
  const double inv_norm = 1.0 / std::sqrt(norm_sq);
  return sdk::Quaternion{q.x * inv_norm, q.y * inv_norm, q.z * inv_norm, q.w * inv_norm};
}

/// Validates one scripted transform and returns a canonical `sdk::FrameTransform` with a unit quaternion.
[[nodiscard]] inline Expected<sdk::FrameTransform> makeValidatedTransform(
    std::string parent, std::string child, sdk::Vector3 translation, sdk::Quaternion rotation, Timestamp timestamp_ns) {
  if (parent.empty()) {
    return unexpected(std::string("tf: 'parent' must not be empty"));
  }
  if (child.empty()) {
    return unexpected(std::string("tf: 'child' must not be empty"));
  }
  if (parent == child) {
    return unexpected("tf: 'parent' and 'child' must differ ('" + parent + "')");
  }
  if (!std::isfinite(translation.x) || !std::isfinite(translation.y) || !std::isfinite(translation.z)) {
    return unexpected(std::string("tf: 'translation' must be finite"));
  }
  Expected<sdk::Quaternion> unit = normalizeQuaternion(rotation, "tf: 'rotation'");
  if (!unit) {
    return unexpected(std::move(unit.error()));
  }
  sdk::FrameTransform tf;
  tf.timestamp_ns = timestamp_ns;
  tf.parent_frame_id = std::move(parent);
  tf.child_frame_id = std::move(child);
  tf.translation = translation;
  tf.rotation = *unit;
  return tf;
}

}  // namespace PJ::scripting::detail
