// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#pragma once

// The argument rules of scripted transforms and posed scene entities, shared by the Luau and Python object binders
// and the native builders, so both languages accept and reject the same calls with the same messages.

#include <array>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "native/field_checks.h"
#include "pj_base/builtin/frame_transforms.hpp"
#include "pj_base/expected.hpp"
#include "pj_base/types.hpp"
#include "pj_tf/transform.h"

namespace PJ::scripting::detail {

using pj::tf::kStaticTransformTimestamp;

/// Intrinsic Z-Y-X / extrinsic X-Y-Z (ROS `tf2::Quaternion::setRPY`, aerospace 3-2-1) Euler angles in radians;
/// glm's Euler constructor takes them as (x = roll, y = pitch, z = yaw).
[[nodiscard]] inline Expected<sdk::Quaternion> quatFromRpy(
    double roll, double pitch, double yaw, std::string_view field = "tf: 'rpy'") {
  if (Status finite = native::checkFinite(field, {roll, pitch, yaw}); !finite) {
    return unexpected(std::move(finite.error()));
  }
  const glm::dquat q(glm::dvec3{roll, pitch, yaw});
  return sdk::Quaternion{q.x, q.y, q.z, q.w};
}

/// The orientation from `rotation` or `rpy`, at most one of them; identity when neither is given.
[[nodiscard]] inline Expected<sdk::Quaternion> orientationFrom(
    const std::optional<sdk::Quaternion>& rotation, const std::optional<std::array<double, 3>>& rpy,
    std::string_view rpy_field) {
  if (rotation && rpy) {
    return unexpected(std::string("specify 'rotation' or 'rpy', not both"));
  }
  if (rpy) {
    return quatFromRpy((*rpy)[0], (*rpy)[1], (*rpy)[2], rpy_field);
  }
  return rotation.value_or(sdk::Quaternion{});
}

/// The stored stamp of one scripted transform: `kStaticTransformTimestamp` when `is_static`, else `stamp`, else 0
/// (stamped with the result's stamp at `finish`, `ScriptMedia::stampUnset`).
[[nodiscard]] inline Expected<Timestamp> transformStamp(std::optional<Timestamp> stamp, bool is_static) {
  if (is_static && stamp) {
    return unexpected(std::string("tf: 'static' and 'timestamp_ns' cannot both be set"));
  }
  return is_static ? kStaticTransformTimestamp : stamp.value_or(0);
}

/// Validates and normalizes a quaternion (`{x, y, z, w}`), matching `pj::tf::TransformBuffer`'s norm threshold.
[[nodiscard]] inline Expected<sdk::Quaternion> normalizeQuaternion(sdk::Quaternion q, std::string_view field) {
  if (Status finite = native::checkFinite(field, {q.x, q.y, q.z, q.w}); !finite) {
    return unexpected(std::move(finite.error()));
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
  if (Status checked = native::firstFailure(
          {native::checkNonEmpty("tf: 'parent'", parent), native::checkNonEmpty("tf: 'child'", child),
           native::checkFinite("tf: 'translation'", {translation.x, translation.y, translation.z})});
      !checked) {
    return unexpected(std::move(checked.error()));
  }
  if (parent == child) {
    return unexpected("tf: 'parent' and 'child' must differ ('" + parent + "')");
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
