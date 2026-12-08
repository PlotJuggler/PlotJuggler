#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// In-process DataSource probes shared by the FileLoader suites (file_loader_test) and the producer conformance suite
// (pj_app_gui_tests), registered with registerStaticDataSource: FanoutProbeSource (".fanoutprobe", rendezvous points
// the test releases) and ReloadProbeSource (".reloadprobe", content from its config).

#include <QByteArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "FileLoadFlushInterval.h"
#include "pj_base/sdk/data_source_plugin_base.hpp"
#include "pj_base/sdk/service_traits.hpp"
#include "probe_transforms.h"

namespace pj_app_test {

// Long enough for FileLoader's throttled flush to run.
inline constexpr auto kPastFlushInterval = PJ::kFileLoadFlushInterval + std::chrono::milliseconds(50);

// Writes one probeTransformPayload entry per row to `topic_name` through a DataSource's object write host.
class ProbeTransformWriter {
 public:
  PJ::Status write(
      const PJ::sdk::SourceObjectWriteHostView* host, const char* topic_name, std::uint64_t index,
      PJ::Timestamp stamp) {
    if (host == nullptr) {
      return PJ::unexpected(std::string("no object write host"));
    }
    if (!topic_.has_value()) {
      auto topic = host->registerTopic(topic_name, kProbeTransformsMetadata);
      if (!topic) {
        return PJ::unexpected(topic.error());
      }
      topic_ = *topic;
    }
    const std::vector<std::uint8_t> bytes = probeTransformPayload(index, stamp);
    return host->pushOwned(*topic_, stamp, PJ::Span<const std::uint8_t>(bytes.data(), bytes.size()));
  }

 private:
  std::optional<PJ::sdk::ObjectTopicHandle> topic_;
};

// In-process DataSource that puts fan-out cancellation at an exact point: entry 1 has completed, entry 2 has
// appended one row, entry 3 has not started. Living in this executable makes the GUI/worker handoff a
// condition-variable rendezvous instead of a timing-dependent plugin delay.
struct FanoutProbeCall {
  std::string slot;
  std::string suffix;
  std::thread::id thread;
};

struct FanoutProbeState {
  std::mutex mutex;
  std::condition_variable release_cv;
  bool release_cancel_entry = false;
  int released_progress_step = 0;
  // How long a "progressive" load waits for each release before it fails; resetFanoutProbe keeps it.
  std::chrono::milliseconds progress_timeout = std::chrono::seconds(5);
  std::thread::id main_thread;
  std::vector<FanoutProbeCall> calls;
};

inline FanoutProbeState& fanoutProbeState() {
  static FanoutProbeState state;
  return state;
}

inline void resetFanoutProbe() {
  FanoutProbeState& state = fanoutProbeState();
  const std::lock_guard lock(state.mutex);
  state.release_cancel_entry = false;
  state.released_progress_step = 0;
  state.main_thread = std::this_thread::get_id();
  state.calls.clear();
}

inline void recordFanoutProbeCall(std::string slot, std::string suffix = {}) {
  FanoutProbeState& state = fanoutProbeState();
  const std::lock_guard lock(state.mutex);
  state.calls.push_back(
      FanoutProbeCall{.slot = std::move(slot), .suffix = std::move(suffix), .thread = std::this_thread::get_id()});
}

inline void releaseFanoutProbeCancelEntry() {
  FanoutProbeState& state = fanoutProbeState();
  {
    const std::lock_guard lock(state.mutex);
    state.release_cancel_entry = true;
  }
  state.release_cv.notify_all();
}

// Consume-once: the entry that observes the release takes it, so a fan-out with several "cancel" entries parks at
// each one instead of running the rest past a latch an earlier entry opened.
inline bool waitForFanoutProbeCancelRelease() {
  FanoutProbeState& state = fanoutProbeState();
  std::unique_lock lock(state.mutex);
  if (!state.release_cv.wait_for(lock, std::chrono::seconds(5), [&state]() { return state.release_cancel_entry; })) {
    return false;
  }
  state.release_cancel_entry = false;
  return true;
}

inline void releaseFanoutProbeProgressStep(int step) {
  FanoutProbeState& state = fanoutProbeState();
  {
    const std::lock_guard lock(state.mutex);
    state.released_progress_step = std::max(state.released_progress_step, step);
  }
  state.release_cv.notify_all();
}

// A caller that releases steps between operations of unbounded length (the operation driver) waits longer than the
// default, which keeps a forgotten release from hanging other tests.
inline void setFanoutProbeProgressTimeout(std::chrono::milliseconds timeout) {
  FanoutProbeState& state = fanoutProbeState();
  const std::lock_guard lock(state.mutex);
  state.progress_timeout = timeout;
}

inline bool waitForFanoutProbeProgressStep(int step) {
  FanoutProbeState& state = fanoutProbeState();
  std::unique_lock lock(state.mutex);
  return state.release_cv.wait_for(
      lock, state.progress_timeout, [&state, step]() { return state.released_progress_step >= step; });
}

inline std::vector<std::string> fanoutProbeStartedSuffixes() {
  FanoutProbeState& state = fanoutProbeState();
  const std::lock_guard lock(state.mutex);
  std::vector<std::string> out;
  for (const FanoutProbeCall& call : state.calls) {
    if (call.slot == "start") {
      out.push_back(call.suffix);
    }
  }
  return out;
}

inline std::vector<std::string> fanoutProbeControlCallsOffMain() {
  FanoutProbeState& state = fanoutProbeState();
  const std::lock_guard lock(state.mutex);
  std::vector<std::string> out;
  for (const FanoutProbeCall& call : state.calls) {
    // start() is excluded (a finite import's start() blocks, so it runs on the worker); the other control slots are
    // main-thread in the SDK.
    if (call.slot == "start" || call.thread == state.main_thread) {
      continue;
    }
    out.push_back(call.suffix.empty() ? call.slot : call.slot + ':' + call.suffix);
  }
  return out;
}

// The suffix of every probe call in `slot`, in call order.
inline std::vector<std::string> fanoutProbeSlotCalls(const std::string& slot) {
  FanoutProbeState& state = fanoutProbeState();
  const std::lock_guard lock(state.mutex);
  std::vector<std::string> out;
  for (const FanoutProbeCall& call : state.calls) {
    if (call.slot == slot) {
      out.push_back(call.suffix);
    }
  }
  return out;
}

// "<where>:<ok|missing>" per services() lookup the probe made, in call order.
inline std::vector<std::string> fanoutProbeServiceLookups() {
  return fanoutProbeSlotCalls("services");
}

inline std::string joinFanoutProbeCalls(const std::vector<std::string>& calls) {
  std::string out;
  for (const std::string& call : calls) {
    if (!out.empty()) {
      out += ", ";
    }
    out += call;
  }
  return out;
}

inline std::string fanoutProbeSuffix(std::string_view config) {
  const QJsonDocument document =
      QJsonDocument::fromJson(QByteArray(config.data(), static_cast<qsizetype>(config.size())));
  return document.isObject() ? document.object().value(QStringLiteral("display_suffix")).toString().toStdString()
                             : std::string{};
}

class FanoutProbeSource final : public PJ::DataSourcePluginBase {
 public:
  FanoutProbeSource() {
    recordFanoutProbeCall("create");
  }

