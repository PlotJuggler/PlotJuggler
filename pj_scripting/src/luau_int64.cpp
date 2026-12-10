// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#include "luau_int64.h"

#include <cmath>
#include <limits>
#include <string>

#include "lualib.h"

namespace PJ::scripting::detail {
namespace {

std::int64_t checkInt64(lua_State* L, int index) {
  const std::optional<std::int64_t> value = toInt64(L, index);
  if (!value) {
    luaL_typeerror(L, index, "pj.int64");
  }
  return *value;
}

int lInt64ToString(lua_State* L) {
  const std::string text = std::to_string(checkInt64(L, 1));
  lua_pushlstring(L, text.data(), text.size());
  return 1;
}
int lInt64Eq(lua_State* L) {
  lua_pushboolean(L, checkInt64(L, 1) == checkInt64(L, 2));
  return 1;
}
int lInt64Lt(lua_State* L) {
  lua_pushboolean(L, checkInt64(L, 1) < checkInt64(L, 2));
  return 1;
}
int lInt64Le(lua_State* L) {
  lua_pushboolean(L, checkInt64(L, 1) <= checkInt64(L, 2));
  return 1;
}
/// `a:diff_s(b)`: (a - b) in seconds; exact in the subtraction unless it overflows int64.
int lInt64DiffS(lua_State* L) {
  constexpr std::int64_t kMax = std::numeric_limits<std::int64_t>::max();
  constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min();
  const std::int64_t minuend = checkInt64(L, 1);
  const std::int64_t subtrahend = checkInt64(L, 2);
  const bool overflows = subtrahend < 0 ? minuend > kMax + subtrahend : minuend < kMin + subtrahend;
  const double nanoseconds = overflows ? static_cast<double>(minuend) - static_cast<double>(subtrahend)
                                       : static_cast<double>(minuend - subtrahend);
  lua_pushnumber(L, nanoseconds / 1e9);
  return 1;
}
int lInt64ToNumber(lua_State* L) {
  lua_pushnumber(L, static_cast<double>(checkInt64(L, 1)));
  return 1;
}

constexpr luaL_Reg kMethods[] = {{"diff_s", lInt64DiffS}, {"to_number", lInt64ToNumber}, {nullptr, nullptr}};
constexpr luaL_Reg kMetamethods[] = {
    {"__tostring", lInt64ToString}, {"__eq", lInt64Eq}, {"__lt", lInt64Lt}, {"__le", lInt64Le}, {nullptr, nullptr}};

}  // namespace

void registerInt64(lua_State* L) {
  luaL_newmetatable(L, "pj.int64");  // the registry keeps it alive
  lua_pushstring(L, "locked");
  lua_setfield(L, -2, "__metatable");
  lua_pushvalue(L, -1);
  lua_setuserdatametatable(L, kInt64UserdataTag);
  lua_createtable(L, 0, 2);
  luaL_register(L, nullptr, kMethods);
  lua_setfield(L, -2, "__index");
  luaL_register(L, nullptr, kMetamethods);
  lua_pop(L, 1);
}

void pushInt64(lua_State* L, std::int64_t value) {
  *static_cast<std::int64_t*>(lua_newuserdatataggedwithmetatable(L, sizeof(std::int64_t), kInt64UserdataTag)) = value;
}

std::optional<std::int64_t> toInt64(lua_State* L, int idx) {
  const auto* value = static_cast<const std::int64_t*>(lua_touserdatatagged(L, idx, kInt64UserdataTag));
  return value != nullptr ? std::optional<std::int64_t>(*value) : std::nullopt;
}

std::optional<std::int64_t> toExactInt64(lua_State* L, int idx) {
  if (const std::optional<std::int64_t> exact = toInt64(L, idx)) {
    return exact;
  }
  if (lua_type(L, idx) == LUA_TNUMBER) {
    const double ns = lua_tonumber(L, idx);
    if (std::isfinite(ns) && std::abs(ns) < 9.2e18 && std::floor(ns) == ns) {
      return static_cast<std::int64_t>(ns);
    }
  }
  return std::nullopt;
}

}  // namespace PJ::scripting::detail
