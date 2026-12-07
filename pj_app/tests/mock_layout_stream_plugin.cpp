// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// Test-only streaming DataSource for StreamingPresetTest. It carries a dialog
// (kCapabilityHasDialog) so an interactive start would open one, and its
// configuration steers what it does, so a test can tell which configuration
// reached it:
//   "topic":"<name>"  the topic it writes (default "layout/stream")
//   "value":<number>  the value of every sample (default 1)
//   "gate_file":"<path>"  publish nothing until that file exists (default: no gate)
//   "end_file":"<path>"   end the stream, as its source closing would, once that file exists
//   "late_file":"<path>"  once that file exists, one poll also writes a sample stamped
//                         kStampBase, before every other sample (a late arrival)
//   "quiet_topic":"<name>"  the first poll also writes one sample to that topic, which then stays quiet
//   "error_file":"<path>" once that file exists, a poll writes its sample, then fails (the source lost)
//   "sample_on_stop":true stop() writes one more sample, stamped after the last poll's
//   "reject":true     loadConfig() refuses the configuration
//   "fail_start":true start() fails
//   "probe_services":true  start() and the destructor append "services <where>:ok|missing" (a services() lookup);
//                     the destructor also reads the runtime host
//   "remember":"<text>"  loadConfig() appends "settings <stored value>" to the probe (the value of its
//                     pj.settings.v1 key "remembered", "(absent)" without it, "settings (unbound)" without a
//                     store), then stores <text> there unless it is empty
//   "budget_file":"<path>"  publish to "topic" only while the samples published there are fewer than the integer that
//                     file holds (none without the file), each sample's value its number (1, 2, ...) instead of
//                     "value": the test releases rows. quiet_topic, late_file and sample_on_stop samples do not count
//   "remember_on_poll":"<text>"  the first poll stores <text> under "remembered" from the poll thread and appends
//                     "poll settings stored", "poll settings failed" or "poll settings unbound"
// Each loadConfig/start/stop appends one line ("load <config>", "start",
// "stop") to the file PJ_LAYOUT_STREAM_PROBE_FILE names, when set.
// An interactive start is steered through the environment, read at call time:
//   PJ_LAYOUT_STREAM_DIALOG_CONFIG  the configuration the dialog saves on accept (default "{}")
//   PJ_LAYOUT_STREAM_NULL_DIALOG    getDialog() hands back no dialog context (a contract violation)

#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <pj_base/sdk/data_source_patterns.hpp>
#include <pj_base/sdk/platform.hpp>
#include <pj_base/sdk/plugin_data_api.hpp>
#include <pj_base/sdk/service_traits.hpp>
#include <pj_plugins/sdk/dialog_plugin_typed.hpp>
#include <pj_plugins/sdk/widget_data.hpp>
#include <string>
#include <string_view>
#include <utility>

namespace {

// Sample N of a stream is stamped kStampBase + N ms (N from 1).
constexpr int64_t kStampBase = 1'000'000'000LL;

constexpr const char* kDialogManifestJson = R"({
  "id": "mock-layout-stream-dialog",
  "name": "Mock Layout Stream",
  "version": "1.0.0",
  "description": "Dialog of the layout-replay test stream"
})";

constexpr const char* kUiContent = R"(<?xml version="1.0" encoding="UTF-8"?>
<ui version="4.0">
 <class>MockLayoutStream</class>
 <widget class="QWidget" name="MockLayoutStream">
  <layout class="QVBoxLayout">
   <item><widget class="QLineEdit" name="topic_input"/></item>
   <item><widget class="QDialogButtonBox" name="buttonBox">
    <property name="standardButtons"><set>QDialogButtonBox::Cancel|QDialogButtonBox::Ok</set></property>
   </widget></item>
  </layout>
 </widget>
</ui>
)";

void recordProbe(const std::string& line) {
  const auto path = PJ::sdk::getEnv("PJ_LAYOUT_STREAM_PROBE_FILE");
  if (!path.has_value()) {
    return;
  }
  // Binary: Windows text mode would end lines with "\r\n", which the test's line split keeps.
  std::ofstream file(*path, std::ios::app | std::ios::binary);
  file << line << '\n';
}

