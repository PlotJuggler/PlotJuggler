// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// A field whose value type drifts across records (JSON sign flips, 1 vs 1.5,
// ...) keeps the column type it was created with: values that convert exactly
// are stored converted, the rest become null for that field only — the other
// fields of the record still land.

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "pj_base/dataset.hpp"
#include "pj_base/sdk/plugin_data_api.hpp"
#include "pj_base/types.hpp"
#include "pj_datastore/chunk.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/merge_result.hpp"
#include "pj_datastore/plugin_data_host.hpp"
#include "pj_datastore/topic_storage.hpp"
#include "pj_datastore/writer.hpp"

namespace PJ {
namespace {

std::vector<std::string> g_warnings;

struct Fixture : ::testing::Test {
  DataEngine engine;
  std::optional<DatastoreSourceWriteHost> host;
  std::optional<sdk::SourceWriteHostView> writer;
  sdk::TopicHandle topic{};

  void SetUp() override {
    g_warnings.clear();
    setIngestWarningHandler([](std::string_view message) { g_warnings.emplace_back(message); });
    const auto td = engine.createTimeDomain("td");
    const auto ds = engine.createDataset(DatasetDescriptor{.source_name = "src", .time_domain_id = *td});
    host.emplace(engine, PJ_data_source_handle_t{static_cast<uint32_t>(*ds)});
    writer.emplace(host->raw());
    topic = *writer->ensureTopic("battery");
  }

  void TearDown() override {
    setIngestWarningHandler(nullptr);
  }

  [[nodiscard]] bool append(Timestamp ts, std::vector<sdk::NamedFieldValue> fields) {
    return writer->appendRecord(topic, ts, fields).has_value();
  }

  // Stored values of `field` in row order; nullopt for null rows.
  [[nodiscard]] std::vector<std::optional<double>> values(std::string_view field) {
    host->flushPending();
    const auto lock = engine.lockEngine();
    std::vector<std::optional<double>> out;
    for (const auto& chunk : engine.getTopicStorage(topic.id)->sealedChunks()) {
      for (std::size_t c = 0; c < chunk.columns.size(); ++c) {
        if (chunk.columns[c].descriptor->field_path != field) {
          continue;
        }
        for (std::size_t row = 0; row < chunk.timestamps.size(); ++row) {
          out.push_back(chunk.isNull(c, row) ? std::nullopt : std::optional(chunk.readNumericAsDouble(c, row)));
        }
      }
    }
    return out;
  }

