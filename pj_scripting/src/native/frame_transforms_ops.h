// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <memory>
#include <string>

#include "pj_base/builtin/frame_transforms.hpp"
#include "pj_base/expected.hpp"
#include "pj_base/types.hpp"
#include "pj_scripting/memory_budget.h"

// Native FrameTransforms builder behind `pj.tf.new()` in Luau and Python on-demand scripts.
namespace PJ::scripting::native {

/// Accumulates `sdk::FrameTransform` entries; `finish()` consumes the builder and returns a `sdk::FrameTransforms`
/// batch. Every entry is charged to the evaluation's native budget before it is stored. Entries left at
/// `timestamp_ns == 0` are stamped with the result's stamp by the binder (`ScriptMedia::stampUnset`); entries with
/// `kStaticTransformTimestamp` or an explicit non-zero stamp keep theirs.
class FrameTransformsBuilder {
 public:
  [[nodiscard]] static Expected<FrameTransformsBuilder> create(std::shared_ptr<MemoryBudget> budget);

  [[nodiscard]] Status add(
      std::string parent, std::string child, sdk::Vector3 translation, sdk::Quaternion rotation,
      Timestamp timestamp_ns);

  [[nodiscard]] Charged<sdk::FrameTransforms> finish() &&;

 private:
  FrameTransformsBuilder(sdk::FrameTransforms batch, MemoryReservation charge)
      : batch_(std::move(batch)), charge_(std::move(charge)) {}

  sdk::FrameTransforms batch_;
  MemoryReservation charge_;
};

}  // namespace PJ::scripting::native