// The text after `"key":` in a flat JSON object (substring match: test configs only).
std::string_view valueAfter(std::string_view json, std::string_view key) {
  const std::string pattern = "\"" + std::string(key) + "\":";
  const auto at = json.find(pattern);
  return at == std::string_view::npos ? std::string_view{} : json.substr(at + pattern.size());
}

std::optional<std::string> optionalString(std::string_view json, std::string_view key) {
  std::string_view rest = valueAfter(json, key);
  if (rest.empty() || rest.front() != '"') {
    return std::nullopt;
  }
  rest.remove_prefix(1);
  return std::string(rest.substr(0, rest.find('"')));
}

std::string stringValue(std::string_view json, std::string_view key, std::string fallback) {
  return optionalString(json, key).value_or(std::move(fallback));
}

double numberValue(std::string_view json, std::string_view key, double fallback) {
  const std::string rest(valueAfter(json, key));
  return rest.empty() ? fallback : std::strtod(rest.c_str(), nullptr);
}

class MockLayoutStreamDialog : public PJ::DialogPluginTyped {
 public:
  std::string manifest() const override {
    return kDialogManifestJson;
  }
  std::string ui_content() const override {
    return kUiContent;
  }
  std::string widget_data() override {
    PJ::WidgetData data;
    data.setOkEnabled(true);
    return data.toJson();
  }
  std::string saveConfig() const override {
    return PJ::sdk::getEnv("PJ_LAYOUT_STREAM_DIALOG_CONFIG").value_or("{}");
  }
  bool loadConfig(std::string_view) override {
    return true;
  }
};

class MockLayoutStream : public PJ::StreamSourceBase {
 public:
  ~MockLayoutStream() override {
    if (probesServices()) {
      recordServicesLookup("destroy");
      (void)runtimeHost().isStopRequested();
    }
  }

  PJ_borrowed_dialog_t getDialog() override {
    if (PJ::sdk::getEnv("PJ_LAYOUT_STREAM_NULL_DIALOG").has_value()) {
      return PJ_borrowed_dialog_t{nullptr, nullptr};
    }
    return PJ::borrowDialog(dialog_);
  }

  uint64_t extraCapabilities() const override {
    return PJ::kCapabilityDirectIngest | PJ::kCapabilityHasDialog;
  }

  std::string saveConfig() const override {
    return config_;
  }

  PJ::Status loadConfig(std::string_view config_json) override {
    rememberInSettings(config_json);
    recordProbe("load " + std::string(config_json));
    if (config_json.find("\"reject\":true") != std::string_view::npos) {
      return PJ::unexpected("mock_layout_stream: configuration refused");
    }
    config_ = std::string(config_json);
    return PJ::okStatus();
  }

  PJ::Status onStart() override {
    recordProbe("start");
    if (probesServices()) {
      recordServicesLookup("start");
    }
    if (config_.find("\"fail_start\":true") != std::string::npos) {
      return PJ::unexpected("mock_layout_stream: configured start failure");
    }
    topic_name_ = stringValue(config_, "topic", "layout/stream");
    value_ = numberValue(config_, "value", 1.0);
    gate_file_ = stringValue(config_, "gate_file", "");
    budget_file_ = stringValue(config_, "budget_file", "");
    end_file_ = stringValue(config_, "end_file", "");
    late_file_ = stringValue(config_, "late_file", "");
    quiet_topic_name_ = stringValue(config_, "quiet_topic", "");
    error_file_ = stringValue(config_, "error_file", "");
    remember_on_poll_ = stringValue(config_, "remember_on_poll", "");
    return PJ::okStatus();
  }