  [[nodiscard]] PrimitiveType columnType(std::string_view field) {
    const auto lock = engine.lockEngine();
    for (const auto& col : engine.getTopicStorage(topic.id)->columnDescriptors()) {
      if (col.field_path == field) {
        return col.logical_type;
      }
    }
    return PrimitiveType::kUnspecified;
  }
};

using IngestTypeCoercionTest = Fixture;
using Values = std::vector<std::optional<double>>;

TEST_F(IngestTypeCoercionTest, SignFlipKeepsSignedColumn) {
  ASSERT_TRUE(append(1, {{.name = "current", .value = int64_t{-20}}}));
  ASSERT_TRUE(append(2, {{.name = "current", .value = uint64_t{0}}}));
  ASSERT_TRUE(append(3, {{.name = "current", .value = uint64_t{15}}}));
  EXPECT_EQ(values("current"), (Values{-20.0, 0.0, 15.0}));
  EXPECT_EQ(columnType("current"), PrimitiveType::kInt64);
  EXPECT_TRUE(g_warnings.empty());
}

TEST_F(IngestTypeCoercionTest, IntegersIntoFloatColumn) {
  ASSERT_TRUE(append(1, {{.name = "x", .value = 1.5}}));
  ASSERT_TRUE(append(2, {{.name = "x", .value = int64_t{3}}}));
  ASSERT_TRUE(append(3, {{.name = "x", .value = uint64_t{1} << 53}}));
  EXPECT_EQ(values("x"), (Values{1.5, 3.0, 9007199254740992.0}));
  EXPECT_EQ(columnType("x"), PrimitiveType::kFloat64);
}

TEST_F(IngestTypeCoercionTest, WholeDoubleIntoIntegerColumn) {
  ASSERT_TRUE(append(1, {{.name = "x", .value = int64_t{1}}}));
  ASSERT_TRUE(append(2, {{.name = "x", .value = 2.0}}));
  EXPECT_EQ(values("x"), (Values{1.0, 2.0}));
  EXPECT_TRUE(g_warnings.empty());
}

TEST_F(IngestTypeCoercionTest, InexactValueNullsOnlyThatFieldAndWarnsOnce) {
  ASSERT_TRUE(append(1, {{.name = "x", .value = int64_t{1}}, {.name = "y", .value = int64_t{10}}}));
  ASSERT_TRUE(append(2, {{.name = "x", .value = 1.5}, {.name = "y", .value = int64_t{20}}}));
  ASSERT_TRUE(append(3, {{.name = "x", .value = 2.5}, {.name = "y", .value = int64_t{30}}}));
  EXPECT_EQ(values("x"), (Values{1.0, std::nullopt, std::nullopt}));
  EXPECT_EQ(values("y"), (Values{10.0, 20.0, 30.0}));
  ASSERT_EQ(g_warnings.size(), 1U);
  EXPECT_NE(g_warnings[0].find("battery/x"), std::string::npos) << g_warnings[0];
}

TEST_F(IngestTypeCoercionTest, OutOfRangeAndNonNumericValuesBecomeNull) {
  ASSERT_TRUE(append(1, {{.name = "i", .value = int64_t{0}}, {.name = "f", .value = 0.0}}));
  ASSERT_TRUE(append(
      2, {{.name = "i", .value = std::numeric_limits<uint64_t>::max()},
          {.name = "f", .value = std::numeric_limits<int64_t>::max()}}));  // 2^63-1: not exact in double
  ASSERT_TRUE(append(3, {{.name = "i", .value = std::nan("")}, {.name = "f", .value = std::string_view("1")}}));
  ASSERT_TRUE(append(4, {{.name = "i", .value = true}, {.name = "f", .value = (int64_t{1} << 53) + 1}}));
  EXPECT_EQ(values("i"), (Values{0.0, std::nullopt, std::nullopt, std::nullopt}));
  EXPECT_EQ(values("f"), (Values{0.0, std::nullopt, std::nullopt, std::nullopt}));
  EXPECT_EQ(g_warnings.size(), 2U);  // once per field
}

TEST_F(IngestTypeCoercionTest, NarrowIntegerColumnChecksRange) {
  ASSERT_TRUE(writer->ensureField(topic, "n", PrimitiveType::kInt16).has_value());
  ASSERT_TRUE(append(1, {{.name = "n", .value = int64_t{-32768}}}));
  ASSERT_TRUE(append(2, {{.name = "n", .value = uint64_t{32768}}}));
  EXPECT_EQ(values("n"), (Values{-32768.0, std::nullopt}));
}

TEST_F(IngestTypeCoercionTest, BoundRecordConvertsToDeclaredType) {
  const auto field = *writer->ensureField(topic, "ax", PrimitiveType::kFloat64);
  const std::vector<sdk::BoundFieldValue> ok = {{.field = field, .value = int32_t{42}}};
  ASSERT_TRUE(writer->appendBoundRecord(topic, 1, ok).has_value());
  const std::vector<sdk::BoundFieldValue> bad = {{.field = field, .value = std::string_view("x")}};
  ASSERT_TRUE(writer->appendBoundRecord(topic, 2, bad).has_value());
  EXPECT_EQ(values("ax"), (Values{42.0, std::nullopt}));
  EXPECT_EQ(g_warnings.size(), 1U);
}

TEST_F(IngestTypeCoercionTest, ExplicitEnsureFieldStillRejectsTypeChange) {
  ASSERT_TRUE(writer->ensureField(topic, "ax", PrimitiveType::kInt64).has_value());
  EXPECT_FALSE(writer->ensureField(topic, "ax", PrimitiveType::kFloat64).has_value());
}

// setTarget() starts a fresh write core with empty caches: the existing column
// must still be found (by name) and the value converted, not rejected.
TEST_F(IngestTypeCoercionTest, FreshCoreAfterSetTargetAdoptsExistingColumnType) {
  ASSERT_TRUE(append(1, {{.name = "current", .value = int64_t{-20}}}));
  host->setTarget(&engine);
  ASSERT_TRUE(append(2, {{.name = "current", .value = uint64_t{5}}}));
  EXPECT_EQ(values("current"), (Values{-20.0, 5.0}));
  EXPECT_EQ(columnType("current"), PrimitiveType::kInt64);
}

// DataWriter::appendScalar stores a value whose own type differs from the series' declared one as the declared type:
// written at its own width, an int into a float64 series left the column a few bytes per row short of its rows, and
// every reader of the later rows read past the buffer.
TEST(ScalarSeriesTypeCoercionTest, ValuesOfAnotherTypeAreStoredAsTheSeriesType) {
  const std::vector<NumericType> declared = {NumericType::kFloat32, NumericType::kFloat64, NumericType::kInt8,
                                             NumericType::kInt32,   NumericType::kInt64,   NumericType::kUint8,
                                             NumericType::kUint32,  NumericType::kUint64};
  const std::vector<NumericValue> written = {int32_t{7}, 7.0, 7.0F, int64_t{7}, uint8_t{7}, uint64_t{7}, int16_t{7}};
  for (const NumericType type : declared) {
    for (const NumericValue& value : written) {
      DataEngine engine;
      const auto dataset = *engine.createDataset(DatasetDescriptor{.source_name = "src", .time_domain_id = 0});
      DataWriter writer(engine);
      const auto series = *writer.registerScalarSeries(dataset, "s", type);
      for (Timestamp t = 0; t < 10; ++t) {
        writer.appendScalar(series, t, value);
      }
      engine.commitChunks(writer.flushAll());
      Values stored;
      for (const auto& chunk : engine.getTopicStorage(series.topic_id)->sealedChunks()) {
        for (std::size_t row = 0; row < chunk.timestamps.size(); ++row) {
          stored.push_back(chunk.isNull(0, row) ? std::nullopt : std::optional(chunk.readNumericAsDouble(0, row)));
        }
      }
      EXPECT_EQ(stored, Values(10, 7.0)) << "declared " << static_cast<int>(type) << ", value index " << value.index();
    }
  }
}

// A value the declared type cannot hold exactly is stored as null, as a plugin's record field is.
TEST(ScalarSeriesTypeCoercionTest, AValueTheSeriesTypeCannotHoldIsNull) {
  DataEngine engine;
  const auto dataset = *engine.createDataset(DatasetDescriptor{.source_name = "src", .time_domain_id = 0});
  DataWriter writer(engine);
  const auto series = *writer.registerScalarSeries(dataset, "s", NumericType::kInt32);
  writer.appendScalar(series, 0, 1.5);
  writer.appendScalar(series, 1, std::nan(""));
  writer.appendScalar(series, 2, uint64_t{1} << 40);
  writer.appendScalar(series, 3, -2.0);
  engine.commitChunks(writer.flushAll());
  Values stored;
  for (const auto& chunk : engine.getTopicStorage(series.topic_id)->sealedChunks()) {
    for (std::size_t row = 0; row < chunk.timestamps.size(); ++row) {
      stored.push_back(chunk.isNull(0, row) ? std::nullopt : std::optional(chunk.readNumericAsDouble(0, row)));
    }
  }
  EXPECT_EQ(stored, (Values{std::nullopt, std::nullopt, std::nullopt, -2.0}));
}

// A float series takes the nearest value it holds: declaring float32 accepts its precision, and nulling every double
// that is not exact in it would leave a series fed computed values almost empty. Only a finite value beyond the type's
// range is null.
TEST(ScalarSeriesTypeCoercionTest, AFloatSeriesRoundsAndNullsOnlyBeyondItsRange) {
  DataEngine engine;
  const auto dataset = *engine.createDataset(DatasetDescriptor{.source_name = "src", .time_domain_id = 0});
  DataWriter writer(engine);
  const auto f32 = *writer.registerScalarSeries(dataset, "f32", NumericType::kFloat32);
  const auto f64 = *writer.registerScalarSeries(dataset, "f64", NumericType::kFloat64);
  writer.appendScalar(f32, 0, 0.1);
  writer.appendScalar(f32, 1, 1e300);
  writer.appendScalar(f32, 2, std::numeric_limits<double>::infinity());
  writer.appendScalar(f32, 3, (int64_t{1} << 24) + 1);
  writer.appendScalar(f64, 0, (int64_t{1} << 53) + 1);
  writer.appendScalar(f64, 1, std::numeric_limits<uint64_t>::max());
  engine.commitChunks(writer.flushAll());
  const auto read = [&](const ScalarSeriesHandle& series) {
    Values stored;
    for (const auto& chunk : engine.getTopicStorage(series.topic_id)->sealedChunks()) {
      for (std::size_t row = 0; row < chunk.timestamps.size(); ++row) {
        stored.push_back(chunk.isNull(0, row) ? std::nullopt : std::optional(chunk.readNumericAsDouble(0, row)));
      }
    }
    return stored;
  };
  EXPECT_EQ(
      read(f32), (Values{
                     static_cast<double>(0.1F), std::nullopt, std::numeric_limits<double>::infinity(),
                     static_cast<double>(1 << 24)}));
  EXPECT_EQ(read(f64), (Values{static_cast<double>(int64_t{1} << 53), 0x1p64}));
}

// A schemaless topic with one column of each storage kind, in this order, written through DataWriter.
struct KindTopic {
  static constexpr std::array<PrimitiveType, 7> kTypes = {
      PrimitiveType::kFloat32, PrimitiveType::kFloat64, PrimitiveType::kInt32, PrimitiveType::kInt64,
      PrimitiveType::kUint64,  PrimitiveType::kBool,    PrimitiveType::kString};
  static constexpr std::size_t kF32 = 0, kF64 = 1, kI32 = 2, kI64 = 3, kU64 = 4, kBool = 5, kString = 6;

