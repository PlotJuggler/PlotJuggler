// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The app's own MCP tools: each a thin call into an existing service or MainWindow action.

#include <QApplication>
#include <QByteArray>
#include <QDir>
#include <QDomDocument>
#include <QDomNodeList>
#include <QFile>
#include <QFileInfo>
#include <QLocale>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QTemporaryFile>
#include <QTimer>
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>

#include "DialogPresenter.h"
#include "FileLoader.h"
#include "LayoutXml.h"
#include "LoadInput.h"
#include "MainWindow.h"
#include "PluginPlotTabsController.h"
#include "PresetController.h"
#include "StreamingSourceManager.h"
#include "mcp/McpServer.h"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DataProcessorService.h"
#include "pj_runtime/EnginePool.h"
#include "pj_runtime/ExtensionCatalogService.h"
#include "pj_runtime/FeatureCatalogHost.h"
#include "pj_runtime/PlaybackEngine.h"
#include "pj_runtime/PluginRuntimeCatalog.h"
#include "pj_runtime/QtDiagnosticBridge.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/Time.h"
#include "pj_runtime/XmlCdata.h"
#include "pj_runtime/agent_tools/derived_recipes.hpp"
#include "pj_scripting/filter_catalogue.h"
#include "pj_widgets/MessageBox.h"
#ifdef PJ_TARGET_WASM
#include "mcp/McpBrowserLink.h"
#include "pj_runtime/BrowserFetch.h"
#include "pj_runtime/PresetCatalog.h"
#endif

using json = nlohmann::json;  // NOLINT(readability-identifier-naming)
using namespace Qt::StringLiterals;