  PJ::Status onPoll() override {
    if (!remember_on_poll_.empty()) {
      const auto settings = services().get<PJ::sdk::SettingsStoreService>();
      if (!settings.has_value()) {
        recordProbe("poll settings unbound");
      } else {
        const bool stored = settings->setValue("remembered", std::string_view(remember_on_poll_)).has_value();
        recordProbe(stored ? "poll settings stored" : "poll settings failed");
      }
      remember_on_poll_.clear();
    }
    if (!end_file_.empty() && std::ifstream(end_file_).good()) {
      runtimeHost().requestStop(PJ::DataSourceState::kStopped, "end of stream");
      return PJ::okStatus();
    }
    if (!gate_file_.empty() && !std::ifstream(gate_file_).good()) {
      return PJ::okStatus();
    }
    if (!budget_file_.empty()) {
      int budget = 0;
      std::ifstream(budget_file_) >> budget;
      if (polls_ >= budget) {
        return PJ::okStatus();
      }
    }
    ++polls_;
    if (!topic_.has_value()) {
      auto topic = writeHost().ensureTopic(topic_name_);
      if (!topic) {
        return PJ::unexpected(topic.error());
      }
      topic_ = *topic;
    }
    const PJ::Timestamp stamp{kStampBase + static_cast<int64_t>(polls_) * 1'000'000LL};
    const double value = budget_file_.empty() ? value_ : static_cast<double>(polls_);
    auto status = writeHost().appendRecord(*topic_, stamp, {{.name = "value", .value = value}});
    if (status && polls_ == 1 && !quiet_topic_name_.empty()) {
      auto quiet = writeHost().ensureTopic(quiet_topic_name_);
      if (!quiet) {
        return PJ::unexpected(quiet.error());
      }
      status = writeHost().appendRecord(*quiet, stamp, {{.name = "value", .value = value_}});
    }
    if (status && !late_sent_ && !late_file_.empty() && std::ifstream(late_file_).good()) {
      late_sent_ = true;
      status = writeHost().appendRecord(*topic_, PJ::Timestamp{kStampBase}, {{.name = "value", .value = value_}});
    }
    if (status && !error_file_.empty() && std::ifstream(error_file_).good()) {
      return PJ::unexpected("mock_layout_stream: configured poll failure");
    }
    return status ? PJ::okStatus() : PJ::unexpected(status.error());
  }

  void onStop() override {
    recordProbe("stop");
    if (topic_.has_value() && config_.find("\"sample_on_stop\":true") != std::string::npos) {
      const PJ::Timestamp stamp{kStampBase + static_cast<int64_t>(polls_ + 1) * 1'000'000LL};
      (void)writeHost().appendRecord(*topic_, stamp, {{.name = "value", .value = value_}});
    }
  }

 private:
  [[nodiscard]] bool probesServices() const {
    return config_.find("\"probe_services\":true") != std::string::npos;
  }

  void recordServicesLookup(const std::string& where) const {
    const bool found = services().get<PJ::sdk::SourceWriteHostService>().has_value();
    recordProbe("services " + where + (found ? ":ok" : ":missing"));
  }

  void rememberInSettings(std::string_view config_json) {
    const std::optional<std::string> remember = optionalString(config_json, "remember");
    if (!remember.has_value()) {
      return;
    }
    const auto settings = services().get<PJ::sdk::SettingsStoreService>();
    if (!settings.has_value()) {
      recordProbe("settings (unbound)");
      return;
    }
    const auto stored = settings->value("remembered");
    recordProbe("settings " + (stored && !stored->isNull() ? stored->toString() : std::string("(absent)")));
    if (!remember->empty()) {
      (void)settings->setValue("remembered", std::string_view(*remember));
    }
  }

  MockLayoutStreamDialog dialog_;
  std::string config_ = "{}";
  std::string topic_name_;
  double value_ = 1.0;
  std::string gate_file_;
  std::string budget_file_;
  std::string end_file_;
  std::string late_file_;
  std::string error_file_;
  std::string remember_on_poll_;
  bool late_sent_ = false;
  int polls_ = 0;
  std::string quiet_topic_name_;
  std::optional<PJ::sdk::TopicHandle> topic_;
};

}  // namespace

PJ_DATA_SOURCE_PLUGIN(
    MockLayoutStream, R"({"id":"mock-layout-stream","name":"Mock Layout Stream","version":"1.0.0",)"
                      R"("description":"Streaming source driven by its saved configuration"})")

PJ_DIALOG_PLUGIN(MockLayoutStreamDialog, kDialogManifestJson)