  ~FanoutProbeSource() override {
    recordFanoutProbeCall("destroy", suffix_);
    if (suffix_ == "services") {
      recordServicesLookup("destroy");
      (void)runtimeHost().isStopRequested();
    }
    if (suffix_ == "destroy-progress") {
      (void)runtimeHost().progressStart("fanout-probe:destroyed", 1, false);
    }
  }

  uint64_t capabilities() const override {
    recordFanoutProbeCall("capabilities", suffix_);
    return PJ::kCapabilityFiniteImport | PJ::kCapabilityDirectIngest;
  }

  PJ::Status bind(PJ::sdk::ServiceRegistry services) override {
    recordFanoutProbeCall("bind", suffix_);
    return PJ::DataSourcePluginBase::bind(services);
  }

  std::string saveConfig() const override {
    recordFanoutProbeCall("save_config", suffix_);
    return config_;
  }

  PJ::Status loadConfig(std::string_view config_json) override {
    config_.assign(config_json);
    suffix_ = fanoutProbeSuffix(config_json);
    transforms_ = QJsonDocument::fromJson(QByteArray(config_json.data(), static_cast<qsizetype>(config_json.size())))
                      .object()
                      .value(QStringLiteral("transforms"))
                      .toBool(false);
    recordFanoutProbeCall("load_config", suffix_);
    if (suffix_ == "settings") {
      useSettingsStore();
    }
    return PJ::okStatus();
  }