namespace PJ {
namespace {

/// export_series refuses more rows than this instead of writing a file nobody can load.
constexpr std::size_t kMaxExportRows = 10'000'000;
/// The ends of time, in raw or display ns: an unbounded window.
constexpr int64_t kMinNs = std::numeric_limits<int64_t>::min();
constexpr int64_t kMaxNs = std::numeric_limits<int64_t>::max();

json ok(const json& payload) {
  return mcp::jsonResult(payload);
}

json fail(const std::string& message) {
  return mcp::textResult(message, true);
}

QString qs(const json& args, const char* key) {
  const auto it = args.find(key);
  return it != args.end() && it->is_string() ? QString::fromStdString(it->get<std::string>()) : QString();
}

json parseOrNull(const QString& config) {
  return config.isEmpty() ? json() : json::parse(config.toStdString(), nullptr, false);
}

/// A plugin configuration as an agent may read it: its secrets (an MQTT password, a bearer token) as mcp::kRedacted.
/// Every configuration a tool returns goes through here.
json configForAgent(const QString& config) {
  return mcp::redactSecrets(parseOrNull(config));
}

/// The `config` an agent passed, with each mcp::kRedacted filled from `saved` (the configuration the call would
/// otherwise use) by mcp::restoreSecrets, as JSON text; nullopt with `error` set when it refuses.
std::optional<QString> configFromAgent(const json& given, const QString& saved, std::string& error) {
  json config = given;
  if (const std::string why = mcp::restoreSecrets(config, parseOrNull(saved)); !why.empty()) {
    error = "config: " + why;
    return std::nullopt;
  }
  return QString::fromStdString(config.dump());
}

/// Why an agent may not write `path`, empty when it may: absolute, ending in `suffix` (any case, so a file of
/// another kind is never written over), not a folder, and no file replaced unless `overwrite`.
std::string outputPathError(const QString& path, const QString& suffix, bool overwrite) {
  const QFileInfo info(path);
  if (!info.isAbsolute()) {
    return "path must be absolute";
  }
  if (!path.endsWith(suffix, Qt::CaseInsensitive)) {
    return "path must end in " + suffix.toStdString();
  }
  if (info.isDir()) {
    return "path is a folder";
  }
  if (info.exists() && !overwrite) {
    return "a file is already at path: pass overwrite: true to replace it";
  }
  return {};
}

constexpr auto kLayoutBusy = "busy: another layout is loading; call again once it has finished";

/// The layout elements whose direct text is a JSON configuration an agent reads only through configForAgent: a file's
/// or a stream's <plugin>, a <materialize> descriptor, a pinned <toolbox>, a Custom Widget's <config>, a filter's
/// <processor> parameters and a derived series' <params>.
const std::array<QString, 6> kLayoutConfigTags = {u"plugin"_s, u"materialize"_s, u"toolbox"_s,
                                                  u"config"_s, u"processor"_s,   u"params"_s};

/// Why `doc`, which parsed, cannot be loaded for an agent; empty when it can: not a PJ4 layout, or a configuration
/// holding mcp::kRedacted where save_layout's text redacts a secret (mcp::holdsRedactedSecret), which would otherwise
/// be applied as the sentinel itself. Text that is not JSON is not checked: redaction never wrote it.
QString notALayout(const QDomDocument& doc, const QString& name) {
  const QDomElement root = doc.documentElement();
  if (root.tagName() != "root"_L1 || root.firstChildElement(u"tabbed_widget"_s).isNull()) {
    return u"'%1' is not a PJ4 layout: its root element must be <root>, holding a <tabbed_widget>"_s.arg(name);
  }
  for (const QString& tag : kLayoutConfigTags) {
    const QDomNodeList elements = doc.elementsByTagName(tag);
    for (int index = 0; index < elements.size(); ++index) {
      const json config = parseOrNull(directCdataText(elements.at(index).toElement()));
      if (!config.is_discarded() && mcp::holdsRedactedSecret(config)) {
#ifdef PJ_TARGET_WASM
        return u"'%1' holds secrets that save_layout's text redacted (%2): put the real values in place of %2"_s.arg(
            name, QString::fromLatin1(mcp::kRedacted));
#else
        return u"'%1' holds secrets that save_layout's text redacted (%2): save_layout {path} writes a file that "
               u"keeps them, for load_layout {path}; or put the real values in place of %2"_s.arg(
                   name, QString::fromLatin1(mcp::kRedacted));
#endif
      }
    }
  }
  return {};
}

/// `text` as a layout document: bytes honour their encoding declaration, a QString is already decoded. nullopt with
/// `error` when it does not parse or is no layout.
template <typename Text>
std::optional<QDomDocument> parseLayout(const Text& text, const QString& name, QString& error) {
  QDomDocument doc;
  if (const QDomDocument::ParseResult parsed = doc.setContent(text); !parsed) {
    error = layout_xml::parseFailureMessage(name, parsed);
    return std::nullopt;
  }
  error = notALayout(doc, name);
  return error.isEmpty() ? std::optional<QDomDocument>(doc) : std::nullopt;
}

/// Layout text as an agent may read it: every configuration in it (kLayoutConfigTags) through configForAgent. Only one
/// redaction changed is rewritten, so the rest keep their text byte for byte (a stream's is how a load finds it
/// running). One that is not JSON is left out whole.
QByteArray layoutForAgent(const QByteArray& bytes) {
  QDomDocument doc;
  if (!doc.setContent(bytes)) {
    return {};
  }
  for (const QString& tag : kLayoutConfigTags) {
    const QDomNodeList elements = doc.elementsByTagName(tag);
    for (int index = 0; index < elements.size(); ++index) {
      QDomElement element = elements.at(index).toElement();
      const QString config = directCdataText(element);
      if (config.trimmed().isEmpty()) {
        continue;
      }
      const json parsed = parseOrNull(config);
      const json redacted = mcp::redactSecrets(parsed);
      if (!parsed.is_discarded() && redacted == parsed) {
        continue;
      }
      for (QDomNode child = element.firstChild(); !child.isNull();) {
        const QDomNode next = child.nextSibling();
        if (child.isCDATASection() || child.isText()) {
          element.removeChild(child);
        }
        child = next;
      }
      if (!parsed.is_discarded()) {
        appendJsonAsCdata(doc, element, QString::fromStdString(redacted.dump()));
      }
    }
  }
  return doc.toByteArray(2);
}

/// A string array argument; nullopt when absent or not a non-empty array of strings.
std::optional<std::vector<std::string>> strings(const json& args, const char* key) {
  const auto it = args.find(key);
  if (it == args.end() || !it->is_array() || it->empty() ||
      !std::all_of(it->begin(), it->end(), [](const json& v) { return v.is_string(); })) {
    return std::nullopt;
  }
  return it->get<std::vector<std::string>>();
}

/// The transform id (and script class id) a series name maps to: letters and digits kept, every
/// other byte as `_xx` hex, so two names never share an id ("a/b" and "a_b" stay apart).
std::string transformId(const std::string& name) {
  std::string id;
  for (const char c : name) {
    const auto u = static_cast<unsigned char>(c);
    if (u < 128 && std::isalnum(u) != 0) {
      id += c;
    } else {
      std::array<char, 4> hex{};
      std::snprintf(hex.data(), hex.size(), "_%02x", u);
      id += hex.data();
    }
  }
  return id;
}

/// The title prefix of a dialog an agent opens for the user (ask_user).
QString agentDialogTitlePrefix() {
  return QCoreApplication::translate("PJ::McpServer", "An AI agent asked you to choose: ");
}

/// One resolved series (or its windowed slice).
struct Column {
  std::string path;       ///< the canonical path, dataset-qualified when several datasets are loaded
  DatasetId dataset = 0;  ///< 0 when the catalog names no source for it
  std::vector<int64_t> stamps;
  std::vector<double> values;
};

/// The raw-ns span [first, last] of a dataset's samples to read.
using RawWindow = std::function<std::pair<int64_t, int64_t>(DatasetId)>;

/// Resolves and reads `paths` the way read_series does (suffixes, "dataset:topic/field", the
/// near-miss candidates in the error); a path resolving to a series already read is skipped. With
/// `window`, only the samples inside it are kept, plus the one before it (its value holds at
/// the window's start), and a context with `read_window` decodes only those. A text series is refused, unless
/// `stamps_only` reads the timestamps alone (every `values` stays empty).
Expected<std::vector<Column>> readColumns(
    const agent_tools::ToolContext& context, const std::vector<std::string>& paths, const RawWindow& window = {},
    bool stamps_only = false) {
  const sdk::ToolboxHostView& host = context.host;
  auto catalog = host.catalogSnapshot();
  if (!catalog) {
    return unexpected("catalog unavailable: " + catalog.error());
  }
  const agent_tools::TopicDatasetMap topic_dataset = agent_tools::datasetByTopicIndex(*catalog);
  std::vector<Column> columns;
  for (const std::string& want : paths) {
    const agent_tools::SeriesLookup lookup = agent_tools::resolveSeriesPath(*catalog, want, topic_dataset);
    if (!lookup.resolved) {
      return unexpected(agent_tools::seriesLookupError(want, lookup));
    }
    if (std::any_of(columns.begin(), columns.end(), [&](const Column& c) { return c.path == lookup.resolved->path; })) {
      continue;
    }
    Column column{.path = lookup.resolved->path, .dataset = 0, .stamps = {}, .values = {}};
    if (const auto source = agent_tools::dataSourceHandleFor(*catalog, lookup.resolved->dataset)) {
      column.dataset = source->id;
    }
    const std::optional<std::pair<int64_t, int64_t>> bounds =
        window ? std::optional(window(column.dataset)) : std::nullopt;
    auto view = bounds && context.read_window
                    ? context.read_window(lookup.resolved->handle, bounds->first, bounds->second)
                    : host.readSeries(lookup.resolved->handle);
    if (!view) {
      return unexpected("read failed for '" + want + "': " + view.error());
    }
    if (view->type() == PrimitiveType::kString && !stamps_only) {
      return unexpected(agent_tools::textSeriesError(want));
    }
    const auto stamps = view->timestamps();
    std::size_t begin = 0;
    std::size_t end = stamps.size();
    if (bounds) {
      const auto [first, last] = *bounds;
      begin = static_cast<std::size_t>(std::lower_bound(stamps.begin(), stamps.end(), first) - stamps.begin());
      begin = begin > 0 ? begin - 1 : 0;
      end = static_cast<std::size_t>(std::upper_bound(stamps.begin(), stamps.end(), last) - stamps.begin());
      end = std::max(begin, end);
    }
    if (end - begin > kMaxExportRows) {
      return unexpected(
          "series '" + want + "' has more than " + std::to_string(kMaxExportRows) +
          " samples in the window: narrow t0/t1");
    }
    if (!stamps_only) {
      column.values = agent_tools::seriesValuesAsDoubles(*view, begin, end);
      if (column.values.size() != end - begin) {
        return unexpected("series '" + want + "' is not numeric");
      }
    }
    column.stamps.assign(
        stamps.begin() + static_cast<std::ptrdiff_t>(begin), stamps.begin() + static_cast<std::ptrdiff_t>(end));
    columns.push_back(std::move(column));
  }
  return columns;
}

/// The loader config the file at `path` was loaded with.
std::optional<SessionManager::LoadedSource> loadedConfig(const SessionManager& manager, const QString& path) {
  for (const SessionManager::LoadedSource& source : manager.loadedSources()) {
    if (!path.isEmpty() && FileLoader::sameSourceIdentity(source.path, path)) {
      return source;
    }
  }
  return std::nullopt;
}

/// A CSV header field: quoted, embedded quotes doubled.
std::string csvField(const std::string& text) {
  std::string out = "\"";
  for (const char c : text) {
    out += c == '"' ? std::string("\"\"") : std::string(1, c);
  }
  return out + '"';
}

/// The header of a .npy file (format 3.0: UTF-8 field names) holding `rows` records of float64 fields: "time", then
/// one per series, named by its path. numpy.load reads it as a structured array.
std::string npyHeader(const json& names, std::size_t rows) {
  const auto quoted = [](const std::string& text) {
    std::string out = "'";
    for (const char c : text) {
      if (c == '\\' || c == '\'') {
        out += '\\';
      }
      out += c;
    }
    return out + "'";
  };
  std::string dict = "{'descr': [('time', '<f8')";
  for (const json& name : names) {
    dict += ", (" + quoted(name.get<std::string>()) + ", '<f8')";
  }
  dict += "], 'fortran_order': False, 'shape': (" + std::to_string(rows) + ",), }";
  // Magic, version and length come first, and the data must start on a 64-byte boundary.
  constexpr std::size_t kPrefix = 6 + 2 + 4;
  dict.append((64 - (kPrefix + dict.size() + 1) % 64) % 64, ' ');
  dict += '\n';
  std::string out = "\x93NUMPY";
  out += {'\x03', '\x00'};
  for (int shift = 0; shift < 32; shift += 8) {
    out += static_cast<char>((dict.size() >> shift) & 0xFF);
  }
  return out + dict;
}

/// One export_series call: what the GUI thread staged for the worker, and what the worker did with it.
struct ExportRun {
  /// Each series' samples inside the window, stamped in raw ns, and the offset to its display time.
  std::vector<Column> columns;
  std::vector<int64_t> offsets_ns;
  bool npy = false;
  /// Rows on a uniform grid at this rate (Hz); 0 for every sample time of any series.
  double rate = 0.0;
  /// The window, in display ns.
  int64_t t0_ns = 0;
  int64_t t1_ns = 0;
  /// "" for a new temporary file.
  QString requested_path;
  /// A file at requested_path may be replaced; without it one that appears while the export runs is kept too.
  bool overwrite = false;

