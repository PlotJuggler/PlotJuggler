// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// `pj.int64`: an exact 64-bit integer for Luau scripts, whose numbers are doubles (exact only up to 2^53). Filters
// (`pj.time_origin`) and the on-demand object binder (int64 fields, `pj.tf.now`) share it. Private to src/ and part of
// pj_scripting_core.
#pragma once

#include <cstdint>
#include <optional>

#include "lua.h"

namespace PJ::scripting::detail {

/// The userdata tag of a `pj.int64`. Any other tagged userdata in the same VM takes a higher tag (the object binder's
/// start right after it): two kinds on one tag would read each other's bytes.
inline constexpr int kInt64UserdataTag = 1;

/// Installs the `pj.int64` metatable (comparisons, `tostring`, `:diff_s(other)`, `:to_number()`) in `L`'s registry,
/// locked against `getmetatable`. Once per state, before the first `pushInt64`.
void registerInt64(lua_State* L);

/// Pushes `value` as a `pj.int64`.
void pushInt64(lua_State* L, std::int64_t value);

/// The `pj.int64` at `idx`, or nullopt when that value is not one.
[[nodiscard]] std::optional<std::int64_t> toInt64(lua_State* L, int idx);

/// Exact int64 from a `pj.int64` userdata or an exact integral Lua number within int64 range, else nullopt.
[[nodiscard]] std::optional<std::int64_t> toExactInt64(lua_State* L, int idx);

}  // namespace PJ::scripting::detail
