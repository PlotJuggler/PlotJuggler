// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// The host-side int64 time rebasing of LuaSisoTransform, against the failure it avoids: an absolute-epoch timestamp
// cast straight to double quantizes to ~256 ns and collapses a sub-microsecond dt. And the opt-out: a class whose
// `time` is "absolute" gets the sample's own timestamp.

#include <gtest/gtest.h>

#include <cmath>
#include <cstdlib>
#include <initializer_list>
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

// Returns its `t`, or `(t + 1, t)` when `shift` is set; `time_field` is the class's `time` entry ("" for none).
std::string timeEcho(const std::string& time_field, bool shift = false) {
  return "return { id = \"echo\", name = \"Echo\", " + time_field +
         "\n  create = function(params)\n    return { calculate = function(t, v) " +
         (shift ? "return t + 1.0, t" : "return t") + " end }\n  end,\n}\n";
}

FilterClass classOf(const std::shared_ptr<ScriptEngine>& engine, const std::string& source) {
  auto classes = engine->inspectModule(source, "test");
  EXPECT_TRUE(classes.has_value()) << (classes.has_value() ? "" : classes.error());
  return classes.has_value() ? classes->front() : FilterClass{};
}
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

// `time = "absolute"`: `t` is the sample's own timestamp in seconds, so nodes that start at different samples share
// one time base; without the field (or with "relative") each node counts from its own first sample.
TEST(LuaTimePrecision, AbsoluteTimeClassSeesTheSampleTimestamp) {
  auto engine = makeLuauEngine();
  const FilterClass absolute = classOf(engine, timeEcho("time = \"absolute\","));
  EXPECT_TRUE(absolute.absolute_time);
  constexpr long long kLater = kEpochNs + 3'000'000;  // 3 ms after the first node's first sample
  constexpr double kEpochSec = static_cast<double>(kEpochNs) * 1e-9;

  LuaSisoTransform first(engine, absolute, "{}");
  LuaSisoTransform second(engine, absolute, "{}");
  auto a = first.calculateNextPoint(Sample::scalar(kEpochNs, PJ::VarValue{0.0}));
  auto b = second.calculateNextPoint(Sample::scalar(kLater, PJ::VarValue{0.0}));
  ASSERT_TRUE(a.has_value()) << first.error();
  ASSERT_TRUE(b.has_value()) << second.error();
  EXPECT_NEAR(std::get<double>(a->value()), kEpochSec, 1e-6);
  EXPECT_NEAR(std::get<double>(b->value()), kEpochSec + 0.003, 1e-6);
  EXPECT_EQ(b->raw_ts_ns, kLater);

  // A recompute rebuilds the instance: an absolute class has no origin to capture again.
  first.reset();
  auto again = first.calculateNextPoint(Sample::scalar(kLater, PJ::VarValue{0.0}));
  ASSERT_TRUE(again.has_value()) << first.error();
  EXPECT_NEAR(std::get<double>(again->value()), kEpochSec + 0.003, 1e-6);

  for (const char* field : {"", "time = \"relative\","}) {
    const FilterClass relative = classOf(engine, timeEcho(field));
    EXPECT_FALSE(relative.absolute_time) << field;
    LuaSisoTransform node(engine, relative, "{}");
    auto zero = node.calculateNextPoint(Sample::scalar(kLater, PJ::VarValue{0.0}));
    ASSERT_TRUE(zero.has_value()) << node.error();
    EXPECT_DOUBLE_EQ(std::get<double>(zero->value()), 0.0) << field;
  }
}

