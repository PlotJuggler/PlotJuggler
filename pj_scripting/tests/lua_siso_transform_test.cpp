// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_scripting/lua_siso_transform.h"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "pj_scripting/lua_mimo_transform.h"
#include "pj_scripting/script_engine.h"

using namespace PJ::scripting;
using PJ::proc::Sample;

namespace {

constexpr const char* kDerivative = R"LUAU(
return {
  id = "derivative", name = "Derivative",
  parameters = {
    { name="use_custom_dt", type="boolean", default=false },
    { name="custom_dt", type="number", default=0.01 },
  },
  create = function(params)
    local use_custom = params.use_custom_dt
    local fixed = params.custom_dt
    local has_prev, pt, pv = false, 0.0, 0.0
    return {
      reset = function() has_prev = false end,
      calculate = function(t, v)
        if not has_prev then has_prev, pt, pv = true, t, v; return nil end
        local dt = use_custom and fixed or (t - pt)
        local d = (dt ~= 0.0) and (v - pv) / dt or 0.0
        pt, pv = t, v
        return d
      end,
    }
  end,
}
)LUAU";

// Pass-through filter declaring output_kind="same" (mirror mode): the output column reuses
// the input's StorageKind. Used to exercise the uint64 mirror path.
constexpr const char* kIdentitySame = R"LUAU(
return {
  id = "identity_same", name = "Identity", output = "same",
  parameters = {},
  create = function(params)
    return { calculate = function(t, v) return v end }
  end,
}
)LUAU";

FilterClass loadDerivative(const std::shared_ptr<ScriptEngine>& engine) {
  auto classes = engine->inspectModule(kDerivative, "test");
  EXPECT_TRUE(classes.has_value());
  return classes->front();
}

double dbl(const Sample& s) {
  return std::get<double>(s.value());
}

}  // namespace