  PJ::Status start() override {
    recordFanoutProbeCall("start", suffix_);
    state_ = PJ::DataSourceState::kStarting;
    runtimeHost().notifyState(state_);

    const auto fail = [this](std::string reason) -> PJ::Status {
      runtimeHost().progressFinish();
      state_ = PJ::DataSourceState::kFailed;
      runtimeHost().notifyState(state_);
      return PJ::unexpected(std::move(reason));
    };

    // "nostart" never announces a start: progress_start and progress_update are independent ABI slots and the host
    // synthesizes no start, so this is a real producer shape the host must survive.
    const std::string title = "fanout-probe:" + suffix_;
    if (suffix_ != "nostart") {
      if (auto status = runtimeHost().progressStart(title, 3, true); !status) {
        return fail(status.error());
      }
    }

    // "services" looks a host service up once the test has seen the import begin, and again from the destructor, which
    // also reads through the runtime host. "destroy-progress" starts a progress report from its destructor.
    if (suffix_ == "services") {
      if (!waitForFanoutProbeProgressStep(1)) {
        return fail("timed out waiting for the services rendezvous");
      }
      recordServicesLookup("start");
    }

    // Unlike the mock source's fail_start option, this failure happens after progressStart, so FileLoader has already
    // minted an ingest token that must end with kFailed.
    if (suffix_ == "fail") {
      runtimeHost().reportMessage(PJ::DataSourceMessageLevel::kError, "probe error");
      return fail("configured failure after progress start");
    }

    // "warn" reports an info and a warning, then imports normally.
    if (suffix_ == "warn") {
      runtimeHost().reportMessage(PJ::DataSourceMessageLevel::kInfo, "probe info");
      runtimeHost().reportMessage(PJ::DataSourceMessageLevel::kWarning, "probe warning");
    }

    auto topic = writeHost().ensureTopic("fanout_probe/value");
    if (!topic) {
      return fail(topic.error());
    }
    // "empty" registers its topic, writes no row and still reports success.
    if (suffix_ == "empty") {
      runtimeHost().progressFinish();
      state_ = PJ::DataSourceState::kStopped;
      runtimeHost().notifyState(state_);
      runtimeHost().requestStop(PJ::DataSourceState::kStopped, "import complete");
      return PJ::okStatus();
    }
    const auto append = [this, &topic](uint64_t index) -> PJ::Status {
      return writeHost().appendRecord(
          *topic, PJ::Timestamp{static_cast<int64_t>(index * 100)},
          {{.name = "value", .value = static_cast<double>(index)}});
    };

    // "cancel-empty" parks like "cancel", before writing any row.
    if (suffix_ == "cancel" || suffix_ == "cancel-empty") {
      if (suffix_ == "cancel") {
        if (auto status = append(1); !status) {
          return fail(status.error());
        }
      }
      if (!waitForFanoutProbeCancelRelease()) {
        return fail("timed out waiting for the GUI cancellation rendezvous");
      }
      // Match real finite-import plugins: cancellation is reported as a failed start after the host's progress callback
      // returns false. FileLoader must check its cancellation mode before classifying that status as a plugin
      // failure.
      if (!runtimeHost().progressUpdate(1)) {
        return fail("cancelled via progress");
      }
      return fail("the host did not deliver the requested cancellation");
    }

    for (uint64_t index = 1; index <= 3; ++index) {
      if ((suffix_ == "progressive" || suffix_ == "nostart") &&
          !waitForFanoutProbeProgressStep(static_cast<int>(index))) {
        return fail("timed out waiting for the progressive flush rendezvous");
      }
      if (auto status = append(index); !status) {
        return fail(status.error());
      }
      if (transforms_) {
        if (auto status = transform_writer_.write(
                objectWriteHost(), "fanout_probe/tf", index, PJ::Timestamp{static_cast<int64_t>(index * 100)});
            !status) {
          return fail(status.error());
        }
      }
      if (!runtimeHost().progressUpdate(index)) {
        return fail("cancelled via progress");
      }
    }

    runtimeHost().progressFinish();
    state_ = PJ::DataSourceState::kStopped;
    runtimeHost().notifyState(state_);
    runtimeHost().requestStop(PJ::DataSourceState::kStopped, "import complete");
    return PJ::okStatus();
  }

  void stop() override {
    recordFanoutProbeCall("stop", suffix_);
    state_ = PJ::DataSourceState::kStopped;
  }

  PJ::DataSourceState currentState() const override {
    return state_;
  }

 private:
  void recordServicesLookup(const std::string& where) const {
    const bool found = services().get<PJ::sdk::SourceWriteHostService>().has_value();
    recordFanoutProbeCall("services", where + (found ? ":ok" : ":missing"));
  }