  DataEngine engine;
  DataWriter writer{engine};
  std::vector<PrimitiveType> types;
  TopicId topic = 0;

  explicit KindTopic(
      std::vector<PrimitiveType> column_types = {kTypes.begin(), kTypes.end()}, uint32_t max_chunk_rows = 1024)
      : types(std::move(column_types)) {
    const auto dataset = *engine.createDataset(DatasetDescriptor{.source_name = "src", .time_domain_id = 0});
    TopicDescriptor desc;
    desc.name = "t";
    desc.max_chunk_rows = max_chunk_rows;
    topic = *writer.registerTopic(dataset, desc);
    for (std::size_t col = 0; col < types.size(); ++col) {
      EXPECT_EQ(*writer.ensureColumn(topic, "c" + std::to_string(col), types[col]), col);
    }
  }

  void commit() {
    engine.commitChunks(writer.flushAll());
  }

  // Stored values of column `col` in row order, as doubles (bools 0 or 1); nullopt for null rows.
  [[nodiscard]] Values read(std::size_t col) {
    Values out;
    for (const auto& chunk : engine.getTopicStorage(topic)->sealedChunks()) {
      for (std::size_t row = 0; row < chunk.timestamps.size(); ++row) {
        if (chunk.isNull(col, row)) {
          out.emplace_back(std::nullopt);
        } else if (types[col] == PrimitiveType::kBool) {
          out.emplace_back(chunk.readBool(col, row) ? 1.0 : 0.0);
        } else {
          out.emplace_back(chunk.readNumericAsDouble(col, row));
        }
      }
    }
    return out;
  }
};

// Writes 0, 1, 0, 1, ... as T into every numeric and bool column, then reads them back.
template <typename T>
void expectEveryColumnHoldsAlternatingBits() {
  KindTopic kt;
  constexpr int kRows = 64;
  for (int i = 0; i < kRows; ++i) {
    ASSERT_TRUE(kt.writer.beginRow(kt.topic, i).has_value());
    for (std::size_t col = 0; col < KindTopic::kString; ++col) {
      kt.writer.set<T>(kt.topic, col, static_cast<T>(i % 2));
    }
    ASSERT_TRUE(kt.writer.finishRow(kt.topic).has_value());
  }
  kt.commit();
  Values expected;
  for (int i = 0; i < kRows; ++i) {
    expected.emplace_back(i % 2);
  }
  for (std::size_t col = 0; col < KindTopic::kString; ++col) {
    EXPECT_EQ(kt.read(col), expected) << "column " << col;
  }
}

// DataWriter::set<T> stores a value of another storage kind as the column's kind: set at its own width, it left the
// column short of (or past) its rows, and readers indexing at the declared width read out of its buffer.
TEST(RowWriterTypeCoercionTest, ANumberOfAnotherKindIsStoredAsTheColumnKind) {
  expectEveryColumnHoldsAlternatingBits<float>();
  expectEveryColumnHoldsAlternatingBits<double>();
  expectEveryColumnHoldsAlternatingBits<int32_t>();
  expectEveryColumnHoldsAlternatingBits<int64_t>();
  expectEveryColumnHoldsAlternatingBits<uint64_t>();
  expectEveryColumnHoldsAlternatingBits<bool>();
}

// The rules appendScalar uses: a float column rounds (null only for a finite value beyond its range), an integer or
// bool column takes the exact value or null.
TEST(RowWriterTypeCoercionTest, ConversionRoundsIntoFloatsAndIsExactOrNullIntoIntegers) {
  KindTopic kt;
  ASSERT_TRUE(kt.writer.beginRow(kt.topic, 0).has_value());
  kt.writer.set<double>(kt.topic, KindTopic::kF32, 0.1);
  kt.writer.set<int64_t>(kt.topic, KindTopic::kF64, (int64_t{1} << 53) + 1);
  kt.writer.set<double>(kt.topic, KindTopic::kI32, 1.5);
  kt.writer.set<uint64_t>(kt.topic, KindTopic::kI64, std::numeric_limits<uint64_t>::max());
  kt.writer.set<int64_t>(kt.topic, KindTopic::kU64, -1);
  kt.writer.set<int32_t>(kt.topic, KindTopic::kBool, 2);
  ASSERT_TRUE(kt.writer.finishRow(kt.topic).has_value());
  ASSERT_TRUE(kt.writer.beginRow(kt.topic, 1).has_value());
  kt.writer.set<double>(kt.topic, KindTopic::kF32, 1e300);
  kt.writer.set<uint64_t>(kt.topic, KindTopic::kF64, std::numeric_limits<uint64_t>::max());
  kt.writer.set<int64_t>(kt.topic, KindTopic::kI32, int64_t{1} << 40);
  kt.writer.set<double>(kt.topic, KindTopic::kI64, -5.0);
  kt.writer.set<double>(kt.topic, KindTopic::kU64, 3.0);
  kt.writer.set<double>(kt.topic, KindTopic::kBool, 1.0);
  ASSERT_TRUE(kt.writer.finishRow(kt.topic).has_value());
  ASSERT_TRUE(kt.writer.beginRow(kt.topic, 2).has_value());
  kt.writer.set<double>(kt.topic, KindTopic::kI32, -2.0);
  kt.writer.set<double>(kt.topic, KindTopic::kI64, std::nan(""));
  kt.writer.set<int32_t>(kt.topic, KindTopic::kU64, 7);
  kt.writer.set<int64_t>(kt.topic, KindTopic::kBool, 0);
  kt.writer.set<double>(kt.topic, KindTopic::kF32, std::numeric_limits<double>::infinity());
  ASSERT_TRUE(kt.writer.finishRow(kt.topic).has_value());
  kt.commit();

  const double inf = std::numeric_limits<double>::infinity();
  EXPECT_EQ(kt.read(KindTopic::kF32), (Values{static_cast<double>(0.1F), std::nullopt, inf}));
  EXPECT_EQ(kt.read(KindTopic::kF64), (Values{0x1p53, 0x1p64, std::nullopt}));
  EXPECT_EQ(kt.read(KindTopic::kI32), (Values{std::nullopt, std::nullopt, -2.0}));
  EXPECT_EQ(kt.read(KindTopic::kI64), (Values{std::nullopt, -5.0, std::nullopt}));
  EXPECT_EQ(kt.read(KindTopic::kU64), (Values{std::nullopt, 3.0, 7.0}));
  EXPECT_EQ(kt.read(KindTopic::kBool), (Values{std::nullopt, 1.0, 0.0}));
}

// A string has no numeric meaning for a numeric or bool column, nor a number for a string column: both are null.
TEST(RowWriterTypeCoercionTest, AStringInANumericColumnAndANumberInAStringColumnAreNull) {
  KindTopic kt;
  constexpr int kRows = 32;
  for (int i = 0; i < kRows; ++i) {
    ASSERT_TRUE(kt.writer.beginRow(kt.topic, i).has_value());
    for (std::size_t col = 0; col < KindTopic::kString; ++col) {
      kt.writer.set<std::string_view>(kt.topic, col, "1");
    }
    if (i % 2 == 0) {
      kt.writer.set<double>(kt.topic, KindTopic::kString, i);
    } else {
      kt.writer.set<bool>(kt.topic, KindTopic::kString, true);
    }
    ASSERT_TRUE(kt.writer.finishRow(kt.topic).has_value());
  }
  kt.commit();
  for (std::size_t col = 0; col < KindTopic::kTypes.size(); ++col) {
    EXPECT_EQ(kt.read(col), Values(kRows, std::nullopt)) << "column " << col;
  }
}

// appendColumns refuses a span whose kind is not the column's, before writing any row: converting whole spans is the
// caller's job, and the rows of the other columns must not land without it.
TEST(BulkWriterTypeCheckTest, AppendColumnsRefusesASpanOfAnotherKindAndWritesNothing) {
  KindTopic kt;
  const std::vector<Timestamp> times = {1, 2, 3};
  const std::vector<double> doubles = {1.0, 2.0, 3.0};
  const std::vector<int32_t> ints = {4, 5, 6};
  const std::vector<ColumnData> good = {ColumnData::float64(KindTopic::kF64, doubles)};
  ASSERT_TRUE(kt.writer.appendColumns(kt.topic, times, good).has_value());

  const std::vector<Timestamp> later = {4, 5, 6};
  const std::vector<ColumnData> mismatched = {
      ColumnData::float64(KindTopic::kF64, doubles), ColumnData::int32(KindTopic::kF32, ints)};
  EXPECT_FALSE(kt.writer.appendColumns(kt.topic, later, mismatched).has_value());
  const std::vector<ColumnData> wide_into_narrow = {ColumnData::float64(KindTopic::kI32, doubles)};
  EXPECT_FALSE(kt.writer.appendColumns(kt.topic, later, wide_into_narrow).has_value());
  const std::vector<ColumnData> number_into_string = {ColumnData::int32(KindTopic::kString, ints)};
  EXPECT_FALSE(kt.writer.appendColumns(kt.topic, later, number_into_string).has_value());
  kt.commit();

  EXPECT_EQ(kt.read(KindTopic::kF64), (Values{1.0, 2.0, 3.0}));
  EXPECT_EQ(kt.read(KindTopic::kF32), Values(3, std::nullopt));
  EXPECT_EQ(kt.read(KindTopic::kI32), Values(3, std::nullopt));
}

// A column index the topic does not have, or one given twice, would append past the builder's columns or leave a
// column with more rows than the batch.
TEST(BulkWriterTypeCheckTest, AppendColumnsRefusesAnUnknownOrRepeatedColumn) {
  KindTopic kt;
  const std::vector<Timestamp> times = {1, 2, 3};
  const std::vector<double> doubles = {1.0, 2.0, 3.0};
  const std::vector<ColumnData> repeated = {
      ColumnData::float64(KindTopic::kF64, doubles), ColumnData::float64(KindTopic::kF64, doubles)};
  EXPECT_FALSE(kt.writer.appendColumns(kt.topic, times, repeated).has_value());
  const std::vector<ColumnData> unknown = {ColumnData::float64(KindTopic::kTypes.size() + 100, doubles)};
  EXPECT_FALSE(kt.writer.appendColumns(kt.topic, times, unknown).has_value());
  const std::vector<ColumnData> good = {ColumnData::float64(KindTopic::kF64, doubles)};
  ASSERT_TRUE(kt.writer.appendColumns(kt.topic, times, good).has_value());
  kt.commit();
  EXPECT_EQ(kt.read(KindTopic::kF64), (Values{1.0, 2.0, 3.0}));
}

// A narrow integer column (stored widened) takes a value of its storage kind only when its own type holds it: the
// same exact-or-null rule as a value of another kind, so set<int64_t>(300) and set<int32_t>(300) agree on an int8.
TEST(RowWriterTypeCoercionTest, ANarrowIntegerColumnTakesOnlyValuesInItsRange) {
  KindTopic kt(
      {PrimitiveType::kInt8, PrimitiveType::kInt16, PrimitiveType::kUint8, PrimitiveType::kUint16,
       PrimitiveType::kUint32});
  const auto row = [&](Timestamp t, auto value) {
    ASSERT_TRUE(kt.writer.beginRow(kt.topic, t).has_value());
    for (std::size_t col = 0; col < kt.types.size(); ++col) {
      kt.writer.set(kt.topic, col, value);
    }
    ASSERT_TRUE(kt.writer.finishRow(kt.topic).has_value());
  };
  row(0, int64_t{100});
  row(1, int64_t{300});
  row(2, int64_t{-1});
  row(3, uint64_t{70000});
  row(4, uint64_t{1} << 33);
  row(5, int32_t{300});
  kt.commit();
  const std::optional<double> null;
  EXPECT_EQ(kt.read(0), (Values{100.0, null, -1.0, null, null, null}));       // int8
  EXPECT_EQ(kt.read(1), (Values{100.0, 300.0, -1.0, null, null, 300.0}));     // int16
  EXPECT_EQ(kt.read(2), (Values{100.0, null, null, null, null, null}));       // uint8
  EXPECT_EQ(kt.read(3), (Values{100.0, 300.0, null, null, null, 300.0}));     // uint16
  EXPECT_EQ(kt.read(4), (Values{100.0, 300.0, null, 70000.0, null, 300.0}));  // uint32
}

// A value for a column index the topic does not have is dropped; the row and its other columns land.
TEST(RowWriterTypeCoercionTest, AValueForAnUnknownColumnIsDropped) {
  KindTopic kt;
  constexpr std::size_t kUnknown = 1000;
  for (int i = 0; i < 8; ++i) {
    ASSERT_TRUE(kt.writer.beginRow(kt.topic, i).has_value());
    kt.writer.set<double>(kt.topic, kUnknown, 1.0);
    kt.writer.set<std::string_view>(kt.topic, kUnknown, "x");
    kt.writer.setNull(kt.topic, kUnknown);
    kt.writer.set<double>(kt.topic, KindTopic::kF64, i);
    ASSERT_TRUE(kt.writer.finishRow(kt.topic).has_value());
  }
  kt.commit();
  EXPECT_EQ(kt.read(KindTopic::kF64), (Values{0.0, 1.0, 2.0, 3.0, 4.0, 5.0, 6.0, 7.0}));
}

// A converted value and a converted null count in the chunk's stats as what was stored.
TEST(RowWriterTypeCoercionTest, StatsDescribeTheConvertedValues) {
  KindTopic kt;
  const std::vector<double> written = {1.5, 7.0, 3.0, -1e300};
  for (std::size_t i = 0; i < written.size(); ++i) {
    ASSERT_TRUE(kt.writer.beginRow(kt.topic, static_cast<Timestamp>(i)).has_value());
    kt.writer.set<double>(kt.topic, KindTopic::kI32, written[i]);
    kt.writer.set<double>(kt.topic, KindTopic::kF32, written[i]);
    ASSERT_TRUE(kt.writer.finishRow(kt.topic).has_value());
  }
  kt.commit();
  const auto& chunks = kt.engine.getTopicStorage(kt.topic)->sealedChunks();
  ASSERT_EQ(chunks.size(), 1U);
  const ColumnStats& ints = chunks[0].stats.column_stats[KindTopic::kI32];
  EXPECT_EQ(ints.null_count, 2U);
  EXPECT_EQ(ints.min_value, std::optional<double>(3.0));
  EXPECT_EQ(ints.max_value, std::optional<double>(7.0));
  const ColumnStats& floats = chunks[0].stats.column_stats[KindTopic::kF32];
  EXPECT_EQ(floats.null_count, 1U);
  EXPECT_EQ(floats.min_value, std::optional<double>(1.5));
  EXPECT_EQ(floats.max_value, std::optional<double>(7.0));
}

// The up-front checks cover every chunk a batch is split into: a refused batch longer than a chunk writes nothing.
TEST(BulkWriterTypeCheckTest, ARefusedBatchSplitAcrossChunksWritesNothing) {
  KindTopic kt({PrimitiveType::kFloat64, PrimitiveType::kFloat32}, /*max_chunk_rows=*/2);
  const std::vector<Timestamp> times = {1, 2, 3, 4, 5};
  const std::vector<double> doubles = {1.0, 2.0, 3.0, 4.0, 5.0};
  const std::vector<ColumnData> mismatched = {ColumnData::float64(0, doubles), ColumnData::float64(1, doubles)};
  EXPECT_FALSE(kt.writer.appendColumns(kt.topic, times, mismatched).has_value());
  kt.commit();
  EXPECT_TRUE(kt.read(0).empty());
}

// appendColumns while a row is begun would interleave the batch with the half-written row.
TEST(BulkWriterTypeCheckTest, AppendColumnsRefusesWhileARowIsInProgress) {
  KindTopic kt;
  ASSERT_TRUE(kt.writer.beginRow(kt.topic, 0).has_value());
  kt.writer.set<double>(kt.topic, KindTopic::kF64, 9.0);
  const std::vector<Timestamp> times = {1, 2};
  const std::vector<double> doubles = {1.0, 2.0};
  const std::vector<ColumnData> batch = {ColumnData::float64(KindTopic::kF64, doubles)};
  EXPECT_FALSE(kt.writer.appendColumns(kt.topic, times, batch).has_value());
  ASSERT_TRUE(kt.writer.finishRow(kt.topic).has_value());
  ASSERT_TRUE(kt.writer.appendColumns(kt.topic, times, batch).has_value());
  kt.commit();
  EXPECT_EQ(kt.read(KindTopic::kF64), (Values{9.0, 1.0, 2.0}));
}

// String offsets index the bytes the call is given: decreasing offsets, or an end past the bytes, are refused (they
// need not start at 0, as a sliced Arrow array's do not).
TEST(BulkWriterTypeCheckTest, AppendColumnsRefusesStringOffsetsOutsideTheirData) {
  KindTopic kt;
  const std::vector<Timestamp> times = {1, 2};
  const std::string bytes = "abcdef";
  const Span<const char> data(bytes.data(), bytes.size());
  const std::vector<uint32_t> past_end = {0, 3, 64};
  const std::vector<uint32_t> decreasing = {4, 2, 5};
  const std::vector<uint32_t> sliced = {2, 4, 6};
  const std::vector<ColumnData> past_end_batch = {ColumnData::string(KindTopic::kString, past_end, data)};
  EXPECT_FALSE(kt.writer.appendColumns(kt.topic, times, past_end_batch).has_value());
  const std::vector<ColumnData> decreasing_batch = {ColumnData::string(KindTopic::kString, decreasing, data)};
  EXPECT_FALSE(kt.writer.appendColumns(kt.topic, times, decreasing_batch).has_value());
  const std::vector<ColumnData> sliced_batch = {ColumnData::string(KindTopic::kString, sliced, data)};
  ASSERT_TRUE(kt.writer.appendColumns(kt.topic, times, sliced_batch).has_value());
  kt.commit();
  const auto& chunks = kt.engine.getTopicStorage(kt.topic)->sealedChunks();
  ASSERT_EQ(chunks.size(), 1U);
  ASSERT_EQ(chunks[0].timestamps.size(), 2U);
  EXPECT_EQ(chunks[0].readString(KindTopic::kString, 0), "cd");
  EXPECT_EQ(chunks[0].readString(KindTopic::kString, 1), "ef");
}

// A merge copies a source's narrow integer field into the union column, which takes the anchor's type: a value that
// type cannot hold is null, as a row write of it is.
TEST(RowWriterTypeCoercionTest, AMergeCopiesANarrowFieldIntoTheAnchorTypeExactlyOrNull) {
  DataEngine engine;
  const auto make = [&](std::string_view name, PrimitiveType type, Timestamp t, int64_t value) {
    const auto dataset =
        *engine.createDataset(DatasetDescriptor{.source_name = std::string(name), .time_domain_id = 0});
    DataWriter writer(engine);
    TopicDescriptor desc;
    desc.name = "t";
    const TopicId topic = *writer.registerTopic(dataset, desc);
    EXPECT_EQ(*writer.ensureColumn(topic, "x", type), 0U);
    EXPECT_TRUE(writer.beginRow(topic, t).has_value());
    writer.set<int64_t>(topic, 0, value);
    EXPECT_TRUE(writer.finishRow(topic).has_value());
    engine.commitChunks(writer.flushAll());
    return std::pair{dataset, topic};
  };
  const auto [anchor, anchor_topic] = make("a", PrimitiveType::kInt8, 1, 5);
  const auto [source, source_topic] = make("b", PrimitiveType::kInt16, 2, 300);
  const auto [source2, source2_topic] = make("c", PrimitiveType::kInt16, 3, -7);
  ASSERT_TRUE(
      engine
          .mergeDatasets(anchor, {DatasetMergeSource{.dataset_id = source}, DatasetMergeSource{.dataset_id = source2}})
          .has_value());
  Values stored;
  for (const auto& chunk : engine.getTopicStorage(anchor_topic)->sealedChunks()) {
    ASSERT_EQ(chunk.columns[0].descriptor->logical_type, PrimitiveType::kInt8);
    for (std::size_t row = 0; row < chunk.timestamps.size(); ++row) {
      stored.push_back(chunk.isNull(0, row) ? std::nullopt : std::optional(chunk.readNumericAsDouble(0, row)));
    }
  }
  EXPECT_EQ(stored, (Values{5.0, std::nullopt, -7.0}));
}

}  // namespace
}  // namespace PJ