TEST(LuaSisoTransform, FirstSampleSuppressedThenDifferentiates) {
  auto engine = makeLuauEngine();
  LuaSisoTransform xf(engine, loadDerivative(engine), "{}");

  EXPECT_FALSE(xf.calculateNextPoint(Sample::scalar(0, PJ::VarValue{0.0})).has_value());
  auto a = xf.calculateNextPoint(Sample::scalar(1'000'000'000LL, PJ::VarValue{2.0}));  // +1s, v=2
  ASSERT_TRUE(a.has_value());
  EXPECT_DOUBLE_EQ(dbl(*a), 2.0);
  auto b = xf.calculateNextPoint(Sample::scalar(2'000'000'000LL, PJ::VarValue{6.0}));  // +1s, v=6
  ASSERT_TRUE(b.has_value());
  EXPECT_DOUBLE_EQ(dbl(*b), 4.0);
  // The output timestamp is the absolute input spine.
  EXPECT_EQ(b->raw_ts_ns, 2'000'000'000LL);
}

TEST(LuaSisoTransform, ResetClearsStateViaConstructNewAndSwap) {
  auto engine = makeLuauEngine();
  LuaSisoTransform xf(engine, loadDerivative(engine), "{}");
  (void)xf.calculateNextPoint(Sample::scalar(0, PJ::VarValue{0.0}));
  (void)xf.calculateNextPoint(Sample::scalar(1'000'000'000LL, PJ::VarValue{2.0}));
  xf.reset();
  // After reset the next sample is "first" again → suppressed.
  EXPECT_FALSE(xf.calculateNextPoint(Sample::scalar(5'000'000'000LL, PJ::VarValue{9.0})).has_value());
}

TEST(LuaSisoTransform, IdentityAndParamsRoundTrip) {
  auto engine = makeLuauEngine();
  LuaSisoTransform xf(engine, loadDerivative(engine), R"({"use_custom_dt":true,"custom_dt":2.0})");
  EXPECT_STREQ(xf.id(), "derivative");
  EXPECT_EQ(xf.saveParams(), R"({"use_custom_dt":true,"custom_dt":2.0})");
  // custom_dt=2.0 → each step divides by 2: (4-0)/2 = 2 after the first sample.
  (void)xf.calculateNextPoint(Sample::scalar(0, PJ::VarValue{0.0}));
  auto a = xf.calculateNextPoint(Sample::scalar(1'000'000'000LL, PJ::VarValue{4.0}));
  ASSERT_TRUE(a.has_value());
  EXPECT_DOUBLE_EQ(dbl(*a), 2.0);
}

TEST(LuaSisoTransform, OutputKindIsFloat64) {
  auto engine = makeLuauEngine();
  LuaSisoTransform xf(engine, loadDerivative(engine), "{}");
  const PJ::StorageKind in = PJ::StorageKind::kFloat64;
  auto kinds = xf.outputKinds(PJ::Span<const PJ::StorageKind>(&in, 1));
  ASSERT_EQ(kinds.size(), 1u);
  EXPECT_EQ(kinds[0], PJ::StorageKind::kFloat64);
}

TEST(LuaSisoTransform, NonFiniteScriptTimeIsSuppressed) {
  // A script returning a NaN/Inf out_time must NOT produce a corrupt timestamp
  // (llround of NaN is UB) — the host suppresses the sample.
  constexpr const char* kBadTime = R"LUAU(
    return { id="bt", name="BT",
      create = function(p) return { calculate = function(t, v) return (0.0/0.0), v end } end }
  )LUAU";
  auto engine = makeLuauEngine();
  auto classes = engine->inspectModule(kBadTime, "test");
  ASSERT_TRUE(classes.has_value());
  LuaSisoTransform xf(engine, classes->front(), "{}");
  EXPECT_FALSE(xf.calculateNextPoint(Sample::scalar(1'000'000'000LL, PJ::VarValue{5.0})).has_value());
}

TEST(LuaSisoTransform, BadScriptStartsFailed) {
  auto engine = makeLuauEngine();
  FilterClass bad;
  bad.id = "bad";
  bad.source = "return 123";  // not a class table
  LuaSisoTransform xf(engine, bad, "{}");
  EXPECT_TRUE(xf.failed());
  EXPECT_FALSE(xf.calculateNextPoint(Sample::scalar(0, PJ::VarValue{1.0})).has_value());
}

// output_kind="same" on a uint64 column must not clamp the upper half of the domain to INT64_MAX: a pass-through
// filter keeps a value above 2^63 above 2^63.
TEST(LuaSisoTransform, MirrorUint64DoesNotClampUpperHalf) {
  auto engine = makeLuauEngine();
  auto classes = engine->inspectModule(kIdentitySame, "test");
  ASSERT_TRUE(classes.has_value()) << classes.error();
  LuaSisoTransform xf(engine, classes->front(), "{}");

  const std::uint64_t big = std::numeric_limits<std::uint64_t>::max();
  auto out = xf.calculateNextPoint(Sample::scalar(1'000'000'000LL, PJ::VarValue{big}));
  ASSERT_TRUE(out.has_value());
  ASSERT_TRUE(std::holds_alternative<std::uint64_t>(out->value()));
  EXPECT_GT(
      std::get<std::uint64_t>(out->value()), static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()));
}

// `output = "string"` makes a text column: the label is the sample value, nil still skips the sample.
TEST(LuaSisoTransform, StringOutputEmitsTextSamples) {
  constexpr const char* kState = R"LUAU(
    return { id="state", name="State", output="string",
      create = function(p) return { calculate = function(t, v)
        if v == 0 then return nil end
        return v > 0 and "walking" or "falling"
      end } end }
  )LUAU";
  auto engine = makeLuauEngine();
  auto classes = engine->inspectModule(kState, "test");
  ASSERT_TRUE(classes.has_value()) << classes.error();
  LuaSisoTransform xf(engine, classes->front(), "{}");
  const PJ::StorageKind in = PJ::StorageKind::kFloat64;
  EXPECT_EQ(
      xf.outputKinds(PJ::Span<const PJ::StorageKind>(&in, 1)),
      (std::vector<PJ::StorageKind>{PJ::StorageKind::kString}));

  auto walking = xf.calculateNextPoint(Sample::scalar(0, PJ::VarValue{1.0}));
  ASSERT_TRUE(walking.has_value());
  ASSERT_TRUE(std::holds_alternative<std::string>(walking->value()));
  EXPECT_EQ(std::get<std::string>(walking->value()), "walking");
  auto falling = xf.calculateNextPoint(Sample::scalar(1'000'000'000LL, PJ::VarValue{-1.0}));
  ASSERT_TRUE(falling.has_value());
  EXPECT_EQ(std::get<std::string>(falling->value()), "falling");
  EXPECT_FALSE(xf.calculateNextPoint(Sample::scalar(2'000'000'000LL, PJ::VarValue{0.0})).has_value());
  EXPECT_FALSE(xf.failed());
}

// A text input reaches the script as a string, so a formula can compare it with a label.
TEST(LuaSisoTransform, TextInputReachesTheScriptAsAString) {
  constexpr const char* kIsWalking = R"LUAU(
    return { id="is_walking", name="IsWalking",
      create = function(p) return { calculate = function(t, v)
        if type(v) ~= "string" then return -1 end
        if v == "walking" then return 1 else return 0 end
      end } end }
  )LUAU";
  auto engine = makeLuauEngine();
  auto classes = engine->inspectModule(kIsWalking, "test");
  ASSERT_TRUE(classes.has_value()) << classes.error();
  LuaSisoTransform xf(engine, classes->front(), "{}");

  auto walking = xf.calculateNextPoint(Sample::scalar(0, PJ::VarValue{std::string("walking")}));
  ASSERT_TRUE(walking.has_value()) << xf.error();
  EXPECT_DOUBLE_EQ(dbl(*walking), 1.0);
  auto falling = xf.calculateNextPoint(Sample::scalar(1'000'000'000LL, PJ::VarValue{std::string("falling")}));
  ASSERT_TRUE(falling.has_value()) << xf.error();
  EXPECT_DOUBLE_EQ(dbl(*falling), 0.0);
  EXPECT_FALSE(xf.failed());
}

// Arithmetic on a text input is a script error that names the string, never a silent 0.
TEST(LuaSisoTransform, ArithmeticOnTextFailsNamingTheString) {
  constexpr const char* kDouble = R"LUAU(
    return { id="twice", name="Twice",
      create = function(p) return { calculate = function(t, v) return v * 2 end } end }
  )LUAU";
  auto engine = makeLuauEngine();
  auto classes = engine->inspectModule(kDouble, "test");
  ASSERT_TRUE(classes.has_value()) << classes.error();
  LuaSisoTransform xf(engine, classes->front(), "{}");

  EXPECT_FALSE(xf.calculateNextPoint(Sample::scalar(0, PJ::VarValue{std::string("walking")})).has_value());
  EXPECT_TRUE(xf.failed());
  EXPECT_NE(xf.error().find("arithmetic"), std::string::npos) << xf.error();
  EXPECT_NE(xf.error().find("string"), std::string::npos) << xf.error();
}

// A class's `join` field is the node's join policy: exact unless it says "hold". A misspelt value fails the multi-input
// transform instead of joining on exact timestamps, and a one-input class may keep the name for its own use.
TEST(LuaMimoTransform, JoinFieldSetsTheJoinPolicy) {
  const auto sum = [](const std::string& join_field) {
    return "return { id=\"sum\", name=\"Sum\", " + join_field +
           " create = function(p) return { calculate = function(t, a, b) return a + b end } end }";
  };
  auto engine = makeLuauEngine();
  const auto policy = [&](const std::string& join_field) {
    auto classes = engine->inspectModule(sum(join_field), "test");
    EXPECT_TRUE(classes.has_value()) << (classes.has_value() ? "" : classes.error());
    return LuaMimoTransform(engine, classes->front(), "{}", 1).joinPolicy();
  };
  EXPECT_EQ(policy(""), PJ::JoinPolicy::kExact);
  EXPECT_EQ(policy("join = \"exact\","), PJ::JoinPolicy::kExact);
  EXPECT_EQ(policy("join = \"hold\","), PJ::JoinPolicy::kHold);
  // Only text is the setting: a class that already keeps something else under the name still loads.
  EXPECT_EQ(policy("join = 2,"), PJ::JoinPolicy::kExact);
  EXPECT_EQ(policy("join = function(a, b) return a .. b end,"), PJ::JoinPolicy::kExact);

  auto misspelt = engine->inspectModule(sum("join = \"nearest\","), "test");
  ASSERT_TRUE(misspelt.has_value()) << misspelt.error();
  const LuaMimoTransform refused(engine, misspelt->front(), "{}", 1);
  ASSERT_TRUE(refused.failed());
  EXPECT_NE(refused.error().find("`join` must be \"exact\" or \"hold\""), std::string::npos) << refused.error();
  EXPECT_NE(refused.error().find("nearest"), std::string::npos) << refused.error();

  auto one_input = engine->inspectModule(
      "return { id=\"sep\", name=\"Sep\", join = \",\", create = function(p) return { calculate = "
      "function(t, v) return v end } end }",
      "test");
  ASSERT_TRUE(one_input.has_value()) << one_input.error();
  LuaSisoTransform siso(engine, one_input->front(), "{}");
  const auto out = siso.calculateNextPoint(Sample::scalar(0, PJ::VarValue{4.0}));
  ASSERT_TRUE(out.has_value()) << siso.error();
  EXPECT_DOUBLE_EQ(dbl(*out), 4.0);
}

// Under join = "hold", `clock_input` picks the input the rows follow (0 is `v`, 1 is `v1`) and `max_age` (seconds) how
// old a held sample may be. A value that is not a whole input number or not a non-negative age fails the transform.
TEST(LuaMimoTransform, ClockInputAndMaxAgeFieldsSetTheHoldJoin) {
  auto engine = makeLuauEngine();
  const auto make = [&](const std::string& fields) {
    auto classes = engine->inspectModule(
        "return { id=\"sum\", name=\"Sum\", " + fields +
            " create = function(p) return { calculate = function(t, a, b) return a + b end } end }",
        "test");
    EXPECT_TRUE(classes.has_value()) << (classes.has_value() ? "" : classes.error());
    return std::make_unique<LuaMimoTransform>(engine, classes->front(), "{}", 1);
  };
  EXPECT_EQ(make("join = \"hold\",")->holdJoin(), PJ::HoldJoin{});
  const auto set = make("join = \"hold\", clock_input = 1, max_age = 0.25,");
  EXPECT_FALSE(set->failed()) << set->error();
  EXPECT_EQ(set->holdJoin(), (PJ::HoldJoin{.clock_input = 1, .max_age = 250'000'000}));
  // Only a hold join reads them, and only numbers: a positive age is at least 1 ns, an infinite one no limit.
  EXPECT_FALSE(make("clock_input = 1.5, max_age = -1,")->failed());
  EXPECT_EQ(make("join = \"hold\", clock_input = \"1\", max_age = \"-1\",")->holdJoin(), PJ::HoldJoin{});
  EXPECT_EQ(make("join = \"hold\", max_age = 1e-10,")->holdJoin().max_age, 1);
  const auto unlimited = make("join = \"hold\", max_age = math.huge,");
  EXPECT_FALSE(unlimited->failed()) << unlimited->error();
  EXPECT_EQ(unlimited->holdJoin().max_age, 0);

  const auto fractional = make("join = \"hold\", clock_input = 1.5,");
  ASSERT_TRUE(fractional->failed());
  EXPECT_NE(fractional->error().find("`clock_input`"), std::string::npos) << fractional->error();
  const auto negative = make("join = \"hold\", max_age = -1,");
  ASSERT_TRUE(negative->failed());
  EXPECT_NE(negative->error().find("`max_age`"), std::string::npos) << negative->error();
}

// A MIMO formula sees each input with its own kind: an integer widens to a number, text stays a string.
TEST(LuaMimoTransform, MixedNumberAndTextInputsKeepTheirKinds) {
  constexpr const char* kGate = R"LUAU(
    return { id="gate", name="Gate",
      create = function(p) return { calculate = function(t, speed, state)
        if type(speed) ~= "number" or type(state) ~= "string" then return -1 end
        if state == "walking" then return speed else return 0 end
      end } end }
  )LUAU";
  auto engine = makeLuauEngine();
  auto classes = engine->inspectModule(kGate, "test");
  ASSERT_TRUE(classes.has_value()) << classes.error();
  LuaMimoTransform xf(engine, classes->front(), "{}", 1);

  std::vector<PJ::VarValue> output(1);
  PJ::Timestamp out_time = 0;
  const std::vector<PJ::VarValue> walking{PJ::VarValue{2.5}, PJ::VarValue{std::string("walking")}};
  ASSERT_TRUE(xf.calculate(0, PJ::Span<const PJ::VarValue>(walking), out_time, output)) << xf.error();
  EXPECT_DOUBLE_EQ(std::get<double>(output[0]), 2.5);
  const std::vector<PJ::VarValue> falling{PJ::VarValue{std::int64_t{7}}, PJ::VarValue{std::string("falling")}};
  ASSERT_TRUE(xf.calculate(1, PJ::Span<const PJ::VarValue>(falling), out_time, output)) << xf.error();
  EXPECT_DOUBLE_EQ(std::get<double>(output[0]), 0.0);
  EXPECT_FALSE(xf.failed());
}