  // One "settings" call: "unbound" without a pj.settings.v1 store, else "stored" or "failed" for storing
  // "loaded_<n>", n counting this process's earlier "settings" calls, so every instance writes its own key.
  void useSettingsStore() const {
    const auto store = services().get<PJ::sdk::SettingsStoreService>();
    if (!store.has_value()) {
      recordFanoutProbeCall("settings", "unbound");
      return;
    }
    const std::string key = "loaded_" + std::to_string(fanoutProbeSlotCalls("settings").size());
    recordFanoutProbeCall("settings", store->setValue(key, "yes") ? "stored" : "failed");
  }

  std::string config_ = "{}";
  std::string suffix_;
  bool transforms_ = false;  // a FrameTransforms entry per row, on "fanout_probe/tf"
  ProbeTransformWriter transform_writer_;
  PJ::DataSourceState state_ = PJ::DataSourceState::kIdle;
};

// One static vtable per in-process test source: registerStaticDataSource keeps a non-owning pointer for the catalog
// lifetime, and the create hook must be a capture-less noexcept factory. One manifest per Source type: the first
// call's manifest wins (each wrapper below passes a single literal).
template <typename Source>
const PJ_data_source_vtable_t* staticSourceVtable(const char* manifest_json) {
  static const PJ_data_source_vtable_t* vtable = PJ::DataSourcePluginBase::vtableWithCreate(
      []() noexcept -> void* {
        try {
          return new Source();
        } catch (...) {
          return nullptr;
        }
      },
      manifest_json);
  return vtable;
}

inline const PJ_data_source_vtable_t* fanoutProbeVtable() {
  return staticSourceVtable<FanoutProbeSource>(
      R"({"id":"fanout-probe-source","name":"Fanout Probe Source","version":"1.0.0",)"
      R"("file_extensions":[".fanoutprobe"]})");
}

// In-process DataSource whose CONTENT comes from its config and which can park the worker after writing and flushing
// it. Telling a transactional rollback from a commit needs both: a replacement that differs from what it replaced
// (identical rows read the same either way) and a shutdown that lands while the replacement is genuinely mid-flight.
struct ReloadProbeState {
  std::mutex mutex;
  bool parked = false;
};

inline ReloadProbeState& reloadProbeState() {
  static ReloadProbeState state;
  return state;
}

inline void resetReloadProbe() {
  ReloadProbeState& state = reloadProbeState();
  const std::lock_guard lock(state.mutex);
  state.parked = false;
}

// True once the probe has written its rows and is waiting for a stop request.
inline bool reloadProbeParked() {
  ReloadProbeState& state = reloadProbeState();
  const std::lock_guard lock(state.mutex);
  return state.parked;
}

class ReloadProbeSource final : public PJ::DataSourcePluginBase {
 public:
  uint64_t capabilities() const override {
    return PJ::kCapabilityFiniteImport | PJ::kCapabilityDirectIngest;
  }

  std::string saveConfig() const override {
    return config_;
  }

  PJ::Status loadConfig(std::string_view config_json) override {
    config_.assign(config_json);
    const QJsonObject object =
        QJsonDocument::fromJson(QByteArray(config_json.data(), static_cast<qsizetype>(config_json.size()))).object();
    first_value_ = object.value(QStringLiteral("first_value")).toDouble(10.0);
    rows_ = object.value(QStringLiteral("rows")).toInt(3);
    park_ = object.value(QStringLiteral("park")).toBool(false);
    extra_rows_ = object.value(QStringLiteral("extra_rows")).toInt(0);
    warning_ = object.value(QStringLiteral("warning")).toString().toStdString();
    stop_failure_ = object.value(QStringLiteral("stop_failure")).toString().toStdString();
    object_only_ = object.value(QStringLiteral("object_only")).toBool(false);
    transforms_ = object.value(QStringLiteral("transforms")).toBool(false);
    if (const QString config_warning = object.value(QStringLiteral("config_warning")).toString();
        !config_warning.isEmpty()) {
      runtimeHost().reportMessage(PJ::DataSourceMessageLevel::kWarning, config_warning.toStdString());
    }
    return PJ::okStatus();
  }