  /// Rows the file will hold (0 until the grid is built) and rows written so far; read from the GUI thread.
  std::atomic<std::size_t> rows{0};
  std::atomic<std::size_t> rows_done{0};
  /// Set by the worker before it returns, read by the GUI thread after it: the file is complete at
  /// `path` with `names` as columns, or `error` says why not ("" when it was stopped).
  bool written = false;
  QString path;
  json names = json::array();
  std::string error;
};

/// Builds the rows of `run` and writes its file, off the GUI thread. A stop (`stop`) or a failure
/// leaves nothing behind: a named destination is replaced only once complete, a temporary file is
/// removed.
void writeExport(ExportRun& run, const EnginePool::CancelToken& stop) {
  /// How many rows or samples pass between two looks at `stop`.
  constexpr std::size_t kStopCheckEvery = 1U << 16;
  // Times stay integer display nanoseconds (each column's stamps, shifted in place), so rows a few ns apart stay apart
  // and print exactly: as double seconds, an epoch-sized display time resolves only ~0.2 us.
  for (std::size_t c = 0; c < run.columns.size(); ++c) {
    for (int64_t& stamp : run.columns[c].stamps) {
      stamp = checkedTimelineDifference(stamp, run.offsets_ns[c]).value_or(stamp < 0 ? kMinNs : kMaxNs);
    }
    if (stop.cancelled()) {
      return;
    }
  }
  const double rate = run.rate;
  // Rows: a uniform grid at rate_hz, else every sample time of any series, inside [t0, t1].
  std::vector<int64_t> stamps_grid;
  int64_t lo = kMaxNs;
  std::size_t rows = 0;
  if (rate > 0) {
    int64_t hi = kMinNs;
    for (const Column& column : run.columns) {
      if (!column.stamps.empty()) {
        lo = std::min(lo, column.stamps.front());
        hi = std::max(hi, column.stamps.back());
      }
    }
    lo = std::max(lo, run.t0_ns);
    hi = std::min(hi, run.t1_ns);
    const double span = (static_cast<double>(hi) - static_cast<double>(lo)) * 1e-9 * rate;
    rows = hi >= lo
               ? (span < static_cast<double>(kMaxExportRows) ? static_cast<std::size_t>(span) + 1 : kMaxExportRows + 1)
               : 0;
  } else {
    // Each series is in time order, so a merge builds the grid, cheaper than sorting every stamp.
    std::vector<int64_t> merged;
    for (const Column& column : run.columns) {
      const auto first = std::lower_bound(column.stamps.begin(), column.stamps.end(), run.t0_ns);
      const auto last = std::upper_bound(first, column.stamps.end(), run.t1_ns);
      merged.clear();
      merged.reserve(stamps_grid.size() + static_cast<std::size_t>(last - first));
      std::set_union(stamps_grid.begin(), stamps_grid.end(), first, last, std::back_inserter(merged));
      merged.erase(std::unique(merged.begin(), merged.end()), merged.end());
      stamps_grid.swap(merged);
      if (stamps_grid.size() > kMaxExportRows) {
        break;  // the grid only grows: refused below, without merging the rest
      }
      if (stop.cancelled()) {
        return;
      }
    }
    rows = stamps_grid.size();
  }
  if (rows > kMaxExportRows) {
    run.error = "the export would have more than " + std::to_string(kMaxExportRows) +
                " rows: narrow t0/t1, lower rate_hz, or export fewer series";
    return;
  }
  run.rows = rows;
  // The default file is created new, owner-only and randomly named, so no one can plant it first; it goes
  // away again unless the export completes. A named one is written beside its destination and replaces it
  // only once complete, so a stopped export never truncates a file that was there.
  QTemporaryFile temporary(
      QDir::temp().filePath(run.npy ? u"plotjuggler_export_XXXXXX.npy"_s : u"plotjuggler_export_XXXXXX.csv"_s));
  QSaveFile named(run.requested_path);
  QFileDevice* file = nullptr;
  if (run.requested_path.isEmpty()) {
    file = temporary.open() ? &temporary : nullptr;
  } else {
    // An agent often names a folder that does not exist yet.
    QDir().mkpath(QFileInfo(run.requested_path).absolutePath());
    file = named.open(QIODevice::WriteOnly) ? &named : nullptr;
  }
  if (file == nullptr) {
    run.error = "cannot create " + (run.requested_path.isEmpty() ? QDir::tempPath() : run.requested_path).toStdString();
    return;
  }
  bool intact = true;  // no write has failed so far
  for (const Column& column : run.columns) {
    run.names.push_back(column.path);
  }
  std::string out = run.npy ? npyHeader(run.names, rows) : "time";
  for (const Column& column : run.columns) {
    out += run.npy ? std::string() : ',' + csvField(column.path);
  }
  out += run.npy ? "" : "\n";
  const auto flush = [&] {
    intact = intact && file->write(out.data(), static_cast<qint64>(out.size())) == static_cast<qint64>(out.size());
    out.clear();
  };
  // Each value as the shortest text that reads back to the same double, in the C locale whatever the process's (a
  // decimal comma would split a column). std::to_chars where available, as it is faster; Apple's libc++ has its
  // floating-point overloads only from macOS 13.3, above Qt's 13.0 floor, and does not advertise them.
  std::array<char, 32> digits{};
  const auto append_value = [&](double value) {
    if (std::isnan(value)) {
      out += "nan";  // one spelling: to_chars writes a computed NaN as "-nan", or "-nan(ind)" with MSVC
      return;
    }
#if defined(__cpp_lib_to_chars)
    out.append(digits.data(), std::to_chars(digits.data(), digits.data() + digits.size(), value).ptr);
#else
    const QByteArray text = QByteArray::number(value, 'g', QLocale::FloatingPointShortest);
    out.append(text.constData(), static_cast<std::size_t>(text.size()));
#endif
  };
  // The time column: exact display seconds, to the nanosecond.
  const auto append_time = [&out, &digits](int64_t ns) {
    const uint64_t magnitude = ns < 0 ? 0 - static_cast<uint64_t>(ns) : static_cast<uint64_t>(ns);
    if (ns < 0) {
      out += '-';
    }
    out.append(
        digits.data(), std::to_chars(digits.data(), digits.data() + digits.size(), magnitude / 1'000'000'000).ptr);
    std::array<char, 10> fraction{'.', '0', '0', '0', '0', '0', '0', '0', '0', '0'};
    for (uint64_t rest = magnitude % 1'000'000'000, i = 9; rest > 0; rest /= 10, --i) {
      fraction[i] = static_cast<char>('0' + rest % 10);
    }
    out.append(fraction.data(), fraction.size());
  };
  static_assert(std::endian::native == std::endian::little, "npy records are written as little-endian <f8");
  const auto append_raw = [&out](double value) { out.append(reinterpret_cast<const char*>(&value), sizeof value); };
  // Sample-and-hold: each row holds every series' last value at or before its time (empty, or NaN in a .npy, before
  // the first).
  // Locals for the row loop: through `run` they would be re-read after every write into `out`.
  const bool npy = run.npy;
  const std::vector<Column>& columns = run.columns;
  std::vector<std::size_t> cursor(columns.size(), 0);
  for (std::size_t row = 0; row < rows && intact; ++row) {
    if (row % kStopCheckEvery == 0) {
      run.rows_done = row;
      if (stop.cancelled()) {
        return;
      }
    }
    const int64_t t = rate > 0 ? lo + std::llround(static_cast<double>(row) * 1e9 / rate) : stamps_grid[row];
    if (npy) {
      // Whole seconds and the rest apart, so the sum rounds once, to the double nearest the exact time.
      append_raw(static_cast<double>(t / 1'000'000'000) + static_cast<double>(t % 1'000'000'000) * 1e-9);
    } else {
      append_time(t);
    }
    for (std::size_t c = 0; c < columns.size(); ++c) {
      const Column& column = columns[c];
      while (cursor[c] < column.stamps.size() && column.stamps[cursor[c]] <= t) {
        ++cursor[c];
      }
      const bool held = cursor[c] > 0;
      if (npy) {
        append_raw(held ? column.values[cursor[c] - 1] : std::numeric_limits<double>::quiet_NaN());
        continue;
      }
      out += ',';
      if (held) {
        append_value(column.values[cursor[c] - 1]);
      }
    }
    if (!npy) {
      out += '\n';
    }
    if (out.size() > (1U << 22)) {
      flush();
    }
  }
  flush();
  intact = intact && file->flush() && file->error() == QFileDevice::NoError;
  if (!intact) {
    run.error = "writing " + file->fileName().toStdString() + " failed: " + file->errorString().toStdString();
    return;
  }
  if (stop.cancelled()) {
    return;  // a stop that came before the file is in place: it never appears
  }
  if (run.requested_path.isEmpty()) {
    temporary.setAutoRemove(false);
    temporary.close();
    run.path = temporary.fileName();
  } else if (!run.overwrite && QFileInfo::exists(run.requested_path)) {
    run.error = "a file appeared at path while exporting: pass overwrite: true to replace it";
    return;  // the QSaveFile discards what it wrote
  } else if (named.commit()) {
    run.path = run.requested_path;
  } else {
    run.error = "writing " + run.requested_path.toStdString() + " failed: " + named.errorString().toStdString();
    return;
  }
  run.rows_done = rows;
  run.written = true;
}

}  // namespace

const std::unordered_map<std::string, McpServer::AppTool>& McpServer::appTools() {
  static const std::unordered_map<std::string, AppTool> tools = {
      {"get_status", &McpServer::getStatus},
#ifndef PJ_TARGET_WASM  // no feature catalog in the browser
      {"about", &McpServer::about},
#endif
      {"open_file", &McpServer::openFile},
      {"reload_file", &McpServer::reloadFile},
      {"unload_file", &McpServer::unloadFile},
      {"start_stream", &McpServer::startStream},
      {"stop_stream", &McpServer::stopStream},
#ifndef PJ_TARGET_WASM  // the file would land in the page's memory, out of the agent's reach
      {"export_series", &McpServer::exportSeries},
#endif
      {"add_script_series", &McpServer::addScriptSeries},
      {"add_filter", &McpServer::addFilter},
      {"remove_script_series", &McpServer::removeScriptSeries},
      {"screenshot", &McpServer::screenshot},
      {"save_layout", &McpServer::saveLayout},
      {"load_layout", &McpServer::loadLayout},
      {"widget_state", &McpServer::widgetState},
      {"set_widget_state", &McpServer::setWidgetState},
  };
  return tools;
}

json McpServer::toolList(mcp::ToolSet set) const {
  json tools = mcp::toolList(set);
  std::vector<std::string> filters;
  for (const auto& [id, name] : window_.appSession().sessionManager().dataProcessorService().availableFilters()) {
    filters.push_back(id);
  }
  for (json& tool : tools) {
    if (tool.value("name", "") == "add_filter" && !filters.empty()) {
      tool["inputSchema"]["properties"]["filter"]["enum"] = filters;
    }
  }
  return tools;
}

void McpServer::awaitLoad(
    quint64 ticket, quint64 job, Reply reply, std::function<json(quint32)> on_loaded, bool reload) {
  FileLoader& loader = window_.fileLoader();
  auto* receiver = new QObject(this);
  connect(
      &loader, &FileLoader::loadFinished, receiver,
      [receiver, ticket, reply, on_loaded, reload](
          quint64 settled, LoadOutcome outcome, const QString& path, DatasetId id, const QVector<DatasetId>&,
          const QString& reason) {
        if (settled != ticket) {
          return;
        }
        receiver->deleteLater();
        if (outcome == LoadOutcome::kCancelled && id != 0) {
          reply(fail("the load was stopped; the rows loaded so far stay as dataset " + std::to_string(id)));
        } else if (outcome == LoadOutcome::kCancelled && reload) {
          reply(fail("the reload was cancelled; the dataset keeps the data it had"));
        } else if (outcome == LoadOutcome::kCancelled) {
          reply(fail("the load was cancelled (job_kill, or the user closed the dialog or stopped the import)"));
        } else if (outcome != LoadOutcome::kLoaded) {
          reply(fail("load failed: " + (reason.isEmpty() ? path : reason).toStdString()));
        } else {
          reply(on_loaded(id));
        }
      });
  Job* running = liveJob(job);
  if (running == nullptr) {
    return;  // killed while the loader ran its prologue: still_allowed stops the load
  }
  // The producer's own units (rows, bytes, messages...); a total of 0 means it does not know.
  auto progress = std::make_shared<json>();
  connect(
      &loader, &FileLoader::loadProgress, receiver,
      [ticket, progress](quint64 at, std::uint64_t current, std::uint64_t total) {
        if (at == ticket) {
          *progress = {{"done", current}, {"total", total}};
        }
      });
  running->progress = [&loader, ticket, progress] {
    return progress->is_null() ? json{{"queued", loader.currentLoadTicket() != ticket}} : *progress;
  };
  running->kill = [&loader, ticket, reload](bool keep_partial) { loader.cancelLoad(ticket, keep_partial && !reload); };
}

void McpServer::getStatus(const json&, const Caller& caller, Reply reply) {
  AppSession& session = window_.appSession();
  SessionManager& manager = session.sessionManager();
  StreamingSourceManager& streams = window_.streamingSources();
  json datasets = json::array();
  for (const auto& [id, dataset_name] : session.catalogModel().datasets()) {
    const QString path = manager.datasetSourcePath(id);
    json entry = {{"id", id}, {"name", dataset_name.toStdString()}, {"path", path.toStdString()}};
    if (const auto range = manager.datasetDisplayRange(id)) {
      entry["time_range"] = {range->min.value, range->max.value};  // datasets may not share one clock
    }
    if (const auto source = loadedConfig(manager, path)) {
      entry["loader"] = source->plugin_id.toStdString();
      entry["config"] = configForAgent(source->plugin_config_json);
    }
    if (const QString stream_id = streams.layoutSourceId(id); !stream_id.isEmpty()) {
      for (const auto& live : streams.layoutSources()) {
        if (live.id == stream_id) {
          entry["stream"] = live.plugin_id.toStdString();
          entry["config"] = configForAgent(live.plugin_config_json);
        }
      }
    }
    datasets.push_back(std::move(entry));
  }
  json stream_sources = json::array();
  for (const LoadedDataSource* source : session.extensionCatalog().streamSources()) {
    stream_sources.push_back(source->name);
  }
  json tab_ids = json::array();
  if (auto ids = window_.pluginPlotTabs().listTabIds(caller.owner); ids.has_value()) {
    tab_ids = *ids;
  }
  const QWidget* modal = QApplication::activeModalWidget();
  PlaybackEngine& playback = session.playbackEngine();
  reply(
      ok({{"datasets", datasets},
          {"stream_sources", stream_sources},
          {"time_range", {playback.rangeMin().value, playback.rangeMax().value}},
          {"current_time", playback.currentTime().value},
          {"playing", playback.isPlaying()},
          {"agent", caller.owner.toStdString()},
          {"agent_tabs", tab_ids},
          {"focused", QApplication::activeWindow() != nullptr},
          {"derived_settled", manager.derivedSettled()},
          {"rendering", renderingStatus()},
          {"user_dialog", modal != nullptr ? json(shownTitle(*modal)) : json()}}));
}

void McpServer::about(const json& args, const Caller&, Reply reply) {
#ifdef PJ_TARGET_WASM
  reply(fail("no feature catalog"));
#else
  FeatureCatalogHost* features = window_.featureCatalog();
  if (features == nullptr) {
    reply(fail("no feature catalog"));
    return;
  }
  json document = json::parse(features->document(), nullptr, false);
  const std::string query = QString::fromStdString(args.value("query", "")).toLower().toStdString();
  if (!query.empty() && document.is_object()) {
    // Every array in the document is a list of catalog entries or plugin rows: keep those whose text (a string
    // value, at any depth; not a field name) mentions it.
    const std::function<bool(const json&)> mentions = [&query, &mentions](const json& value) {
      if (value.is_string()) {
        return QString::fromStdString(value.get<std::string>()).toLower().toStdString().find(query) !=
               std::string::npos;
      }
      return (value.is_object() || value.is_array()) && std::any_of(value.begin(), value.end(), mentions);
    };
    for (auto& [key, value] : document.items()) {
      if (value.is_array()) {
        json kept = json::array();
        std::copy_if(value.begin(), value.end(), std::back_inserter(kept), mentions);
        value = std::move(kept);
      }
    }
  }
  reply(ok(document));
#endif
}

void McpServer::openFile(const json& args, const Caller& caller, Reply reply) {
  LoadHints hints;
  // The load may wait in the queue, then for the user; meanwhile the agent may lose access or kill it.
  hints.still_allowed = stillAuthorized(caller);
  const bool ask_user = args.value("ask_user", false);
  hints.dialog_policy = ask_user ? DialogPolicy::kInteractive : DialogPolicy::kNever;
  if (ask_user) {
    hints.dialog_title_prefix = agentDialogTitlePrefix();
    hints.on_dialog = dialogWatch(caller.job);
  } else if (const auto config = args.find("config"); config != args.end() && config->is_object()) {
    // A secret read back as kRedacted keeps the value this file was loaded with.
    const SessionManager& manager = window_.appSession().sessionManager();
    const std::optional<SessionManager::LoadedSource> saved =
        loadedConfig(manager, QFileInfo(qs(args, "path")).absoluteFilePath());
    std::string error;
    const std::optional<QString> filled =
        configFromAgent(*config, saved ? saved->plugin_config_json : QString(), error);
    if (!filled) {
      reply(fail(error));
      return;
    }
    hints.preset_config_json = *filled;
  }
#ifdef PJ_TARGET_WASM
  // The page cannot read the agent's disk: the relay serves the file the agent named and passes its
  // url (and the file's name) instead of the path. The download streams into a staged MEMFS file.
  const QUrl url(qs(args, "url"));
  if (!McpBrowserLink::acceptableRelay(url)) {
    reply(fail("in the browser, open_file needs the PlotJuggler relay (pj_mcp_relay.py) to serve the file"));
    return;
  }
  fetchAndLoad(
      url, args.contains("name") ? qs(args, "name") : url.fileName(), std::move(hints), caller, std::move(reply),
      /*reload=*/false);
#else
  const QFileInfo info(qs(args, "path"));
  if (!info.isAbsolute() || !info.isFile()) {
    reply(fail("path must be an absolute path to an existing file"));
    return;
  }
  startLoad(LoadInput::fromNativePath(info.absoluteFilePath()), std::move(hints), caller.job, std::move(reply));
#endif
}

#ifdef PJ_TARGET_WASM
void McpServer::fetchAndLoad(
    const QUrl& url, const QString& name, LoadHints hints, const Caller& caller, Reply reply, bool reload) {
  BrowserFileStore::StageResult staged = agent_files_.reserve(name);
  if (!staged.input.has_value()) {
    reply(fail("cannot stage " + name.toStdString() + ": " + staged.error.toStdString()));
    return;
  }
  const QString staged_path = staged.input->backing_path;
  const quint32 fetch = browserFetchToFile(
      url, staged_path, kMaxPresetDataBytes, std::chrono::seconds(60),
      [self = QPointer<McpServer>(this), caller, hints = std::move(hints), reply, url, name, reload,
       input = std::move(*staged.input)](BrowserFetchResult file) mutable {
        // Dropping `input` (every early return) releases its lease, which removes the partial file.
        if (self == nullptr || !self->authorized(caller)) {
          return;
        }
        if (!file.error.isEmpty()) {
          reply(fail("cannot download the file from the relay: " + file.error.toStdString()));
          return;
        }
        input.content_sha256 = std::move(file.sha256);
        self->startLoad(
            std::move(input), std::move(hints), caller.job, std::move(reply), reload, [self, url, name](DatasetId id) {
              if (self != nullptr) {
                self->relay_files_[id] = RelayFile{
                    .url = url,
                    .name = name,
                    .identity = self->window_.appSession().sessionManager().datasetSourcePath(id)};
              }
            });
      });
  // Until the load is queued, a kill stops the download, whose `done` then never runs.
  if (Job* job = liveJob(caller.job)) {
    job->kill = [this, fetch, id = caller.job](bool) {
      cancelBrowserFetch(fetch);
      finishJob(id, fail("killed while downloading the file from the relay"));
    };
  }
}
#endif

void McpServer::startLoad(
    LoadInput input, LoadHints hints, quint64 job, Reply reply, bool reload, std::function<void(quint32)> loaded) {
  const LoadRequestId ticket = window_.fileLoader().loadFileTicketed(std::move(input), nullptr, hints);
  if (ticket == 0) {
    reply(fail("load rejected (no plugin for this file type?)"));
    return;
  }
  awaitLoad(
      ticket, job, reply,
      [this, reload, loaded = std::move(loaded)](DatasetId id) {
        if (loaded) {
          loaded(id);
        }
        if (reload) {
          return ok({{"reloaded", true}, {"dataset_id", id}});
        }
        // What was actually loaded (the user's dialog choices included), so the agent need not guess.
        const SessionManager& manager = window_.appSession().sessionManager();
        json result = {{"loaded", true}, {"dataset_id", id}};
        if (const auto source = loadedConfig(manager, manager.datasetSourcePath(id))) {
          result["config"] = configForAgent(source->plugin_config_json);
        }
        return ok(result);
      },
      reload);
}

void McpServer::reloadFile(const json& args, const Caller& caller, Reply reply) {
  const DatasetId id = resolveDataset(args.value("dataset", json()));
#ifdef PJ_TARGET_WASM
  // A browser dataset has no path to read again: only a file the relay served can be fetched anew,
  // and it replaces the dataset in place as a desktop reload does.
  const SessionManager& manager = window_.appSession().sessionManager();
  auto served = relay_files_.find(id);
  if (served != relay_files_.end() && served->second.identity != manager.datasetSourcePath(id)) {
    relay_files_.erase(served);  // the user replaced it with a file of their own since
    served = relay_files_.end();
  }
  if (id == 0 || served == relay_files_.end()) {
    reply(fail(
        id == 0 ? "no dataset matches (see get_status)"
                : "in the browser only a file loaded with open_file can be reloaded: the page cannot read the "
                  "user's disk again"));
    return;
  }
  LoadHints hints;
  hints.still_allowed = stillAuthorized(caller);
  hints.dialog_policy = DialogPolicy::kNever;  // which also points the saved settings at the new download
  hints.replace_dataset_id = id;
  hints.require_replacement = true;
  if (const auto source = loadedConfig(manager, manager.datasetSourcePath(id))) {
    hints.expected_plugin_id = source->plugin_id;
    hints.preset_config_json = source->plugin_config_json;
  }
  const RelayFile file = served->second;
  fetchAndLoad(file.url, file.name, std::move(hints), caller, std::move(reply), /*reload=*/true);
#else
  const LoadRequestId ticket = id == 0 ? 0 : window_.reloadDataset(id, DialogPolicy::kNever, stillAuthorized(caller));
  if (ticket == 0) {
    reply(fail("no file-backed dataset matches (see get_status)"));
    return;
  }
  awaitLoad(
      ticket, caller.job, reply, [](DatasetId reloaded) { return ok({{"reloaded", true}, {"dataset_id", reloaded}}); },
      /*reload=*/true);
#endif
}

void McpServer::unloadFile(const json& args, const Caller& caller, Reply reply) {
  const DatasetId id = resolveDataset(args.value("dataset", json()));
  if (id == 0) {
    reply(fail("no such dataset (see get_status)"));
    return;
  }
  // The reply waits for the user when derived series depend on the dataset: one outcome either way.
  window_.confirmAndRemoveDependentTransforms(
      window_.appSession().sessionManager().datasetTopicIds(id),
      [this, id, reply] {
        window_.removeDatasets({id});
        reply(ok({{"unloaded", id}}));
      },
      stillAuthorized(caller),
      [reply] { reply(fail("not unloaded: the derived series that depend on this dataset were kept")); },
      dialogWatch(caller.job));
}

void McpServer::startStream(const json& args, const Caller& caller, Reply reply) {
  const QString source = qs(args, "source");
  const auto& sources = window_.appSession().extensionCatalog().streamSources();
  if (std::none_of(sources.begin(), sources.end(), [&source](const LoadedDataSource* s) {
        return QString::fromStdString(s->name) == source;
      })) {
    reply(fail("unknown stream source '" + source.toStdString() + "' (get_status lists stream_sources)"));
    return;
  }
  // Once the stream runs the call is answered, and its job lives as long as the stream does.
  const auto started = [this, job = caller.job](DatasetId id, json answer) {
    answer["dataset_id"] = id;
    answer["job_id"] = job;
    answer["note"] =
        "topics appear as the source advertises them: list_topics. job_kill with this job_id (or "
        "stop_stream) stops the stream; job_wait returns when it ends";
    followStream(job, id);
    answerCall(job, ok(answer));
  };
  if (args.value("ask_user", false)) {
    // The source's dialog is modal: open it once this request has returned, and only if no other
    // dialog (another agent's request queued alongside, or the user's own) came up meanwhile and
    // the caller may still act.
    QTimer::singleShot(
        0, this, [this, source, reply, started, allowed = stillAuthorized(caller), watch = dialogWatch(caller.job)] {
          if (!allowed()) {
            return;
          }
          if (const QWidget* modal = QApplication::activeModalWidget()) {
            reply(userDialogOpen(*modal));
            return;
          }
          // The start settles when the user answers the dialog, which may be after this server is gone.
          window_.streamingSources().startSession(
              source, agentDialogTitlePrefix(), allowed, watch,
              [self = QPointer<McpServer>(this), reply, started](DatasetId id, const QString& failure) {
                if (self == nullptr) {
                  return;
                }
                if (id != 0) {
                  started(id, json::object());
                } else {
                  reply(fail(failure.isEmpty() ? "the stream dialog was cancelled" : failure.toStdString()));
                }
              });
        });
    return;
  }
  // No dialog: the agent's config, else what the user last confirmed in this source's dialog, which also fills each
  // secret the agent passed back as kRedacted.
  const auto given = args.find("config");
  const QString confirmed = QSettings().value(u"PluginConfig/"_s + source).toString();
  QString config = confirmed;
  if (given != args.end() && given->is_object()) {
    std::string error;
    const std::optional<QString> filled = configFromAgent(*given, confirmed, error);
    if (!filled) {
      reply(fail(error));
      return;
    }
    config = *filled;
  }
  layout_xml::StreamingSourceRef ref;
  ref.id = u"stream"_s;
  ref.plugin_id = source;
  ref.plugin_config_json = config;
  QString error;
  const DatasetId id = window_.streamingSources().startFromLayout(ref, config, error);
  if (id == 0) {
    reply(fail(error.toStdString()));
    return;
  }
  started(id, {{"config", configForAgent(config)}});
}

void McpServer::followStream(quint64 job, DatasetId id) {
  StreamingSourceManager& streams = window_.streamingSources();
  Job* running = liveJob(job);
  if (running == nullptr) {
    // Stopped while the stream was starting: nothing would ever stop it.
    streams.requestStopDataset(id, u"its job was stopped"_s);
    return;
  }
  if (streams.layoutSourceId(id).isEmpty()) {
    // Already over (something stopped it as it started): its streamStopped will not come again.
    finishJob(job, ok({{"stopped", id}, {"note", "the stream ended; its data stays loaded"}}));
    return;
  }
  running->progress = [id] { return json{{"dataset_id", id}}; };
  // What a kill leaves behind tells the stream's end from an end of its own.
  const auto killed = std::make_shared<bool>(false);
  running->kill = [&streams, id, killed](bool) {
    *killed = true;
    streams.requestStopDataset(id, u"stopped by the agent"_s);  // not waited for: streamStopped ends the job
  };
  auto* receiver = new QObject(this);
  connect(
      &streams, &StreamingSourceManager::streamStopped, receiver,
      [this, receiver, job, id, killed](DatasetId stopped, const QString& failure) {
        if (stopped != id) {
          return;
        }
        receiver->deleteLater();
        if (!failure.isEmpty()) {
          finishJob(job, fail("the stream failed: " + failure.toStdString()));
        } else if (*killed) {
          finishJob(job, fail("the stream was stopped; its published data stays loaded"));
        } else {
          finishJob(job, ok({{"stopped", id}, {"note", "the stream ended; its data stays loaded"}}));
        }
      });
}

void McpServer::stopStream(const json& args, const Caller&, Reply reply) {
  const DatasetId id = resolveDataset(args.value("dataset", json()));
  if (id == 0 || !window_.streamingSources().stopDatasetAndWait(id, u"stopped by the agent"_s)) {
    reply(fail("no live stream matches (get_status marks live ones with stream)"));
    return;
  }
  reply(
      ok({{"stopped", id},
          {"note",
           "its published data stays loaded (rows held back by a pause are dropped); "
           "unload_file removes it"}}));
}

void McpServer::exportSeries(const json& args, const Caller& caller, Reply reply) {
  const auto paths = strings(args, "paths");
  if (!paths) {
    reply(fail("paths: a list of series paths"));
    return;
  }
  const std::string format = args.value("format", "csv");
  if (format != "csv" && format != "npy") {
    reply(fail("format: csv or npy"));
    return;
  }
  auto run = std::make_shared<ExportRun>();
  run->npy = format == "npy";
  run->requested_path = qs(args, "path");
  run->overwrite = args.value("overwrite", false);
  if (!run->requested_path.isEmpty()) {
    // The extension names the format.
    if (const std::string refused =
            outputPathError(run->requested_path, u"."_s + QString::fromStdString(format), run->overwrite);
        !refused.empty()) {
      reply(fail(refused));
      return;
    }
  }
  const double t0 = args.value("t0", -std::numeric_limits<double>::infinity());
  const double t1 = args.value("t1", std::numeric_limits<double>::infinity());
  run->rate = args.value("rate_hz", 0.0);
  std::optional<agent_tools::ToolContext> context = agentContext(caller.owner);
  if (!context) {
    reply(fail(mcp::kNoServicesError));
    return;
  }
  SessionManager& manager = window_.appSession().sessionManager();
  // Display seconds, as playback and read_series windows take them: one offset per dataset.
  const auto offsetOf = [&manager](DatasetId dataset) {
    return manager.displayTimeForSource(dataset, 0).has_value() ? manager.displayOffset(dataset) : DisplayOffset{};
  };
  // Saturates instead of overflowing: a far-off bound plus an epoch offset can exceed int64 ns.
  const auto toRaw = [](double seconds, DisplayOffset offset, int64_t unbounded) {
    if (!std::isfinite(seconds)) {
      return unbounded;
    }
    const double raw_ns = seconds * 1e9 + static_cast<double>(offset.value.count());
    if (raw_ns >= 9.2e18) {
      return kMaxNs;
    }
    if (raw_ns <= -9.2e18) {
      return kMinNs;
    }
    return displaySecondsToRaw(DisplaySeconds(seconds), offset);
  };
  // Staged here, on the GUI thread, which the datastore's readers belong to; the worker then
  // touches only this copy.
  auto columns = readColumns(*context, *paths, [&](DatasetId dataset) {
    const DisplayOffset offset = offsetOf(dataset);
    return std::pair{toRaw(t0, offset, kMinNs), toRaw(t1, offset, kMaxNs)};
  });
  if (!columns) {
    reply(fail(columns.error()));
    return;
  }
  run->columns = std::move(*columns);
  for (const Column& column : run->columns) {
    run->offsets_ns.push_back(offsetOf(column.dataset).value.count());
  }
  run->t0_ns = toRaw(t0, DisplayOffset{}, kMinNs);
  run->t1_ns = toRaw(t1, DisplayOffset{}, kMaxNs);

  const EnginePool::CancelToken token = manager.enginePool().submit(
      {.compute = [run](const EnginePool::CancelToken& stop) { writeExport(*run, stop); },
       .publish =
           [self = QPointer<McpServer>(this), run, reply](const EnginePool::Outcome& outcome) {
             if (self == nullptr) {
               return;
             }
             // What was written decides, not what was asked: a stop that came after the file was complete changes
             // nothing.
             if (run->written) {
               reply(ok(
                   {{"path", run->path.toStdString()},
                    {"rows", run->rows.load()},
                    {"columns", run->names},
                    {"format", run->npy ? "npy" : "csv"},
                    {"note",
                     run->npy ? "numpy.load(path) is a structured array: d['time'] in display seconds (as playback), "
                                "d[<column>] for each series, sample-and-hold, NaN before a series starts; "
                                "pandas.DataFrame(d) makes a table"
                              : "time in display seconds (as playback); values sample-and-hold, empty before a series "
                                "starts"}}));
             } else if (outcome.status == EnginePool::Outcome::Status::kFailed) {
               reply(fail("the export failed: " + outcome.error));
             } else if (outcome.status == EnginePool::Outcome::Status::kCancelled) {
               reply(fail("the export was stopped; nothing was written"));
             } else {
               reply(fail(run->error));
             }
           }});
  if (Job* job = liveJob(caller.job)) {
    job->kill = [token](bool) { token.cancel(); };
    job->progress = [run] { return json{{"done", run->rows_done.load()}, {"total", run->rows.load()}}; };
  }
}

void McpServer::addScriptSeries(const json& args, const Caller& caller, Reply reply) {
  // A plugin-style transform owned by the agent: listed under Custom Topics, saved in layouts with
  // its script, and outside undo/redo like the agent's tabs.
  const std::string series = args.value("name", "");
  const std::string given_script = args.value("script", "");
  const auto inputs = strings(args, "inputs");
  if (series.empty() || given_script.empty() || !inputs) {
    reply(fail("name, script and inputs (a list of series paths) are required"));
    return;
  }
  std::optional<agent_tools::ToolContext> context = agentContext(caller.owner);
  if (!context) {
    reply(fail(mcp::kNoServicesError));
    return;
  }
  auto columns = readColumns(*context, *inputs, {}, /*stamps_only=*/true);
  if (!columns) {
    reply(fail(columns.error()));
    return;
  }
  std::vector<int64_t> shared = columns->front().stamps;
  for (const Column& column : *columns) {
    std::vector<int64_t> next;
    std::set_intersection(
        shared.begin(), shared.end(), column.stamps.begin(), column.stamps.end(), std::back_inserter(next));
    shared = std::move(next);
  }
  std::vector<std::string> input_names;
  for (const Column& column : *columns) {
    input_names.push_back(column.path);
  }
  // Several outputs live under the series name, so two scripts' `x` never collide.
  std::vector<std::string> outputs{series};
  if (const auto named = strings(args, "outputs")) {
    outputs.clear();
    for (const std::string& output : *named) {
      outputs.push_back(series + "/" + output);
    }
  }
  // The transform id must equal the script's class id: stamp it onto whatever class the script
  // defines (Luau: returns one; Python: class T).
  const std::string transform_id = transformId(series);
  std::string script = given_script;
  if (script.starts_with("# pj-script: python")) {
    script += "\nT.id = \"" + transform_id + "\"\n";
  } else {
    if (script.starts_with("-- pj-script:")) {
      script = script.substr(script.find('\n') + 1);
    }
    script = "-- pj-script: luau\nlocal agent_class = (function()\n" + script + "\nend)()\nagent_class.id = \"" +
             transform_id + "\"\nreturn agent_class\n";
  }
  SessionManager& manager = window_.appSession().sessionManager();
  const std::string params = args.value("params", json::object()).dump();
  // Refuse a join that would compute nothing. Inputs are joined on equal timestamps unless the class declares
  // join = "hold": then every sample of the clock input (the first unless the class sets clock_input) from the other
  // inputs' first samples on can yield a row, so only inputs that share no timestamp can come out empty. A script that
  // does not load, or names a clock input it does not have, is left to upsertTransform, which reports why.
  const auto hold_clock = shared.empty()
                              ? manager.dataProcessorService().transformHoldClock(script, transform_id, params)
                              : Expected<std::optional<std::size_t>>(std::nullopt);
  if (shared.empty() && hold_clock.has_value() && hold_clock->value_or(0) < columns->size()) {
    const bool hold = hold_clock->has_value();
    const Column& clock = (*columns)[hold_clock->value_or(0)];
    const bool some_row =
        hold && !clock.stamps.empty() && std::all_of(columns->begin(), columns->end(), [&](const Column& c) {
          return !c.stamps.empty() && c.stamps.front() <= clock.stamps.back();
        });
    if (!some_row) {
      std::string why =
          hold ? clock.path + " ends before another input has a sample" : "these inputs share no timestamps";
      why += ", so the series would have 0 points:";
      for (const Column& column : *columns) {
        why += " " + column.path + " (" + std::to_string(column.stamps.size()) + " samples)";
      }
      reply(fail(
          why + (hold ? ". join = \"hold\" reads every other input at its newest sample at or before the clock "
                        "input's time."
                      : ". Use inputs from one message, or declare join = \"hold\" on the class: every other input "
                        "is then read at its newest sample at or before the first input's time.")));
      return;
    }
  }
  auto created = manager.dataProcessorService().upsertTransform(
      caller.owner.toStdString(), transform_id, input_names, outputs, script, params,
      /*ephemeral=*/false, /*input_column_index=*/0, /*history_exempt=*/true);
  if (!created.has_value()) {
    reply(fail(created.error()));
    return;
  }
  CatalogModel& catalog = window_.appSession().catalogModel();
  catalog.rebuildFromDatastore();
  window_.syncCustomTopicsPanel();
  json topics = json::object();  // each output topic with its plottable fields
  for (const std::string& output : created->outputs) {
    topics[output] = json::array();
  }
  for (const CatalogItem& item : catalog.items()) {
    const auto* scalar = std::get_if<ScalarFieldPayload>(&item.payload);
    if (scalar != nullptr && topics.contains(item.topic_name.toStdString())) {
      topics[item.topic_name.toStdString()].push_back(scalar->field_path.toStdString());
    }
  }
  reply(ok({{"topics", topics}}));
}

void McpServer::addFilter(const json& args, const Caller& caller, Reply reply) {
  // A built-in filter becomes an agent transform too: its catalogued class, defaults filled in.
  const std::string filter = args.value("filter", "");
  const std::string input = args.value("input", "");
  if (input.empty() || filter.empty()) {
    reply(fail("input and a built-in filter name are required"));
    return;
  }
  const DataProcessorService& processors = window_.appSession().sessionManager().dataProcessorService();
  const scripting::FilterCatalogue* catalogue = processors.filterCatalogue();
  const std::optional<std::string> script =
      catalogue != nullptr ? catalogue->standaloneClassScript(filter) : std::nullopt;
  if (!script) {
    std::string known;
    for (const auto& [id, name] : processors.availableFilters()) {
      known += (known.empty() ? "" : ", ") + id;
    }
    reply(fail("unknown built-in filter '" + filter + "'; available: " + known));
    return;
  }
  addScriptSeries(
      {{"name", args.value("name", input + "[" + filter + "]")},
       {"inputs", json::array({input})},
       {"script", *script},
       {"params", args.value("params", json::object())}},
      caller, std::move(reply));
}

void McpServer::removeScriptSeries(const json& args, const Caller& caller, Reply reply) {
  const Status removed = window_.appSession().sessionManager().dataProcessorService().removeOwnTransform(
      DataProcessorService::makeTransformKey(caller.owner.toStdString(), transformId(args.value("name", ""))));
  if (removed.has_value()) {
    window_.appSession().catalogModel().rebuildFromDatastore();
    window_.syncCustomTopicsPanel();
  }
  reply(removed.has_value() ? ok("ok") : fail(removed.error()));
}

void McpServer::screenshot(const json& args, const Caller&, Reply reply) {
  grabScreenshot(args.value("max_width", mcp::kDefaultScreenshotWidth), [reply](const QByteArray& png) {
    reply(
        {{"content",
          json::array({{{"type", "image"}, {"mimeType", "image/png"}, {"data", png.toBase64().toStdString()}}})}});
  });
}

void McpServer::saveLayout(const json& args, const Caller&, Reply reply) {
  QString path = qs(args, "path");
  if (path.isEmpty()) {
    // Text reaches the agent: generic unless asked, and never with a plugin setting's secret.
    QString error;
    const std::optional<QByteArray> bytes = window_.layoutFileBytes({}, args.value("bind_sources", false), error);
    reply(bytes.has_value() ? ok({{"xml", layoutForAgent(*bytes).toStdString()}}) : fail(error.toStdString()));
    return;
  }
#ifdef PJ_TARGET_WASM
  reply(fail("in the browser save_layout writes no file (the page cannot reach your disk): save the xml yourself"));
#else
  path = layout_xml::ensureLayoutExtension(path);
  if (const std::string refused = outputPathError(path, u".xml"_s, args.value("overwrite", false)); !refused.empty()) {
    reply(fail(refused));
    return;
  }
  QString error;
  const std::optional<QByteArray> bytes =
      window_.layoutFileBytes(path, args.value("bind_sources", layout_xml::kBindSourcesByDefault), error);
  if (bytes.has_value()) {
    error = window_.writeLayoutFile(path, *bytes);
  }
  reply(error.isEmpty() ? ok({{"path", path.toStdString()}, {"bytes", bytes->size()}}) : fail(error.toStdString()));
#endif
}

void McpServer::loadLayout(const json& args, const Caller& caller, Reply reply) {
  const QString xml = qs(args, "xml");
  const QString path = qs(args, "path");
  const QUrl url(qs(args, "url"));
  if (int(!xml.isEmpty()) + int(!path.isEmpty()) + int(!url.isEmpty()) != 1) {
    reply(fail("pass exactly one of xml, path and url"));
    return;
  }
  // One load at a time: the diagnostics a load's reply quotes do not say which load reported them.
  if (layout_load_busy_ || window_.layoutLoadInFlight()) {
    reply(fail(kLayoutBusy));
    return;
  }
  if (!url.isEmpty()) {
    if (url.scheme() != "http"_L1 && url.scheme() != "https"_L1) {
      reply(fail("url must be http or https"));
      return;
    }
    layout_load_busy_ = true;
    if (layout_download_ == nullptr) {
      layout_download_ = std::make_unique<PresetController>();
    }
    // Checked like text once downloaded, before the user is asked.
    layout_download_->download(
        url,
        [self = QPointer<McpServer>(this), caller, reply, url](QByteArray bytes, const QUrl& final_url, QString error) {
          if (self == nullptr) {
            return;
          }
          if (Job* job = self->liveJob(caller.job)) {
            job->kill = nullptr;
          }
          std::optional<QDomDocument> doc;
          const QString name = url.toString();
          if (error.isEmpty()) {
            doc = parseLayout(bytes, name, error);
          } else {
            error = "cannot download the layout: " + error;
          }
          if (!doc.has_value()) {
            self->layout_load_busy_ = false;
            reply(fail(error.toStdString()));
            return;
          }
          // Relative Scene3D resources resolve where the layout came from, after any redirect (desktop; the browser's
          // fetch reports the URL asked for).
          self->confirmLayoutLoad(std::move(*doc), name, {}, final_url, caller, reply);
        });
    if (Job* job = liveJob(caller.job)) {
      job->kill = [self = QPointer<McpServer>(this), reply](bool) {
        if (self != nullptr) {
          self->layout_download_->cancel();
          self->layout_load_busy_ = false;
          reply(fail("killed while downloading the layout"));
        }
      };
    }
    return;
  }
  QString error;
  std::optional<QDomDocument> doc;
  QString name = u"xml"_s;
  QString file_path;
  if (!xml.isEmpty()) {
    // The text is already Unicode: an encoding declaration in it is ignored, never applied to it again.
    doc = parseLayout(xml, name, error);
  } else {
#ifdef PJ_TARGET_WASM
    reply(fail("in the browser the page cannot read your disk: pass the layout file's text as xml"));
    return;
#else
    if (!QFileInfo(path).isAbsolute()) {
      reply(fail("path must be the absolute path of a layout file"));
      return;
    }
    name = file_path = QDir::cleanPath(path);
    doc = MainWindow::readLayoutFile(file_path, error);
    if (doc.has_value()) {
      error = notALayout(*doc, name);
      if (!error.isEmpty()) {
        doc.reset();
      }
    }
#endif
  }
  if (!doc.has_value()) {
    reply(fail(error.toStdString()));
    return;
  }
  layout_load_busy_ = true;
  confirmLayoutLoad(std::move(*doc), name, file_path, {}, caller, std::move(reply));
}

void McpServer::confirmLayoutLoad(
    QDomDocument doc, const QString& name, const QString& file_path, const QUrl& url, const Caller& caller,
    Reply reply) {
  // A download ends from the event loop, maybe under a dialog of the user's, maybe one a load of theirs has open.
  if (const QWidget* modal = QApplication::activeModalWidget(); modal != nullptr) {
    layout_load_busy_ = false;
    reply(userDialogOpen(*modal));
    return;
  }
  if (window_.layoutLoadInFlight()) {
    layout_load_busy_ = false;
    reply(fail(kLayoutBusy));
    return;
  }
  auto begin = [self = QPointer<McpServer>(this), doc, name, file_path, url, job = caller.job, reply]() mutable {
    if (self == nullptr) {
      return;
    }
    // Rechecked: the user may have started a load while deciding.
    if (self->window_.layoutLoadInFlight()) {
      self->layout_load_busy_ = false;
      reply(fail(kLayoutBusy));
      return;
    }
    self->startLayoutLoad(std::move(doc), name, file_path, url, job, std::move(reply));
  };
  if (!window_.layoutLoadWouldDiscardWork()) {
    begin();
    return;
  }
  dialog_presenter::questionAsync(
      &window_, tr("Load Layout"),
      tr("An AI agent wants to load a layout. It replaces your tabs, plots, scenes and derived series."),
      {{tr("Replace"), MessageBox::kDestructiveRole}, {tr("Cancel"), MessageBox::kCancelRole}},
      [self = QPointer<McpServer>(this), begin, reply, still_allowed = stillAuthorized(caller)](int choice) mutable {
        if (self == nullptr) {
          return;
        }
        if (choice != 0 || !still_allowed()) {
          self->layout_load_busy_ = false;
          reply(fail("not loaded: the user kept their workspace, or the question was withdrawn"));
          return;
        }
        begin();
      },
      dialogWatch(caller.job));
}

void McpServer::startLayoutLoad(
    QDomDocument doc, const QString& name, const QString& file_path, const QUrl& url, quint64 job, Reply reply) {
  if (Job* running = liveJob(job)) {
    // A restore cannot be stopped halfway without leaving data of a layout the workspace no longer shows: it
    // completes, and the stop says so instead of claiming a kill.
    running->kill = [self = QPointer<McpServer>(this), job](bool) {
      Job* stopping = self != nullptr ? self->liveJob(job) : nullptr;
      if (stopping != nullptr) {
        stopping->killing = false;
        stopping->progress = [] {
          return json{{"note", "the layout is being applied and completes; it cannot be stopped"}};
        };
      }
    };
  }
  QtDiagnosticBridge* bridge = window_.diagnosticBridge();
  // Diagnostics reach the bridge queued: those posted before this load are delivered now, before the capture.
  QCoreApplication::sendPostedEvents(bridge, QEvent::MetaCall);
  auto* receiver = new QObject(this);
  const quint64 load = window_.nextLayoutLoad();
  struct Reported {
    QStringList lines;
    QSet<QString> seen;
    QString apply_failed;
  };
  auto reported = std::make_shared<Reported>();
  connect(
      bridge, &QtDiagnosticBridge::diagnosticReported, receiver,
      [reported](int level, const QString& source, const QString& id, const QString& message) {
        const bool layout = source == "Layout"_L1 &&
                            (level >= static_cast<int>(DiagnosticLevel::kWarning) || id == "layout-superseded"_L1);
        if (!layout && !(source == "File Loader"_L1 && id == "data-source-load-failed"_L1)) {
          return;
        }
        // The apply failure's summary quotes the issues it collected, each also reported on its own.
        if (id == "layout-apply-failed"_L1) {
          reported->apply_failed = message;
        } else if (!reported->seen.contains(id + message)) {
          reported->seen.insert(id + message);
          reported->lines.push_back(message);
        }
      });
  connect(
      &window_, &MainWindow::layoutRestoreSettled, receiver,
      [this, receiver, reported, reply, load, bridge](bool loaded, quint64 settled) {
        if (settled != load) {
          return;  // another load's: the user's, or a startup layout's
        }
        // This load's diagnostics, queued to the bridge, are delivered now; any later one is another load's.
        QCoreApplication::sendPostedEvents(bridge, QEvent::MetaCall);
        QObject::disconnect(bridge, nullptr, receiver, nullptr);
        QObject::disconnect(&window_, nullptr, receiver, nullptr);
        // Replied from the event loop, never from inside the window's load. `receiver` is this server's child, so
        // the call is dropped with the server.
        QTimer::singleShot(0, receiver, [this, receiver, reported, reply, loaded] {
          receiver->deleteLater();
          layout_load_busy_ = false;
          QStringList& lines = reported->lines;
          if (lines.isEmpty() && !reported->apply_failed.isEmpty()) {
            lines.push_back(reported->apply_failed);
          }
          if (loaded) {
            json warnings = json::array();
            for (const QString& line : std::as_const(lines)) {
              warnings.push_back(line.toStdString());
            }
            reply(ok({{"loaded", true}, {"warnings", warnings}}));
            return;
          }
          reply(fail(("layout not loaded\n" + lines.join(u'\n')).trimmed().toStdString()));
        });
      });
  window_.loadLayoutForAgent(
      std::move(doc), MainWindow::LayoutOrigin{.name = name, .file_path = file_path, .url = url});
}

}  // namespace PJ