// An explicit output time of an absolute class is on the same base as its `t`: a computed one lands on the nanosecond
// nearest the number returned, an unchanged `t` on the input's own timestamp.
TEST(LuaTimePrecision, AbsoluteTimeClassReturnsOutputTimeOnTheSameBase) {
  auto engine = makeLuauEngine();
  LuaSisoTransform xf(engine, classOf(engine, timeEcho("time = \"absolute\",", /*shift=*/true)), "{}");
  auto out = xf.calculateNextPoint(Sample::scalar(kEpochNs, PJ::VarValue{0.0}));
  ASSERT_TRUE(out.has_value()) << xf.error();
  EXPECT_LE(std::llabs(out->raw_ts_ns - (kEpochNs + 1'000'000'000LL)), 256);

  // A time the script computes itself is used as returned: every sample of one second lands on that second.
  constexpr const char* kWholeSecond = R"LUAU(
    return { id = "whole_second", name = "Whole second", time = "absolute",
      create = function(params) return { calculate = function(t, v) return math.floor(t), v end } end }
  )LUAU";
  LuaSisoTransform floored(engine, classOf(engine, kWholeSecond), "{}");
  for (const long long offset_ns : {0LL, 123'457LL, 370'371LL}) {
    auto snapped = floored.calculateNextPoint(Sample::scalar(kEpochNs + offset_ns, PJ::VarValue{0.0}));
    ASSERT_TRUE(snapped.has_value()) << floored.error();
    EXPECT_EQ(snapped->raw_ts_ns, kEpochNs);
  }

  // An unchanged `t` keeps the input's timestamp to the nanosecond, though the double it travelled as cannot hold it.
  constexpr const char* kSameTime = R"LUAU(
    return { id = "same_time", name = "Same time", time = "absolute",
      create = function(params) return { calculate = function(t, v) return t, v end } end }
  )LUAU";
  LuaSisoTransform same(engine, classOf(engine, kSameTime), "{}");
  constexpr long long kOddNs = kEpochNs + 123;
  auto kept = same.calculateNextPoint(Sample::scalar(kOddNs, PJ::VarValue{0.0}));
  ASSERT_TRUE(kept.has_value()) << same.error();
  EXPECT_EQ(kept->raw_ts_ns, kOddNs);
}

TEST(LuaTimePrecision, AbsoluteTimeReachesAMultiInputClass) {
  constexpr const char* kStamp = R"LUAU(
    return { id = "stamp", name = "Stamp", time = "absolute",
      create = function(params) return { calculate = function(t, a, b) return t, a + b end } end }
  )LUAU";
  auto engine = makeLuauEngine();
  LuaMimoTransform xf(engine, classOf(engine, kStamp), "{}", 2);
  std::vector<PJ::VarValue> output(2);
  PJ::Timestamp out_time = 0;
  const std::vector<PJ::VarValue> inputs{PJ::VarValue{1.0}, PJ::VarValue{2.0}};
  ASSERT_TRUE(xf.calculate(kEpochNs, PJ::Span<const PJ::VarValue>(inputs), out_time, output)) << xf.error();
  EXPECT_NEAR(std::get<double>(output[0]), static_cast<double>(kEpochNs) * 1e-9, 1e-6);
  EXPECT_DOUBLE_EQ(std::get<double>(output[1]), 3.0);
  EXPECT_EQ(out_time, kEpochNs);
}

// A misspelt `time` is a class error, not a silent relative time.
TEST(LuaTimePrecision, UnknownTimeFieldIsRefused) {
  auto engine = makeLuauEngine();
  auto classes = engine->inspectModule(timeEcho("time = \"epoch\","), "test");
  ASSERT_FALSE(classes.has_value());
  EXPECT_NE(classes.error().find("`time` must be \"relative\" or \"absolute\""), std::string::npos) << classes.error();
  EXPECT_NE(classes.error().find("epoch"), std::string::npos) << classes.error();
}

// Only text is the setting: a class that keeps something else under `time` loads as it always did.
TEST(LuaTimePrecision, TimeFieldThatIsNotTextIsNotTheSetting) {
  auto engine = makeLuauEngine();
  auto classes = engine->inspectModule(timeEcho("time = 0,"), "test");
  ASSERT_TRUE(classes.has_value()) << classes.error();
  ASSERT_EQ(classes->size(), 1u);
  EXPECT_FALSE(classes->front().absolute_time);
}
