// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// The host-side int64 time rebasing of LuaSisoTransform, against the failure it avoids: an absolute-epoch timestamp
// cast straight to double quantizes to ~256 ns and collapses a sub-microsecond dt. And `pj.time_origin`, which hands
// the script the origin of that rebasing.

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "pj_scripting/lua_mimo_transform.h"
#include "pj_scripting/lua_siso_transform.h"
#include "pj_scripting/script_engine.h"

using namespace PJ::scripting;
using PJ::proc::Sample;

namespace {
constexpr const char* kDerivative = R"LUAU(
return {
  id = "derivative", name = "Derivative",
  create = function(params)
    local has_prev, pt, pv = false, 0.0, 0.0
    return { calculate = function(t, v)
      if not has_prev then has_prev, pt, pv = true, t, v; return nil end
      local dt = t - pt
      local d = (dt ~= 0.0) and (v - pv) / dt or 0.0
      pt, pv = t, v
      return d
    end }
  end,
}
)LUAU";

// A representative absolute-epoch instant (~2026), chosen as an exact multiple of
// 256 so the quantization is unambiguous.
constexpr long long kEpochNs = 1'780'000'000'000'000'000LL;
}  // namespace

TEST(LuaTimePrecision, RebasedDerivativeIsExactAtNanosecondScale) {
  auto engine = makeLuauEngine();
  auto classes = engine->inspectModule(kDerivative, "test");
  ASSERT_TRUE(classes.has_value());
  LuaSisoTransform xf(engine, classes->front(), "{}");

  // Two samples 100 ns apart, sitting at a ~2026 absolute epoch.
  (void)xf.calculateNextPoint(Sample::scalar(kEpochNs, PJ::VarValue{0.0}));
  auto out = xf.calculateNextPoint(Sample::scalar(kEpochNs + 100, PJ::VarValue{1.0}));
  ASSERT_TRUE(out.has_value());
  // dt = 100 ns = 1e-7 s, so d = 1 / 1e-7 = 1e7, exactly (rebasing keeps it).
  EXPECT_NEAR(std::get<double>(out->value()), 1e7, 1.0);
}

TEST(LuaTimePrecision, NaiveAbsoluteEpochInDoubleCollapses100nsDt) {
  // The bug the rebasing avoids: subtracting two absolute-epoch doubles.
  const double t0 = static_cast<double>(kEpochNs);
  const double t1 = static_cast<double>(kEpochNs + 100);
  const double dt_naive_s = (t1 - t0) * 1e-9;
  // 100 ns < the ~256 ns ULP at this magnitude, so the delta vanishes entirely.
  EXPECT_DOUBLE_EQ(dt_naive_s, 0.0);
}

// `pj.time_origin`: the absolute time `t` counts from, so a script can rebuild a sample's own timestamp.

namespace {
// A text class, so the origin reaches the test as its exact decimal digits rather than through a double.
constexpr const char* kOriginText = R"LUAU(
return {
  id = "origin_text", name = "OriginText", output = "string",
  create = function(params)
    if pj.time_origin ~= nil then error("pj.time_origin is set before the first sample") end
    return { calculate = function(t, v) return tostring(pj.time_origin) end }
  end,
}
)LUAU";

constexpr const char* kAbsoluteSeconds = R"LUAU(
return {
  id = "absolute_seconds", name = "AbsoluteSeconds",
  create = function(params)
    return { calculate = function(t, ...) return pj.time_origin:to_number() * 1e-9 + t end }
  end,
}
)LUAU";

FilterClass classOf(const std::shared_ptr<ScriptEngine>& engine, const char* source) {
  auto classes = engine->inspectModule(source, "test");
  EXPECT_TRUE(classes.has_value()) << (classes.has_value() ? "" : classes.error());
  return classes.has_value() ? classes->front() : FilterClass{};
}

std::string textOf(const std::optional<Sample>& out) {
  return out.has_value() && std::holds_alternative<std::string>(out->value()) ? std::get<std::string>(out->value())
                                                                              : std::string("<none>");
}
}  // namespace

TEST(LuaTimeOrigin, IsTheFirstSampleExactlyUntilAReset) {
  auto engine = makeLuauEngine();
  LuaSisoTransform xf(engine, classOf(engine, kOriginText), "{}");
  // Past 2^53, so a double could not carry these nanoseconds.
  const long long first = kEpochNs + 123;
  for (const long long ts : {first, first + 1'000}) {
    EXPECT_EQ(textOf(xf.calculateNextPoint(Sample::scalar(ts, PJ::VarValue{0.0}))), std::to_string(first))
        << xf.error();
  }
  xf.reset();
  const long long later = first + 5'000'000'007LL;
  EXPECT_EQ(textOf(xf.calculateNextPoint(Sample::scalar(later, PJ::VarValue{0.0}))), std::to_string(later))
      << xf.error();
}

TEST(LuaTimeOrigin, PlusTIsTheSampleTime) {
  auto engine = makeLuauEngine();
  LuaSisoTransform xf(engine, classOf(engine, kAbsoluteSeconds), "{}");
  for (const long long ts : {kEpochNs, kEpochNs + 10'000'000LL, kEpochNs + 3'600'000'000'000LL}) {
    auto out = xf.calculateNextPoint(Sample::scalar(ts, PJ::VarValue{0.0}));
    ASSERT_TRUE(out.has_value()) << xf.error();
    // A double of epoch seconds steps by about 0.24 us here.
    EXPECT_NEAR(std::get<double>(out->value()), static_cast<double>(ts) * 1e-9, 1e-6);
  }
}

TEST(LuaTimeOrigin, MimoPlusTIsTheJoinedSampleTime) {
  auto engine = makeLuauEngine();
  LuaMimoTransform xf(engine, classOf(engine, kAbsoluteSeconds), "{}", 1);
  std::vector<PJ::VarValue> output(1);
  PJ::Timestamp out_time = 0;
  const std::vector<PJ::VarValue> inputs{PJ::VarValue{1.0}, PJ::VarValue{2.0}};
  for (const long long ts : {kEpochNs, kEpochNs + 142'857'143LL}) {
    ASSERT_TRUE(xf.calculate(ts, PJ::Span<const PJ::VarValue>(inputs), out_time, output)) << xf.error();
    EXPECT_NEAR(std::get<double>(output[0]), static_cast<double>(ts) * 1e-9, 1e-6);
  }
}

TEST(LuaTimeOrigin, IsReadOnly) {
  constexpr const char* kWrites = R"LUAU(
    return { id = "writes", name = "Writes",
      create = function(p) return { calculate = function(t, v) pj.time_origin = 0; return v end } end }
  )LUAU";
  auto engine = makeLuauEngine();
  LuaSisoTransform xf(engine, classOf(engine, kWrites), "{}");
  EXPECT_FALSE(xf.calculateNextPoint(Sample::scalar(kEpochNs, PJ::VarValue{1.0})).has_value());
  EXPECT_TRUE(xf.failed());
  EXPECT_NE(xf.error().find("readonly"), std::string::npos) << xf.error();
}