  PJ::Status start() override {
    state_ = PJ::DataSourceState::kStarting;
    runtimeHost().notifyState(state_);

    const auto fail = [this](std::string reason) -> PJ::Status {
      runtimeHost().progressFinish();
      state_ = PJ::DataSourceState::kFailed;
      runtimeHost().notifyState(state_);
      return PJ::unexpected(std::move(reason));
    };

    if (auto status = runtimeHost().progressStart("reload-probe", static_cast<uint64_t>(rows_), true); !status) {
      return fail(status.error());
    }
    if (!warning_.empty()) {
      runtimeHost().reportMessage(PJ::DataSourceMessageLevel::kWarning, warning_);
    }
    if (!stop_failure_.empty()) {
      runtimeHost().requestStop(PJ::DataSourceState::kFailed, stop_failure_);
      return PJ::okStatus();
    }
    if (object_only_) {
      const auto* object_host = objectWriteHost();
      if (object_host == nullptr) {
        return fail("no object write host");
      }
      auto object_topic = object_host->registerTopic("reload_probe/blob", "{}");
      if (!object_topic) {
        return fail(object_topic.error());
      }
      const std::vector<std::uint8_t> bytes{1, 2, 3};
      if (auto status = object_host->pushOwned(
              *object_topic, PJ::Timestamp{100}, PJ::Span<const std::uint8_t>(bytes.data(), bytes.size()));
          !status) {
        return fail(status.error());
      }
      runtimeHost().progressFinish();
      runtimeHost().requestStop(PJ::DataSourceState::kStopped, "import complete");
      return PJ::okStatus();
    }
    auto topic = writeHost().ensureTopic("reload_probe/value");
    if (!topic) {
      return fail(topic.error());
    }

    for (int index = 1; index <= rows_; ++index) {
      auto status = writeHost().appendRecord(
          *topic, PJ::Timestamp{static_cast<int64_t>(index) * 100},
          {{.name = "value", .value = first_value_ + static_cast<double>(index)}});
      if (!status) {
        return fail(status.error());
      }
      if (transforms_) {
        if (auto written = transform_writer_.write(
                objectWriteHost(), "reload_probe/tf", static_cast<std::uint64_t>(index),
                PJ::Timestamp{static_cast<int64_t>(index) * 100});
            !written) {
          return fail(written.error());
        }
      }
      if (park_ && index == rows_) {
        // FileLoader throttles worker-side flushes: sleep past it so the progressUpdate below commits these rows into
        // the live engine, the partial replacement the shutdown then has to undo.
        std::this_thread::sleep_for(kPastFlushInterval);
      }
      if (!runtimeHost().progressUpdate(static_cast<uint64_t>(index))) {
        return fail("cancelled via progress");
      }
    }

    if (extra_rows_ > 0) {
      auto extra = writeHost().ensureTopic("reload_probe/extra");
      if (!extra) {
        return fail(extra.error());
      }
      for (int index = 1; index <= extra_rows_; ++index) {
        if (auto status = writeHost().appendRecord(
                *extra, PJ::Timestamp{static_cast<int64_t>(index) * 100}, {{.name = "value", .value = 1.0}});
            !status) {
          return fail(status.error());
        }
      }
    }

    if (park_) {
      {
        ReloadProbeState& state = reloadProbeState();
        const std::lock_guard lock(state.mutex);
        state.parked = true;
      }
      // Hold the worker on the real running-worker path: joinForShutdown's requestStop() releases it.
      const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
      while (!runtimeHost().isStopRequested() && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
      }
      if (!runtimeHost().isStopRequested()) {
        return fail("timed out waiting for the shutdown stop request");
      }
      return fail("stopped while parked");
    }

    runtimeHost().progressFinish();
    state_ = PJ::DataSourceState::kStopped;
    runtimeHost().notifyState(state_);
    runtimeHost().requestStop(PJ::DataSourceState::kStopped, "import complete");
    return PJ::okStatus();
  }

  void stop() override {
    state_ = PJ::DataSourceState::kStopped;
  }

  PJ::DataSourceState currentState() const override {
    return state_;
  }

 private:
  std::string config_ = "{}";
  double first_value_ = 10.0;
  int rows_ = 3;
  bool park_ = false;
  int extra_rows_ = 0;        // rows of a second topic, "reload_probe/extra", at the same stamps
  std::string warning_;       // reported as a WARNING before any row
  std::string stop_failure_;  // a FAILED request_stop, then success with no row
  bool object_only_ = false;  // one object entry, no scalar topic
  bool transforms_ = false;   // a FrameTransforms entry per row, on "reload_probe/tf"
  ProbeTransformWriter transform_writer_;
  PJ::DataSourceState state_ = PJ::DataSourceState::kIdle;
};

inline const PJ_data_source_vtable_t* reloadProbeVtable() {
  return staticSourceVtable<ReloadProbeSource>(
      R"({"id":"reload-probe-source","name":"Reload Probe Source","version":"1.0.0",)"
      R"("file_extensions":[".reloadprobe"]})");
}

}  // namespace pj_app_test
