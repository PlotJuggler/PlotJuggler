// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// A layout that records streaming sources starts them from their saved
// configuration, with no dialog, and its views bind each stream's topics as they
// arrive. StreamingPresetTest covers a preset (a layout opened by URL: the
// browser's byte-level replay, all-or-nothing with its file sources);
// DesktopStreamLayoutTest a layout file the desktop opens and saves. The test
// stream (mock_layout_stream_plugin.cpp) records the configuration it was given.

#include <gtest/gtest.h>

#include <QApplication>
#include <QByteArray>
#include <QDialog>
#include <QDomDocument>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QList>
#include <QPushButton>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QString>
#include <QStringList>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QWidget>
#include <algorithm>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "FileLoader.h"
#include "LayoutXml.h"
#include "MainWindow.h"
#include "SourceTimelineController.h"
#include "StreamingSourceManager.h"
#include "dataset_test_helpers.h"
#include "pj_base/buffer_anchor.hpp"
#include "pj_base/builtin/builtin_object_codec.hpp"
#include "pj_base/builtin/frame_transforms.hpp"
#include "pj_base/sdk/object_topic_metadata.hpp"
#include "pj_datastore/engine.hpp"
#include "pj_datastore/reader.hpp"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/AppSession.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/DataProcessorService.h"
#include "pj_runtime/PlaybackEngine.h"
#include "pj_runtime/QtDiagnosticBridge.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/Time.h"
#include "pj_runtime/TopicDemandTracker.h"
#include "pj_runtime/TransformService.h"
#include "pj_tf/tf_buffer.h"
#include "pj_widgets/IntScrubber.h"
#include "pj_widgets/RealSlider.h"
#include "support/loader_test_support.h"
#include "support/modal_answerer.h"
#include "support/preset_test_support.h"
#include "support/remove_all.h"
#include "support/restart_check.h"
#include "support/route_server.h"
#include "ui/CurveListPanel.h"

#ifndef PJ_MOCK_FILE_SOURCE_PLUGIN_PATH
#error "PJ_MOCK_FILE_SOURCE_PLUGIN_PATH must be defined"
#endif
#ifndef PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH
#error "PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH must be defined"
#endif

using namespace Qt::StringLiterals;

namespace {

using PJ::PresetTestPeer;
using pj_app_test::closeDialogs;
using pj_app_test::pumpUntil;
using pj_app_test::RouteServer;
using pj_app_test::visibleDialogs;

constexpr auto kPluginId = "Mock Layout Stream";
constexpr auto kManifestId = "mock-layout-stream";

// One <streamInfo>; `dataset` is its optional <dataset> child.
struct Stream {
  QString id;
  QString config;
  QString dataset = {};
  QString plugin_id = QString::fromLatin1(kPluginId);
  QString manifest_id = QString::fromLatin1(kManifestId);
};

// A plot with its curves (raw <curve> elements).
struct Plot {
  QString id;
  QString curves;
};

QString streamCurve(const QString& topic, const QString& stream_id) {
  return uR"(<curve topic="%1" field="value" dataset_path="pj-stream://%2"/>)"_s.arg(topic, stream_id);
}

QString fileCurve(const QString& filename, const QString& field = u"value"_s) {
  return uR"(<curve topic="mock/file_data" field="%1" dataset_path="%2"/>)"_s.arg(field, filename);
}

// A source-bound layout: each plot in its own dock area, the files the mock
// file source replays, then the streams.
QByteArray streamLayout(const QList<Plot>& plots, const QList<Stream>& streams, const QStringList& files = {}) {
  QString areas;
  for (const Plot& plot : plots) {
    areas += uR"(<DockArea id="%1-area" name="%1"><plot id="%1" mode="TimeSeries">%2</plot></DockArea>)"_s.arg(
        plot.id, plot.curves);
  }
  QString file_infos;
  for (const QString& file : files) {
    file_infos +=
        uR"(<fileInfo filename="%1" prefix=""><plugin ID="Mock File Source" manifest_id="mock-file-source">)"
        uR"(<![CDATA[{}]]></plugin></fileInfo>)"_s.arg(file);
  }
  QString stream_infos;
  for (const Stream& stream : streams) {
    stream_infos +=
        uR"(<streamInfo id="%1"><plugin ID="%2" manifest_id="%3"><![CDATA[%4]]></plugin>%5</streamInfo>)"_s.arg(
            stream.id, stream.plugin_id, stream.manifest_id, stream.config, stream.dataset);
  }
  return uR"(<root pj4_version="5" binding="source"><tabbed_widget parent="main_window"><Tab id="t1" containers="1">)"
         uR"(<Container><DockSplitter count="%1" orientation="-">%2</DockSplitter></Container></Tab></tabbed_widget>)"
         uR"(<previouslyLoaded_Datafiles>%3</previouslyLoaded_Datafiles>)"
         uR"(<previouslyLoaded_StreamingSources>%4</previouslyLoaded_StreamingSources></root>)"_s
             .arg(QString::number(plots.size()), areas, file_infos, stream_infos)
             .toUtf8();
}

uint64_t datasetRowCount(PJ::DataEngine& engine, PJ::DatasetId dataset) {
  PJ::DataReader reader(engine);
  uint64_t rows = 0;
  for (const PJ::TopicId topic : engine.listTopics(dataset)) {
    const auto meta = reader.getMetadata(topic);
    rows += meta.has_value() ? meta->total_row_count : 0;
  }
  return rows;
}

class StreamingPresetTest : public ::testing::Test {
 protected:
  void SetUp() override {
    ASSERT_TRUE(extensions_dir_.isValid());
    ASSERT_TRUE(probe_dir_.isValid());
    ASSERT_TRUE(settings_dir_.isValid());
    // Settings in a directory of this case's own.
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings_dir_.path());
    for (const char* plugin : {PJ_MOCK_FILE_SOURCE_PLUGIN_PATH, PJ_MOCK_LAYOUT_STREAM_PLUGIN_PATH}) {
      const QString path = QString::fromUtf8(plugin);
      ASSERT_TRUE(QFile::copy(path, extensions_dir_.filePath(QFileInfo(path).fileName())));
    }
    qputenv("PJ_LAYOUT_STREAM_PROBE_FILE", probeFile().toLocal8Bit());
    window_ = std::make_unique<PJ::MainWindow>(extensions_dir_.path());
    QObject::connect(
        window_.get(), &PJ::MainWindow::layoutUrlLoadFinished, [this](const QUrl&, bool ok, const QString& reason) {
          EXPECT_EQ(ok, reason.isEmpty()) << reason.toStdString();
          outcomes_.push_back(ok ? u"ok"_s : reason);
        });
  }

  void TearDown() override {
    window_.reset();
    qunsetenv("PJ_LAYOUT_STREAM_PROBE_FILE");
  }

  [[nodiscard]] QString probeFile() const {
    return probe_dir_.filePath(u"stream.probe"_s);
  }

  // Every line the test stream recorded, in order.
  [[nodiscard]] QStringList probeLines() const {
    return pj_app_test::probeLines(probeFile());
  }

  // Serves `layout` at /<name>/layout.pj4.xml and each file beside it, opens
  // it, waits for its one terminal and returns "ok" or the failure reason.
  QString loadPreset(const QString& name, const QByteArray& layout, const QStringList& files = {}) {
    const QString layout_path = u"/%1/layout.pj4.xml"_s.arg(name);
    server_.route(layout_path, layout);
    for (const QString& file : files) {
      server_.route(u"/%1/%2"_s.arg(name, file), file.toUtf8());
    }
    const qsizetype before = outcomes_.size();
    window_->loadLayoutFromUrl(server_.url(layout_path));
    EXPECT_TRUE(pumpUntil([&] { return outcomes_.size() > before; })) << name.toStdString();
    EXPECT_FALSE(PresetTestPeer::loadPending(*window_));
    pj_app_test::flushQueuedEvents();
    return outcomes_.size() > before ? outcomes_[before] : u"<unsettled>"_s;
  }

  [[nodiscard]] PJ::SessionManager& sessionManager() const {
    return PresetTestPeer::session(*window_).sessionManager();
  }

  // Live stream sessions by the record id a source-bound save would give them.
  [[nodiscard]] QHash<QString, PJ::DatasetId> streamSessions() const {
    QHash<QString, PJ::DatasetId> sessions;
    PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
    for (const PJ::DatasetId dataset_id : sessionManager().dataEngine().listDatasets()) {
      if (const QString id = streams.layoutSourceId(dataset_id); !id.isEmpty()) {
        sessions.insert(id, dataset_id);
      }
    }
    return sessions;
  }

  // The dataset each curve of plot `state_id` is drawn from.
  [[nodiscard]] std::vector<PJ::DatasetId> plotDatasets(const QString& state_id) const {
    std::vector<PJ::DatasetId> datasets;
    PJ::PlotWidget* plot = PresetTestPeer::plot(*window_, state_id);
    if (plot == nullptr) {
      return datasets;
    }
    const PJ::CatalogModel& catalog = PresetTestPeer::session(*window_).catalogModel();
    for (const auto& curve : plot->curveList()) {
      const auto descriptor = catalog.curveDescriptor(curve.source_name);
      datasets.push_back(descriptor.has_value() ? descriptor->dataset_id : 0);
    }
    return datasets;
  }

  // Every file dataset's source identity, in catalog order.
  [[nodiscard]] QStringList fileSources() const {
    QStringList sources;
    for (const auto& [id, name] : PresetTestPeer::session(*window_).catalogModel().datasets()) {
      (void)name;
      if (const QString source = PresetTestPeer::fileLoader(*window_).sourcePathForDataset(id); !source.isEmpty()) {
        sources.push_back(source);
      }
    }
    return sources;
  }

  QTemporaryDir extensions_dir_;
  QTemporaryDir probe_dir_;
  QTemporaryDir settings_dir_;
  RouteServer server_;
  std::unique_ptr<PJ::MainWindow> window_;
  QStringList outcomes_;
};

// The saved configuration reaches the plugin as it was saved, filled in for this
// page: no dialog, no remembered settings in its place. Saving writes the
// template back; undo and redo never start a stream.
TEST_F(StreamingPresetTest, SavedConfigSkipsDialog) {
  const QString remembered = uR"({"topic":"settings/topic"})"_s;
  QSettings().setValue(u"PluginConfig/Mock Layout Stream"_s, remembered);
  window_->setDeploymentPageUrl(QUrl(u"https://robot.local:8443/app/index.html?preset=live"_s));
  const QString config_template =
      uR"({"_parser_config":"{\"embedded\":true}","topic":"robot/data","url":"${deployment.ws_origin}/bridge"})"_s;
  int dialogs_seen = 0;
  QTimer dialog_watch;
  QObject::connect(&dialog_watch, &QTimer::timeout, [&dialogs_seen] { dialogs_seen += visibleDialogs(); });
  dialog_watch.start(10);

  ASSERT_EQ(
      loadPreset(
          u"live"_s,
          streamLayout({{u"plot1"_s, streamCurve(u"robot/data"_s, u"robot"_s)}}, {{u"robot"_s, config_template}})),
      u"ok"_s);
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  dialog_watch.stop();
  EXPECT_EQ(dialogs_seen, 0);

  QString expanded = config_template;
  expanded.replace(u"${deployment.ws_origin}"_s, u"wss://robot.local:8443"_s);
  const QStringList probe = probeLines();
  ASSERT_GE(probe.size(), 2);
  EXPECT_EQ(probe.mid(0, 2), (QStringList{u"load "_s + expanded, u"start"_s}));
  EXPECT_EQ(QSettings().value(u"PluginConfig/Mock Layout Stream"_s).toString(), remembered);

  const QHash<QString, PJ::DatasetId> sessions = streamSessions();
  ASSERT_EQ(sessions.keys(), QStringList{u"robot"_s});
  EXPECT_EQ(plotDatasets(u"plot1"_s), std::vector<PJ::DatasetId>{sessions.value(u"robot"_s)});
  const QList<PJ::layout_xml::StreamingSourceRef> records = PresetTestPeer::streams(*window_).layoutSources();
  ASSERT_EQ(records.size(), 1);
  EXPECT_EQ(records[0].id, u"robot"_s);
  EXPECT_EQ(records[0].plugin_id, QString::fromLatin1(kPluginId));
  EXPECT_EQ(records[0].plugin_manifest_id, QString::fromLatin1(kManifestId));
  EXPECT_EQ(records[0].plugin_config_json, config_template);

  // Save Layout with Sources: the template, not what this page made of it, and
  // the curve still names its stream.
  QString error;
  const std::optional<QDomDocument> saved = PresetTestPeer::sourceLayout(*window_, error);
  ASSERT_TRUE(saved.has_value()) << error.toStdString();
  const QByteArray saved_bytes = saved->toByteArray(2);
  EXPECT_FALSE(saved_bytes.contains("wss://")) << saved_bytes.toStdString();
  EXPECT_EQ(saved->documentElement().attribute(u"pj4_version"_s), u"5"_s);
  const QList<PJ::layout_xml::StreamingSourceRef> saved_records =
      PJ::layout_xml::extractStreamingSources(*saved, &error);
  ASSERT_EQ(saved_records.size(), 1) << error.toStdString();
  EXPECT_EQ(saved_records[0].id, u"robot"_s);
  EXPECT_EQ(saved_records[0].plugin_config_json, config_template);
  const QDomElement curve = saved->elementsByTagName(u"curve"_s).at(0).toElement();
  EXPECT_EQ(curve.attribute(u"dataset_path"_s), u"pj-stream://robot"_s);

  // History snapshots carry no stream records, and moving through them starts nothing.
  const QByteArray live = PresetTestPeer::liveState(*window_);
  EXPECT_FALSE(live.contains("previouslyLoaded_StreamingSources"));
  EXPECT_FALSE(live.contains("streamInfo"));
  PresetTestPeer::plot(*window_, u"plot1"_s)->removeAllCurves();
  PresetTestPeer::recordDiscreteState(*window_);
  PresetTestPeer::undo(*window_);
  EXPECT_EQ(PresetTestPeer::curveKeys(*window_).size(), 1);
  PresetTestPeer::redo(*window_);
  EXPECT_TRUE(PresetTestPeer::curveKeys(*window_).isEmpty());
  pj_app_test::flushQueuedEvents();
  EXPECT_EQ(probeLines().count(u"start"_s), 1);
  EXPECT_EQ(streamSessions(), sessions);
}

// Two streams of one plugin are two sources: each keeps its own dataset, curves
// and timeline track, beside the preset's file.
TEST_F(StreamingPresetTest, SamePluginSourcesRemainDistinct) {
  const QByteArray layout = streamLayout(
      {{u"plot_file"_s, fileCurve(u"data.mock"_s)},
       {u"plot_left"_s, streamCurve(u"shared/data"_s, u"left"_s)},
       {u"plot_right"_s, streamCurve(u"shared/data"_s, u"right"_s)}},
      {{u"left"_s, uR"({"topic":"shared/data","value":1})"_s,
        uR"(<dataset display_offset_ns="1000" timeline_order="1"/>)"_s},
       {u"right"_s, uR"({"topic":"shared/data","value":2})"_s,
        uR"(<dataset display_offset_ns="2000" timeline_order="0"/>)"_s}},
      {u"data.mock"_s});
  ASSERT_EQ(loadPreset(u"pair"_s, layout, {u"data.mock"_s}), u"ok"_s);
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 3; }));

  const QHash<QString, PJ::DatasetId> sessions = streamSessions();
  ASSERT_EQ(sessions.size(), 2);
  const PJ::DatasetId left = sessions.value(u"left"_s);
  const PJ::DatasetId right = sessions.value(u"right"_s);
  ASSERT_NE(left, 0U);
  ASSERT_NE(right, 0U);
  EXPECT_NE(left, right);
  EXPECT_EQ(plotDatasets(u"plot_left"_s), std::vector<PJ::DatasetId>{left});
  EXPECT_EQ(plotDatasets(u"plot_right"_s), std::vector<PJ::DatasetId>{right});
  const QStringList files = fileSources();
  ASSERT_EQ(files.size(), 1);
  EXPECT_TRUE(PJ::isBrowserUploadIdentity(files.front())) << files.front().toStdString();

  EXPECT_EQ(sessionManager().sourceDisplayOffset(left).value.count(), 1000);
  EXPECT_EQ(sessionManager().sourceDisplayOffset(right).value.count(), 2000);
  // The saved slots first (right, then left), then the file, which saved none.
  const std::vector<PJ::DatasetId> order = PresetTestPeer::timelineOrder(*window_);
  ASSERT_EQ(order.size(), 3U);
  EXPECT_EQ(order[0], right);
  EXPECT_EQ(order[1], left);

  // Saved again, each stream keeps its record, its track and its curves.
  QString error;
  const std::optional<QDomDocument> saved = PresetTestPeer::sourceLayout(*window_, error);
  ASSERT_TRUE(saved.has_value()) << error.toStdString();
  const QList<PJ::layout_xml::StreamingSourceRef> records = PJ::layout_xml::extractStreamingSources(*saved, &error);
  ASSERT_EQ(records.size(), 2) << error.toStdString();
  QHash<QString, PJ::layout_xml::StreamingSourceRef> by_id;
  for (const PJ::layout_xml::StreamingSourceRef& record : records) {
    by_id.insert(record.id, record);
  }
  EXPECT_EQ(by_id.value(u"left"_s).plugin_config_json, uR"({"topic":"shared/data","value":1})"_s);
  EXPECT_EQ(by_id.value(u"left"_s).dataset.display_offset_ns, 1000);
  EXPECT_EQ(by_id.value(u"left"_s).dataset.timeline_order, 1);
  EXPECT_EQ(by_id.value(u"right"_s).dataset.display_offset_ns, 2000);
  EXPECT_EQ(by_id.value(u"right"_s).dataset.timeline_order, 0);
  EXPECT_EQ(PJ::layout_xml::extractDataSource(*saved, QDir()).size(), 1);
  QSet<QString> curve_sources;
  const QDomNodeList curves = saved->elementsByTagName(u"curve"_s);
  for (int index = 0; index < curves.size(); ++index) {
    curve_sources.insert(curves.at(index).toElement().attribute(u"dataset_path"_s));
  }
  EXPECT_EQ(curve_sources, (QSet<QString>{u"data.mock"_s, u"pj-stream://left"_s, u"pj-stream://right"_s}));

  // That save opens as a preset of its own, onto fresh sessions laid out the same.
  ASSERT_EQ(loadPreset(u"again"_s, saved->toByteArray(2), {u"data.mock"_s}), u"ok"_s);
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 3; }));
  const QHash<QString, PJ::DatasetId> reopened = streamSessions();
  ASSERT_EQ(reopened.size(), 2);
  EXPECT_FALSE(reopened.values().contains(left));
  EXPECT_FALSE(reopened.values().contains(right));
  EXPECT_EQ(plotDatasets(u"plot_left"_s), std::vector<PJ::DatasetId>{reopened.value(u"left"_s)});
  EXPECT_EQ(plotDatasets(u"plot_right"_s), std::vector<PJ::DatasetId>{reopened.value(u"right"_s)});
  EXPECT_EQ(sessionManager().sourceDisplayOffset(reopened.value(u"left"_s)).value.count(), 1000);
  const std::vector<PJ::DatasetId> reopened_order = PresetTestPeer::timelineOrder(*window_);
  ASSERT_EQ(reopened_order.size(), 3U);
  EXPECT_EQ(reopened_order[0], reopened.value(u"right"_s));
  EXPECT_EQ(reopened_order[1], reopened.value(u"left"_s));
}

// A preset whose streams cannot all start fails as a whole, with its reason:
// its files and the streams it did start are gone, and the preset before it is
// left running. The next preset that loads replaces that one, and only that one.
TEST_F(StreamingPresetTest, FailedSetupKeepsPreviousPreset) {
  ASSERT_EQ(
      loadPreset(
          u"first"_s,
          streamLayout(
              {{u"plot1"_s, fileCurve(u"first.mock"_s) + streamCurve(u"first/data"_s, u"first"_s)}},
              {{u"first"_s, uR"({"topic":"first/data"})"_s}}, {u"first.mock"_s}),
          {u"first.mock"_s}),
      u"ok"_s);
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 2; }));
  // A stream no preset started survives every preset load.
  QString error;
  PJ::layout_xml::StreamingSourceRef unowned;
  unowned.id = u"mine"_s;
  unowned.plugin_id = QString::fromLatin1(kPluginId);
  unowned.plugin_config_json = uR"({"topic":"mine/data"})"_s;
  const PJ::DatasetId mine =
      PresetTestPeer::streams(*window_).startFromLayout(unowned, unowned.plugin_config_json, error);
  ASSERT_NE(mine, 0U) << error.toStdString();
  // The user paused on the stream they follow, at its first sample: a failed preset must leave that as it is. The
  // first sample, because the range only grows past it, so no later range update can clamp the cursor and move
  // the baseline.
  PJ::PlaybackEngine& playback = PresetTestPeer::session(*window_).playbackEngine();
  ASSERT_EQ(PresetTestPeer::followedStream(*window_), mine);
  ASSERT_TRUE(pumpUntil([&] { return sessionManager().datasetDisplayRange(mine).has_value(); }));
  playback.pause();
  const PJ::DisplayRange mine_range = *sessionManager().datasetDisplayRange(mine);
  playback.setRangeAndCurrentTime(mine_range, mine_range.min);
  const double paused_at = playback.currentTime().value;
  ASSERT_EQ(paused_at, mine_range.min.value);

  const QStringList files_before = fileSources();
  const QStringList keys_before = PresetTestPeer::curveKeys(*window_);
  const QHash<QString, PJ::DatasetId> sessions_before = streamSessions();
  ASSERT_EQ(sessions_before.size(), 2);
  ASSERT_EQ(sessions_before.value(u"mine"_s), mine);
  const QString good = uR"({"topic":"next/data"})"_s;
  struct Case {
    QString name;
    QList<Stream> streams;
    QString reason;
    QString extra_curves = {};
  };
  for (const Case& failing : QList<Case>{
           // The plugin refuses the saved configuration: nothing is substituted.
           {u"rejected"_s, {{u"s"_s, uR"({"reject":true})"_s}}, u"stream"_s},
           // The second stream fails to start after the first one started.
           {u"start"_s, {{u"s1"_s, good}, {u"s2"_s, uR"({"fail_start":true})"_s}}, u"stream"_s},
           // This build has no such plugin.
           {u"missing"_s, {{u"s"_s, good, {}, u"Missing Stream"_s, u"missing-stream"_s}}, u"stream"_s},
           // The page (the desktop has none) cannot fill in the deployment origin.
           {u"context"_s, {{u"s"_s, uR"({"url":"${deployment.ws_origin}/bridge"})"_s}}, u"stream-config"_s},
           // Two records share an id.
           {u"records"_s, {{u"s"_s, good}, {u"s"_s, good}}, u"stream-records"_s},
           // Everything starts, then the layout does not apply.
           {u"apply"_s, {{u"s"_s, good}}, u"apply-after-source-load"_s, fileCurve(u"next.mock"_s, u"absent"_s)},
       }) {
    const qsizetype requests_before = server_.requests.size();
    const QByteArray layout = streamLayout(
        {{u"plot1"_s, fileCurve(u"next.mock"_s) + streamCurve(u"next/data"_s, u"s"_s) + failing.extra_curves}},
        failing.streams, {u"next.mock"_s});
    EXPECT_EQ(loadPreset(failing.name, layout, {u"next.mock"_s}), failing.reason) << failing.name.toStdString();
    closeDialogs();
    pj_app_test::flushQueuedEvents();
    EXPECT_EQ(fileSources(), files_before) << failing.name.toStdString();
    EXPECT_EQ(PresetTestPeer::curveKeys(*window_), keys_before) << failing.name.toStdString();
    EXPECT_EQ(streamSessions(), sessions_before) << failing.name.toStdString();
    EXPECT_EQ(PresetTestPeer::followedStream(*window_), mine) << failing.name.toStdString();
    EXPECT_FALSE(playback.isPlaying()) << failing.name.toStdString();
    EXPECT_EQ(playback.currentTime().value, paused_at) << failing.name.toStdString();
    if (failing.reason != u"stream"_s && failing.reason != u"apply-after-source-load"_s) {
      EXPECT_EQ(server_.requests.size(), requests_before + 1)
          << failing.name.toStdString() << ": refused before any source was fetched";
    }
  }

  ASSERT_EQ(
      loadPreset(
          u"next"_s,
          streamLayout(
              {{u"plot1"_s, fileCurve(u"next.mock"_s) + streamCurve(u"next/data"_s, u"next"_s)}}, {{u"next"_s, good}},
              {u"next.mock"_s}),
          {u"next.mock"_s}),
      u"ok"_s);
  const QHash<QString, PJ::DatasetId> sessions = streamSessions();
  EXPECT_EQ(QSet<QString>(sessions.keyBegin(), sessions.keyEnd()), (QSet<QString>{u"mine"_s, u"next"_s}));
  EXPECT_EQ(sessions.value(u"mine"_s), mine);
  const QStringList files = fileSources();
  ASSERT_EQ(files.size(), 1);
  EXPECT_FALSE(files_before.contains(files.front()));
}

// A stream-only preset (the browser's live samples): presets whose stream cannot start leave
// the running preset's streams alone; the next one that loads stops and removes both.
TEST_F(StreamingPresetTest, StreamOnlyPresetReplacesThePreviousStreams) {
  ASSERT_EQ(
      loadPreset(
          u"live"_s,
          streamLayout(
              {{u"plot_a"_s, streamCurve(u"a/data"_s, u"a"_s)}, {u"plot_b"_s, streamCurve(u"b/data"_s, u"b"_s)}},
              {{u"a"_s, uR"({"topic":"a/data"})"_s}, {u"b"_s, uR"({"topic":"b/data"})"_s}})),
      u"ok"_s);
  const QHash<QString, PJ::DatasetId> live = streamSessions();
  ASSERT_EQ(live.size(), 2);

  const QString next = uR"({"topic":"next/data"})"_s;
  const QList<Plot> next_plot{{u"plot_c"_s, streamCurve(u"next/data"_s, u"c"_s)}};
  EXPECT_EQ(
      loadPreset(u"missing"_s, streamLayout(next_plot, {{u"c"_s, next, {}, u"Missing Stream"_s, u"missing-stream"_s}})),
      u"stream"_s);
  closeDialogs();
  EXPECT_EQ(
      loadPreset(u"typo"_s, streamLayout(next_plot, {{u"c"_s, uR"({"url":"${deployment.wsorigin}"})"_s}})),
      u"stream-config"_s);
  closeDialogs();
  pj_app_test::flushQueuedEvents();
  EXPECT_EQ(streamSessions(), live);

  QSignalSpy stopped(&PresetTestPeer::streams(*window_), &PJ::StreamingSourceManager::streamStopped);
  ASSERT_EQ(loadPreset(u"next"_s, streamLayout(next_plot, {{u"c"_s, next}})), u"ok"_s);
  QSet<PJ::DatasetId> stopped_ids;
  for (const QList<QVariant>& arguments : stopped) {
    stopped_ids.insert(arguments.at(0).value<PJ::DatasetId>());
  }
  EXPECT_EQ(stopped_ids, (QSet<PJ::DatasetId>{live.value(u"a"_s), live.value(u"b"_s)}));
  const QHash<QString, PJ::DatasetId> sessions = streamSessions();
  EXPECT_EQ(QSet<QString>(sessions.keyBegin(), sessions.keyEnd()), QSet<QString>{u"c"_s});
  for (const auto& [dataset_id, unused_name] : PresetTestPeer::session(*window_).catalogModel().datasets()) {
    (void)unused_name;
    EXPECT_FALSE(dataset_id == live.value(u"a"_s) || dataset_id == live.value(u"b"_s)) << "a replaced stream's dataset";
  }
}

// A stream that ends while streaming is paused leaves its paused rows waiting for the resume, and no
// session. Removing its dataset takes those rows too: the resume merges nothing at all, for any
// stream, while the paused buffer holds rows of a dataset the session no longer has.
TEST_F(StreamingPresetTest, RemovingADatasetDropsThePausedRowsOfItsEndedStream) {
  const QString end_file = probe_dir_.filePath(u"end"_s);
  ASSERT_EQ(
      loadPreset(
          u"live"_s, streamLayout(
                         {{u"plot1"_s, streamCurve(u"robot/data"_s, u"robot"_s)}},
                         {{u"robot"_s, uR"({"topic":"robot/data","end_file":"%1"})"_s.arg(end_file)}})),
      u"ok"_s);
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  const PJ::DatasetId dataset = streamSessions().value(u"robot"_s);
  ASSERT_NE(dataset, 0U);

  streams.onPauseToggled(true);
  PJ::DataEngine& paused = streams.secondaryEngineForTests();
  const auto paused_rows = [&] { return datasetRowCount(paused, dataset); };
  ASSERT_TRUE(pumpUntil([&] { return paused_rows() > 0; }));
  QSignalSpy stopped(&streams, &PJ::StreamingSourceManager::streamStopped);
  {
    QFile end(end_file);
    ASSERT_TRUE(end.open(QIODevice::WriteOnly));
  }
  ASSERT_TRUE(pumpUntil([&] { return !stopped.isEmpty(); }));
  ASSERT_GT(paused_rows(), 0U) << "the ended stream's paused rows should wait for the resume";

  window_->removeDatasets({dataset});
  const auto merged = paused.flushTo(sessionManager().dataEngine());
  EXPECT_TRUE(merged.has_value()) << merged.error();
}

// Stopping a paused stream drops its paused rows on every path: a stop the host requests without waiting (an agent's
// job_kill) ends like stop_stream's joined stop: its end empties the paused buffer of it. Only a stream that ends by
// itself leaves its paused rows for the resume.
TEST_F(StreamingPresetTest, ARequestedStopOfAPausedStreamDropsItsPausedRows) {
  ASSERT_EQ(
      loadPreset(
          u"live"_s, streamLayout(
                         {{u"plot1"_s, streamCurve(u"robot/data"_s, u"robot"_s)}},
                         {{u"robot"_s, uR"({"topic":"robot/data"})"_s}})),
      u"ok"_s);
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  const PJ::DatasetId dataset = streamSessions().value(u"robot"_s);
  ASSERT_NE(dataset, 0U);

  streams.onPauseToggled(true);
  PJ::DataEngine& paused = streams.secondaryEngineForTests();
  ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(paused, dataset) > 0; }));
  // TF the stream delivered during the pause, through the ingest tap as its push thread would (desktop builds with
  // Scene3D own a TransformService).
  PJ::TransformService* const transforms = sessionManager().transformService();
  if (transforms != nullptr) {
    const auto metadata =
        PJ::sdk::ObjectTopicMetadataBuilder().builtinObjectType(PJ::sdk::BuiltinObjectType::kFrameTransforms).build();
    ASSERT_TRUE(metadata.has_value());
    const auto tf_topic = sessionManager().objectStore().registerTopic(
        {.dataset_id = dataset, .topic_name = "/tf", .metadata_json = *metadata});
    ASSERT_TRUE(tf_topic.has_value()) << tf_topic.error();
    PJ::sdk::FrameTransforms message;
    message.transforms.push_back(
        {.timestamp_ns = 100, .parent_frame_id = "world", .child_frame_id = "base", .translation = {}, .rotation = {}});
    auto bytes = PJ::serializeBuiltinObject(PJ::sdk::BuiltinObject(message));
    ASSERT_TRUE(bytes.has_value()) << bytes.error();
    ASSERT_TRUE(
        sessionManager().ingestTaps().invoke(
            PJ::sdk::BuiltinObjectType::kFrameTransforms, *tf_topic, dataset, 100,
            PJ::sdk::makePayloadView(std::move(*bytes))));
  }
  QSignalSpy stopped(&streams, &PJ::StreamingSourceManager::streamStopped);
  ASSERT_TRUE(streams.requestStopDataset(dataset, u"stopped by the test"_s));
  ASSERT_TRUE(pumpUntil([&] { return !stopped.isEmpty(); }));
  EXPECT_EQ(datasetRowCount(paused, dataset), 0U) << "a stopped paused stream kept its paused rows";
  if (transforms != nullptr) {
    streams.onPauseToggled(false);
    EXPECT_FALSE(transforms->transformBuffer(dataset)
                     ->tryLookupTransform(
                         "world", "base", pj::tf::TimePoint{std::chrono::nanoseconds(100)}, pj::tf::Clock::kHeader)
                     .has_value())
        << "a stopped paused stream's TF came back at the resume";
  }
}

// A stream that ends while streaming is paused leaves its paused rows and no session. The resume merges them with the
// catch-up a running stream's rows get, announced as the stream's last live tick would have been: the announcement
// names its topics, so its plots redraw, and is live, so follow-live consumers (the TF drain among them) take the rows
// in. With no stream left running, the timeline then covers the merged rows.
TEST_F(StreamingPresetTest, ResumeAnnouncesTheRowsOfAStreamThatEndedWhilePaused) {
  const QString end_file = probe_dir_.filePath(u"end"_s);
  ASSERT_EQ(
      loadPreset(
          u"live"_s, streamLayout(
                         {{u"plot1"_s, streamCurve(u"robot/data"_s, u"robot"_s)}},
                         {{u"robot"_s, uR"({"topic":"robot/data","end_file":"%1"})"_s.arg(end_file)}})),
      u"ok"_s);
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  const PJ::DatasetId dataset = streamSessions().value(u"robot"_s);
  ASSERT_NE(dataset, 0U);

  streams.onPauseToggled(true);
  PJ::DataEngine& paused = streams.secondaryEngineForTests();
  ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(paused, dataset) > 0; }));
  QSignalSpy stopped(&streams, &PJ::StreamingSourceManager::streamStopped);
  {
    QFile end(end_file);
    ASSERT_TRUE(end.open(QIODevice::WriteOnly));
  }
  ASSERT_TRUE(pumpUntil([&] { return !stopped.isEmpty(); }));
  QApplication::processEvents();  // an ingest tick queued before the end runs while still paused
  const std::vector<PJ::TopicId> topics = sessionManager().dataEngine().listTopics(dataset);
  ASSERT_FALSE(topics.empty());
  std::vector<std::pair<QVector<PJ::TopicId>, bool>> announcements;
  QObject receiver;  // after `announcements`: destroyed first, so no emission reaches a dead vector
  QObject::connect(
      &sessionManager(), &PJ::SessionManager::samplesIngested, &receiver,
      [&announcements](const QVector<PJ::TopicId>& ids, bool live) { announcements.emplace_back(ids, live); });

  streams.onPauseToggled(false);
  EXPECT_EQ(datasetRowCount(paused, dataset), 0U) << "the paused rows did not merge";
  const auto names_every_topic = [&topics](const auto& announcement) {
    return std::ranges::all_of(topics, [&](PJ::TopicId id) { return announcement.first.contains(id); });
  };
  const auto announced = std::ranges::find_if(announcements, names_every_topic);
  ASSERT_NE(announced, announcements.end()) << "the resume did not announce the ended stream's merged rows";
  EXPECT_TRUE(announced->second) << "announced as not live: follow-live consumers, the TF drain among them, skip it";
  const auto merged_range = sessionManager().datasetDisplayRange(dataset);
  ASSERT_TRUE(merged_range.has_value());
  EXPECT_GE(PresetTestPeer::session(*window_).playbackEngine().rangeMax().value, merged_range->max.value)
      << "the timeline stops short of the merged rows";
}

// The rows a stream adds at its end (a poll's sample before the poll fails, a sample the plugin writes as it stops)
// land with the final flush, after the last ingest tick. They are announced too, or a plot, a filter and a marker rule
// stop at the rows before them.
class StreamEndAnnouncementTest : public StreamingPresetTest {
 protected:
  // Starts the stream with `config` and waits for its first rows; records, at each announcement naming one of its
  // topics, the rows its dataset holds, and at streamStopped what was announced by then and what is stored. Read at
  // streamStopped: a worker tick queued before the end can still run after it and announce the final rows late.
  void startStream(const QString& config) {
    ASSERT_EQ(
        loadPreset(
            u"live"_s, streamLayout({{u"plot1"_s, streamCurve(u"robot/data"_s, u"robot"_s)}}, {{u"robot"_s, config}})),
        u"ok"_s);
    dataset_ = streamSessions().value(u"robot"_s);
    ASSERT_NE(dataset_, 0U);
    ASSERT_TRUE(pumpUntil([&] { return storedRows() > 0; }));
    QObject::connect(
        &sessionManager(), &PJ::SessionManager::samplesIngested, &receiver_, [this](const QVector<PJ::TopicId>& ids) {
          const std::vector<PJ::TopicId> topics = sessionManager().dataEngine().listTopics(dataset_);
          if (std::ranges::any_of(topics, [&ids](PJ::TopicId id) { return ids.contains(id); })) {
            announced_rows_ = storedRows();
          }
        });
    QObject::connect(
        &PresetTestPeer::streams(*window_), &PJ::StreamingSourceManager::streamStopped, &receiver_,
        [this] { at_stop_ = {announced_rows_, storedRows()}; });
  }

  void TearDown() override {
    QObject::disconnect(&sessionManager(), nullptr, &receiver_, nullptr);  // the window's teardown emits too
    QObject::disconnect(&PresetTestPeer::streams(*window_), nullptr, &receiver_, nullptr);
    StreamingPresetTest::TearDown();
  }

  [[nodiscard]] uint64_t storedRows() const {
    return datasetRowCount(sessionManager().dataEngine(), dataset_);
  }

  QString endFile() const {
    return probe_dir_.filePath(u"end"_s);
  }

  void createEndFile() const {
    QFile end(endFile());
    ASSERT_TRUE(end.open(QIODevice::WriteOnly));
  }

  PJ::DatasetId dataset_ = 0;
  uint64_t announced_rows_ = 0;
  std::optional<std::pair<uint64_t, uint64_t>> at_stop_;  // {announced, stored} when streamStopped fired
  QObject receiver_;  // declared last: destroyed first, so no emission reaches a dead member
};

TEST_F(StreamEndAnnouncementTest, TheSampleOfAPollThatFailsIsAnnounced) {
  startStream(uR"({"topic":"robot/data","error_file":"%1"})"_s.arg(endFile()));
  pj_app_test::ModalAnswerer dismiss(10);  // "The stream failed"
  dismiss.every(pj_app_test::messageBoxWithButton({u"OK"_s}), [](QWidget* box) {
    (void)pj_app_test::clickMessageBoxButton(box, {u"OK"_s});
  });
  createEndFile();
  ASSERT_TRUE(pumpUntil([&] { return at_stop_.has_value(); }));
  EXPECT_EQ(at_stop_->first, at_stop_->second) << "the failing poll's sample is stored but not announced";
}

TEST_F(StreamEndAnnouncementTest, TheSampleAPluginWritesAsItsStreamEndsIsAnnounced) {
  startStream(uR"({"topic":"robot/data","end_file":"%1","sample_on_stop":true})"_s.arg(endFile()));
  createEndFile();
  ASSERT_TRUE(pumpUntil([&] { return at_stop_.has_value(); }));
  EXPECT_EQ(at_stop_->first, at_stop_->second) << "the sample written in stop() is stored but not announced";
}

TEST_F(StreamEndAnnouncementTest, TheSampleAPluginWritesAsItIsStoppedAndWaitedForIsAnnounced) {
  startStream(uR"({"topic":"robot/data","sample_on_stop":true})"_s);
  ASSERT_TRUE(PresetTestPeer::streams(*window_).stopDatasetAndWait(dataset_, u"stopped by the test"_s));
  ASSERT_TRUE(at_stop_.has_value());
  EXPECT_EQ(at_stop_->first, at_stop_->second) << "the sample written in stop() is stored but not announced";
}

namespace {

// Starts the test stream `id` from a layout record, on `topic` and with `extra` added to its configuration.
PJ::DatasetId startStream(PJ::StreamingSourceManager& streams, const QString& id, const QString& extra = {}) {
  PJ::layout_xml::StreamingSourceRef source;
  source.id = id;
  source.plugin_id = QString::fromLatin1(kPluginId);
  source.plugin_config_json = uR"({"topic":"%1/data"%2})"_s.arg(id, extra);
  QString error;
  const PJ::DatasetId dataset = streams.startFromLayout(source, source.plugin_config_json, error);
  EXPECT_NE(dataset, 0U) << error.toStdString();
  return dataset;
}

}  // namespace

// A stream that ends on its own while paused leaves its paused rows in the pause buffer, under its dataset's id, until
// the resume merges them. Whatever removes that dataset drops them too: kept, the resume's merge finds no destination
// for them and fails as a whole, for every stream. "Remove all" also releases the Pause button, as a restart would.
class StreamingPauseBufferTest : public StreamingPresetTest {
 protected:
  [[nodiscard]] QPushButton* pauseButton() const {
    return window_->findChild<QPushButton*>(u"buttonStreamingPause"_s);
  }

  // Starts the stream "robot", pauses with the Pause button, and ends the stream once it has paused rows.
  void endAStreamWhilePaused() {
    const QString end_file = probe_dir_.filePath(u"end"_s);
    ASSERT_EQ(
        loadPreset(
            u"live"_s, streamLayout(
                           {{u"plot1"_s, streamCurve(u"robot/data"_s, u"robot"_s)}},
                           {{u"robot"_s, uR"({"topic":"robot/data","end_file":"%1"})"_s.arg(end_file)}})),
        u"ok"_s);
    PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
    ended_ = streamSessions().value(u"robot"_s);
    ASSERT_NE(ended_, 0U);
    ASSERT_NE(pauseButton(), nullptr);
    pauseButton()->click();
    ASSERT_TRUE(pauseButton()->isChecked());
    PJ::DataEngine& paused = streams.secondaryEngineForTests();
    ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(paused, ended_) > 0; }));
    QSignalSpy stopped(&streams, &PJ::StreamingSourceManager::streamStopped);
    {
      QFile end(end_file);
      ASSERT_TRUE(end.open(QIODevice::WriteOnly));
    }
    ASSERT_TRUE(pumpUntil([&] { return !stopped.isEmpty(); }));
  }

  // Starts the stream "next" while not paused, pauses once it has data, and resumes once it has paused rows: they must
  // merge.
  void expectTheNextPauseResumes() {
    ASSERT_FALSE(pauseButton()->isChecked()) << "streaming is still paused";
    PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
    const PJ::DatasetId next = startStream(streams, u"next"_s);
    ASSERT_NE(next, 0U);
    PJ::DataEngine& primary = PresetTestPeer::session(*window_).sessionManager().dataEngine();
    ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(primary, next) > 0; }));
    pauseButton()->click();
    PJ::DataEngine& paused = streams.secondaryEngineForTests();
    ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(paused, next) > 0; }));
    pauseButton()->click();
    EXPECT_EQ(datasetRowCount(paused, next), 0U) << "the resume merged nothing";
  }

  PJ::DatasetId ended_ = 0;
};

TEST_F(StreamingPauseBufferTest, RemoveAllDatasetsDropsThePausedRowsOfAnEndedStream) {
  ASSERT_NO_FATAL_FAILURE(endAStreamWhilePaused());
  auto* panel = window_->findChild<PJ::CurveListPanel*>(u"curveListPanel"_s);
  ASSERT_NE(panel, nullptr);

  pj_app_test::removeAllFromTheMenu(*panel);
  PJ::expectWhatARestartLeaves(*window_);
  expectTheNextPauseResumes();
}

// The file starts before the stream, so it anchors the merge and the stream's dataset id goes.
TEST_F(StreamingPauseBufferTest, AMergeThatConsumesAStreamEndedWhilePausedDropsItsPausedRows) {
  ASSERT_NO_FATAL_FAILURE(endAStreamWhilePaused());
  PJ::AppSession& app = PresetTestPeer::session(*window_);
  const PJ::DatasetId file = pj_test::createDataset(app, "early.csv");
  ASSERT_NE(file, 0U);
  ASSERT_NE(pj_test::addScalarTopic(app, file, "/speed"), 0U);

  ASSERT_EQ(app.mergeDatasets({file, ended_}), file);
  const std::vector<PJ::DatasetId> paused = PresetTestPeer::streams(*window_).secondaryEngineForTests().listDatasets();
  EXPECT_EQ(std::ranges::find(paused, ended_), paused.end()) << "the merged stream's paused rows outlived its dataset";
  pauseButton()->click();
  expectTheNextPauseResumes();
}

// The newest stream is the one followed live. When it stops while an older one still runs,
// the older one is followed: playback keeps playing and the cursor jumps to its tip.
TEST_F(StreamingPresetTest, StoppingTheFollowedStreamFollowsAnotherOneStillRunning) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  const auto tip = [&](PJ::DatasetId dataset) {
    const auto range = sessionManager().datasetDisplayRange(dataset);
    return range.has_value() ? range->max.value : 0.0;
  };
  const PJ::DatasetId older = startStream(streams, u"older"_s);
  ASSERT_TRUE(pumpUntil([&] { return sessionManager().datasetDisplayRange(older).has_value(); }));
  // The newer stream publishes nothing, so while it is followed the transport stays where the older one left it.
  const PJ::DatasetId newer =
      startStream(streams, u"newer"_s, uR"(,"gate_file":"%1")"_s.arg(probe_dir_.filePath(u"never"_s)));
  ASSERT_NE(older, 0U);
  ASSERT_NE(newer, 0U);
  ASSERT_EQ(PresetTestPeer::followedStream(*window_), newer);
  PJ::PlaybackEngine& playback = PresetTestPeer::session(*window_).playbackEngine();
  ASSERT_TRUE(playback.isPlaying());
  const double tip_when_newer_started = tip(older);
  ASSERT_TRUE(pumpUntil([&] { return tip(older) > tip_when_newer_started; }));
  const double tip_before_stop = tip(older);

  ASSERT_TRUE(streams.stopDatasetAndWait(newer, u"test"_s));
  EXPECT_EQ(PresetTestPeer::followedStream(*window_), older);
  EXPECT_EQ(PresetTestPeer::session(*window_).activeStreamingDataset(), older);
  EXPECT_GE(playback.currentTime().value, tip_before_stop) << "the cursor should land on the older stream's tip";
  EXPECT_TRUE(pumpUntil([&] { return playback.currentTime().value > tip_before_stop; }));
  EXPECT_TRUE(playback.isPlaying());
}

// Live-follow goes back to the stream that launched last, not to the highest dataset id: an
// interactive start owns its dataset from the moment its dialog opens.
TEST_F(StreamingPresetTest, StoppingTheFollowedStreamFollowsTheLastOneLaunched) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  qputenv("PJ_LAYOUT_STREAM_DIALOG_CONFIG", R"({"topic":"x/data"})");
  streams.onStartRequested(QString::fromLatin1(kPluginId));
  ASSERT_TRUE(streams.hasPendingStart());
  const PJ::DatasetId y = startStream(streams, u"y"_s);
  ASSERT_NE(y, 0U);
  QDialog* dialog = nullptr;
  ASSERT_TRUE(pumpUntil([&] {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
      if (auto* found = qobject_cast<QDialog*>(widget); found != nullptr && found->isModal() && found->isVisible()) {
        dialog = found;
      }
    }
    return dialog != nullptr;
  }));
  dialog->accept();
  ASSERT_TRUE(pumpUntil([&] { return !streams.hasPendingStart(); }));
  qunsetenv("PJ_LAYOUT_STREAM_DIALOG_CONFIG");
  const PJ::DatasetId x = PresetTestPeer::followedStream(*window_);
  ASSERT_NE(x, y);
  ASSERT_LT(x, y) << "the dialog start owns the older dataset";
  const PJ::DatasetId z = startStream(streams, u"z"_s);
  ASSERT_EQ(PresetTestPeer::followedStream(*window_), z);
  ASSERT_TRUE(pumpUntil([&] {
    return sessionManager().datasetDisplayRange(x).has_value() && sessionManager().datasetDisplayRange(y).has_value();
  }));

  ASSERT_TRUE(streams.stopDatasetAndWait(z, u"test"_s));
  EXPECT_EQ(PresetTestPeer::followedStream(*window_), x);
}

// A running stream that has published nothing has no live edge to follow: live-follow ends,
// so playback runs to the end of what it shows and pauses, instead of holding a frozen cursor.
TEST_F(StreamingPresetTest, StoppingTheFollowedStreamSkipsAStreamWithNoData) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  const PJ::DatasetId silent =
      startStream(streams, u"silent"_s, uR"(,"gate_file":"%1")"_s.arg(probe_dir_.filePath(u"never"_s)));
  const PJ::DatasetId live = startStream(streams, u"live"_s);
  ASSERT_NE(silent, 0U);
  ASSERT_NE(live, 0U);
  ASSERT_TRUE(pumpUntil([&] { return sessionManager().datasetDisplayRange(live).has_value(); }));

  ASSERT_TRUE(streams.stopDatasetAndWait(live, u"test"_s));
  EXPECT_EQ(PresetTestPeer::followedStream(*window_), 0U);
  EXPECT_EQ(PresetTestPeer::session(*window_).activeStreamingDataset(), 0U);
  EXPECT_TRUE(pumpUntil([&] { return !PresetTestPeer::session(*window_).playbackEngine().isPlaying(); }));
}

namespace {

[[nodiscard]] PJ::RealSlider* timeSlider(PJ::MainWindow& window) {
  return window.findChild<PJ::RealSlider*>(u"timeSlider"_s);
}

}  // namespace

// The Streaming panel's Pause freezes the views on the retained window, so the slider scrubs that window, as a
// paused playback does; the resume follows the live edge again.
TEST_F(StreamingPresetTest, PausingTheStreamUnlocksScrubbingAndResumeFollowsLive) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  PJ::PlaybackEngine& playback = PresetTestPeer::session(*window_).playbackEngine();
  const PJ::DatasetId dataset = startStream(streams, u"robot"_s);
  ASSERT_NE(dataset, 0U);
  ASSERT_TRUE(pumpUntil([&] { return playback.rangeMax().value > playback.rangeMin().value; }));
  PJ::RealSlider* slider = timeSlider(*window_);
  auto* pause = window_->findChild<QPushButton*>(u"buttonStreamingPause"_s);
  ASSERT_NE(slider, nullptr);
  ASSERT_NE(pause, nullptr);
  ASSERT_TRUE(playback.isPlaying());
  ASSERT_FALSE(slider->isEnabled()) << "following live locks the slider";

  pause->click();
  ASSERT_TRUE(pause->isChecked());
  EXPECT_FALSE(playback.isPlaying());
  EXPECT_TRUE(slider->isEnabled());
  const double frozen_tip = playback.rangeMax().value;
  slider->triggerAction(QAbstractSlider::SliderToMinimum);
  const double scrubbed = playback.currentTime().value;
  EXPECT_LT(scrubbed, frozen_tip) << "the scrub must move the cursor back";
  ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(streams.secondaryEngineForTests(), dataset) > 0; }));
  EXPECT_DOUBLE_EQ(playback.currentTime().value, scrubbed) << "paused rows must not move the cursor";

  pause->click();
  ASSERT_FALSE(pause->isChecked());
  EXPECT_TRUE(playback.isPlaying());
  EXPECT_FALSE(slider->isEnabled());
  EXPECT_GT(playback.currentTime().value, frozen_tip) << "the resume lands on the merged live edge";
}

// A stream started while streaming is paused writes into the pause buffer: it must not lock the slider either.
TEST_F(StreamingPresetTest, AStreamStartedWhilePausedLeavesScrubbingUnlocked) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  PJ::PlaybackEngine& playback = PresetTestPeer::session(*window_).playbackEngine();
  const PJ::DatasetId first = startStream(streams, u"first"_s);
  ASSERT_NE(first, 0U);
  ASSERT_TRUE(pumpUntil([&] { return playback.rangeMax().value > playback.rangeMin().value; }));
  auto* pause = window_->findChild<QPushButton*>(u"buttonStreamingPause"_s);
  ASSERT_NE(pause, nullptr);
  pause->click();
  ASSERT_FALSE(playback.isPlaying());

  const PJ::DatasetId second = startStream(streams, u"second"_s);
  ASSERT_NE(second, 0U);
  EXPECT_FALSE(playback.isPlaying());
  EXPECT_TRUE(timeSlider(*window_)->isEnabled());

  pause->click();
  EXPECT_TRUE(playback.isPlaying()) << "the resume follows live";
}

// Resume follows live only while a stream runs: with every stream ended during the pause, playback stays paused.
TEST_F(StreamingPresetTest, ResumeAfterEveryStreamEndedLeavesPlaybackPaused) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  PJ::PlaybackEngine& playback = PresetTestPeer::session(*window_).playbackEngine();
  const PJ::DatasetId dataset = startStream(streams, u"robot"_s);
  ASSERT_NE(dataset, 0U);
  ASSERT_TRUE(pumpUntil([&] { return playback.rangeMax().value > playback.rangeMin().value; }));
  auto* pause = window_->findChild<QPushButton*>(u"buttonStreamingPause"_s);
  ASSERT_NE(pause, nullptr);
  pause->click();
  ASSERT_TRUE(streams.stopDatasetAndWait(dataset, u"test"_s));

  pause->click();
  EXPECT_FALSE(playback.isPlaying());
}

// The Pause button stays enabled with no stream running: pausing streaming then must leave a file's playback alone.
TEST_F(StreamingPresetTest, PausingStreamingWithNoStreamKeepsFilePlaybackPlaying) {
  PJ::AppSession& app = PresetTestPeer::session(*window_);
  const PJ::DatasetId file = pj_test::createDataset(app, "run.csv");
  ASSERT_NE(file, 0U);
  ASSERT_NE(pj_test::addScalarTopic(app, file, "/speed", /*first_ts=*/0, /*second_ts=*/10'000'000'000), 0U);
  ASSERT_TRUE(app.seedPlaybackFromSession());
  PJ::PlaybackEngine& playback = app.playbackEngine();
  playback.play();
  ASSERT_TRUE(playback.isPlaying());
  auto* pause = window_->findChild<QPushButton*>(u"buttonStreamingPause"_s);
  ASSERT_NE(pause, nullptr);

  pause->click();
  ASSERT_TRUE(pause->isChecked());
  EXPECT_TRUE(playback.isPlaying()) << "a streaming pause paused the file's playback";

  pause->click();
  EXPECT_TRUE(playback.isPlaying());
}

// A sample stamped before the newest live one (a late arrival) can reach a paused stream.
// The resume still merges every paused row into the live engine, and so does the next one.
TEST_F(StreamingPresetTest, ResumeMergesPausedRowsThatArriveLate) {
  const QString late_file = probe_dir_.filePath(u"late"_s);
  ASSERT_EQ(
      loadPreset(
          u"late"_s, streamLayout(
                         {{u"plot1"_s, streamCurve(u"robot/data"_s, u"robot"_s)}},
                         {{u"robot"_s, uR"({"topic":"robot/data","late_file":"%1"})"_s.arg(late_file)}})),
      u"ok"_s);
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  const PJ::DatasetId dataset = streamSessions().value(u"robot"_s);
  ASSERT_NE(dataset, 0U);
  PJ::DataEngine& live = sessionManager().dataEngine();
  PJ::DataEngine& paused = streams.secondaryEngineForTests();
  const auto rows = [dataset](PJ::DataEngine& engine) { return datasetRowCount(engine, dataset); };
  const auto has_late_row = [dataset](PJ::DataEngine& engine) {
    constexpr PJ::Timestamp kLateStamp = 1'000'000'000;  // the mock stream's kStampBase
    PJ::DataReader reader(engine);
    for (const PJ::TopicId topic : engine.listTopics(dataset)) {
      const auto row = reader.latestAt(PJ::QueryPoint{.topic_id = topic, .t = kLateStamp});
      if (row.has_value() && row->has_value()) {
        return true;
      }
    }
    return false;
  };
  ASSERT_TRUE(pumpUntil([&] { return rows(live) > 0; }));

  streams.onPauseToggled(true);
  {
    QFile late(late_file);
    ASSERT_TRUE(late.open(QIODevice::WriteOnly));
  }
  ASSERT_TRUE(pumpUntil([&] { return has_late_row(paused) && rows(paused) > 1; }));
  streams.onPauseToggled(false);
  EXPECT_EQ(rows(paused), 0U) << "the paused rows did not reach the live engine";
  EXPECT_TRUE(has_late_row(live));

  streams.onPauseToggled(true);
  const uint64_t left_behind = rows(paused);
  ASSERT_TRUE(pumpUntil([&] { return rows(paused) > left_behind; }));
  streams.onPauseToggled(false);
  EXPECT_EQ(rows(paused), 0U) << "the next resume did not reach the live engine either";
}

// Topics that arrive after the layout applied bind to the stream their curve
// names, never to another stream that publishes the same topic first.
TEST_F(StreamingPresetTest, LateTopicsBindToCorrectSource) {
  // Each stream publishes only once the test opens its gate, so the order is the test's, not the clock's.
  const QString left_gate = probe_dir_.filePath(u"left.gate"_s);
  const QString right_gate = probe_dir_.filePath(u"right.gate"_s);
  const auto open_gate = [](const QString& path) {
    QFile gate(path);
    ASSERT_TRUE(gate.open(QIODevice::WriteOnly));
  };
  const QByteArray layout = streamLayout(
      {{u"plot_left"_s, streamCurve(u"late/data"_s, u"left"_s)},
       {u"plot_right"_s, streamCurve(u"late/data"_s, u"right"_s)}},
      {{u"left"_s, uR"({"topic":"late/data","gate_file":"%1"})"_s.arg(left_gate)},
       {u"right"_s, uR"({"topic":"late/data","gate_file":"%1"})"_s.arg(right_gate)}});
  ASSERT_EQ(loadPreset(u"late"_s, layout), u"ok"_s);
  PJ::PlotWidget* left_plot = PresetTestPeer::plot(*window_, u"plot_left"_s);
  PJ::PlotWidget* right_plot = PresetTestPeer::plot(*window_, u"plot_right"_s);
  ASSERT_NE(left_plot, nullptr);
  ASSERT_NE(right_plot, nullptr);
  // Nothing has arrived yet: both curves wait for their topics.
  EXPECT_TRUE(PresetTestPeer::curveKeys(*window_).isEmpty());
  EXPECT_EQ(left_plot->pendingCurveIntentCount(), 1U);
  EXPECT_EQ(right_plot->pendingCurveIntentCount(), 1U);

  const QHash<QString, PJ::DatasetId> sessions = streamSessions();
  ASSERT_EQ(sessions.size(), 2);
  open_gate(left_gate);
  ASSERT_TRUE(pumpUntil([&] { return !left_plot->curveList().empty(); }));
  EXPECT_EQ(plotDatasets(u"plot_left"_s), std::vector<PJ::DatasetId>{sessions.value(u"left"_s)});
  // More of the left stream's ticks: each one is a chance to bind the right curve to it.
  static_cast<void>(pumpUntil([] { return false; }, 300));
  EXPECT_TRUE(right_plot->curveList().empty()) << "the right curve must wait for its own stream";
  open_gate(right_gate);
  ASSERT_TRUE(pumpUntil([&] { return !right_plot->curveList().empty(); }));
  EXPECT_EQ(plotDatasets(u"plot_right"_s), std::vector<PJ::DatasetId>{sessions.value(u"right"_s)});
  EXPECT_EQ(plotDatasets(u"plot_left"_s), std::vector<PJ::DatasetId>{sessions.value(u"left"_s)});
}

// A layout file the desktop opens (File → Load Layout, or --layout) starts the streams it
// records, with no plugin dialog. Asked first when the user opens it; started as-is from
// the command line.
class DesktopStreamLayoutTest : public StreamingPresetTest {
 protected:
  // One plot drawing "robot/data" from the stream record "robot", started with `config`.
  static QByteArray robotLayout(const QString& config = uR"({"topic":"robot/data"})"_s) {
    return streamLayout({{u"plot1"_s, streamCurve(u"robot/data"_s, u"robot"_s)}}, {{u"robot"_s, config}});
  }

  // Writes `layout` to a file and opens it as --layout does (no prompt), or as File →
  // Load Layout does when `interactive`; returns whether it applied.
  bool openLayoutFile(const QByteArray& layout, bool interactive = false) {
    const QString path = probe_dir_.filePath(u"layout.pj4.xml"_s);
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(layout) != layout.size()) {
      return false;
    }
    file.close();
    return openLayoutPath(path, interactive);
  }

  // `layout` with a <left_panel_state> naming a `seconds` streaming buffer.
  static QByteArray withStreamingBuffer(QByteArray layout, int seconds) {
    return layout.replace(
        "</root>", uR"(<left_panel_state sources_tab="stream" streaming_buffer="%1"/></root>)"_s.arg(seconds).toUtf8());
  }

  [[nodiscard]] PJ::IntScrubber* bufferSpinBox() const {
    return window_->findChild<PJ::IntScrubber*>(u"streamingSpinBox"_s);
  }

  // As the user does: the value counts once editing finishes.
  void setUserBuffer(int seconds) {
    PJ::IntScrubber* spin = bufferSpinBox();
    ASSERT_NE(spin, nullptr);
    spin->setValue(seconds);
    emit spin->editingFinished();
  }

  bool openLayoutPath(const QString& path, bool interactive = false) {
    std::optional<bool> settled;
    const auto connection =
        QObject::connect(window_.get(), &PJ::MainWindow::layoutRestoreSettled, [&settled](bool ok) { settled = ok; });
    PresetTestPeer::loadLayoutFile(*window_, path, interactive);
    EXPECT_TRUE(pumpUntil([&settled] { return settled.has_value(); }));
    QObject::disconnect(connection);
    pj_app_test::flushQueuedEvents();
    return settled.value_or(false);
  }

  // Answers the next message box that has a button labelled `label` by clicking it, once `ready` (when given) holds,
  // and records the box's text in `asked`.
  void answerNextQuestion(const QString& label, QString* asked = nullptr, std::function<bool()> ready = {}) {
    answerer_.next(
        [label, ready = std::move(ready)](QWidget* modal) {
          return pj_app_test::messageBoxButton(modal, label) != nullptr && (!ready || ready());
        },
        [label, asked](QWidget* box) {
          if (asked != nullptr) {
            *asked = pj_app_test::messageBoxBody(box);
          }
          pj_app_test::clickMessageBoxButton(box, {label});
        });
  }

  // A <transform> "owner/<id>" that doubles the series `input` (a raw <input> element) names.
  static QString doublingTransform(const QString& id, const QString& input) {
    return uR"(<transform api_version="1" backend="luau" id="%1" owner_plugin="owner">%2<output name="robot/%1"/>)"
           uR"(<params><![CDATA[{}]]></params><script><![CDATA[-- pj-script: luau
return { id="%1", name="%1", output="same",
  create = function(p) return { calculate = function(t, v) return v * 2 end } end }
]]></script></transform>)"_s.arg(id, input);
  }

  // The robot layout with the transform "owner/doubled" of the stream's "robot/data" (of `inputs`, raw <input>
  // elements, when given), then `more_transforms`. The stream sends nothing until openGate().
  [[nodiscard]] QByteArray gatedTransformLayout(const QString& more_transforms = {}, const QString& inputs = {}) const {
    return robotLayout(uR"({"topic":"robot/data","gate_file":"%1"})"_s.arg(gatePath()))
        .replace(
            "</root>", uR"(<data_processors>%1%2</data_processors></root>)"_s
                           .arg(
                               doublingTransform(u"doubled"_s, inputs.isEmpty() ? streamInput(u"value"_s) : inputs),
                               more_transforms)
                           .toUtf8());
  }

  // The <input> naming `field` of the stream's "robot/data".
  static QString streamInput(const QString& field) {
    return uR"(<input name="robot/data/%1" topic="robot/data" field="%1" dataset_path="pj-stream://robot"/>)"_s.arg(
        field);
  }

  [[nodiscard]] QString gatePath() const {
    return probe_dir_.filePath(u"gate"_s);
  }

  void openGate() const {
    QFile gate(gatePath());
    ASSERT_TRUE(gate.open(QIODevice::WriteOnly));
  }

  [[nodiscard]] bool doubledIsLive() const {
    return PresetTestPeer::session(*window_).sessionManager().dataProcessorService().isTransformLive("owner/doubled");
  }

  // The node of the live transform "owner/doubled"; 0 when there is none.
  [[nodiscard]] PJ::NodeId doubledNode() const {
    const auto recipes = PresetTestPeer::session(*window_).sessionManager().dataProcessorService().transformRecipes();
    const auto doubled =
        std::find_if(recipes.begin(), recipes.end(), [](const auto& recipe) { return recipe.key == "owner/doubled"; });
    return doubled == recipes.end() ? PJ::NodeId{0} : doubled->node_id;
  }

  // Appends to `failures`, while `scope` lives, each derived restore failure reported, as "<level> <message>".
  void watchRestoreFailures(QObject& scope, QStringList& failures) const {
    QObject::connect(
        window_->diagnosticBridge(), &PJ::QtDiagnosticBridge::diagnosticReported, &scope,
        [&failures](int level, const QString&, const QString& id, const QString& message) {
          if (id.endsWith(u"-restore-failed"_s)) {
            failures.push_back(QString::number(level) + u" "_s + message);
          }
        });
  }

  // Opens `layout` from the app, where "owner/doubled" waits for the stream's topic and so is not asked about, then
  // opens the gate: once the topic is there and the transform still cannot be restored, it is reported in one
  // warning that gives the `reason`, and dropped, as "Continue without them" would have.
  void expectReportedOnceItsTopicArrives(const QByteArray& layout, const QString& reason) {
    QString asked;
    answerNextQuestion(u"Start streaming"_s);
    answerNextQuestion(u"Continue without them"_s, &asked);
    ASSERT_TRUE(openLayoutFile(layout, /*interactive=*/true));
    EXPECT_TRUE(asked.isEmpty()) << asked.toStdString();
    QStringList failures;
    QObject scope;
    watchRestoreFailures(scope, failures);

    openGate();
    ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
    EXPECT_TRUE(pumpUntil([&failures] { return !failures.isEmpty(); }));
    pj_app_test::flushQueuedEvents();
    ASSERT_EQ(failures.size(), 1) << failures.join(u"\n"_s).toStdString();
    EXPECT_TRUE(failures.front().startsWith(QString::number(static_cast<int>(PJ::DiagnosticLevel::kWarning))))
        << failures.front().toStdString();
    EXPECT_TRUE(failures.front().contains(u"owner/doubled"_s)) << failures.front().toStdString();
    EXPECT_TRUE(failures.front().contains(reason)) << failures.front().toStdString();
    EXPECT_FALSE(doubledIsLive());

    const QString saved_path = probe_dir_.filePath(u"saved.pj4.xml"_s);
    PresetTestPeer::saveLayoutFile(*window_, saved_path, /*include_data_source=*/true);
    QFile saved_file(saved_path);
    ASSERT_TRUE(saved_file.open(QIODevice::ReadOnly));
    const QByteArray saved = saved_file.readAll();
    EXPECT_FALSE(saved.contains(R"(id="doubled")")) << saved.toStdString();
  }

  // Declared in the derived fixture, so destroyed before the base's window_.
  pj_app_test::ModalAnswerer answerer_{10};
};

TEST_F(DesktopStreamLayoutTest, CommandLineLayoutStartsItsStreamsWithoutAsking) {
  const QString config = uR"({"topic":"robot/data"})"_s;
  int dialogs_seen = 0;
  QTimer dialog_watch;
  QObject::connect(&dialog_watch, &QTimer::timeout, [&dialogs_seen] { dialogs_seen += visibleDialogs(); });
  dialog_watch.start(10);
  ASSERT_TRUE(openLayoutFile(robotLayout(config)));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  dialog_watch.stop();
  EXPECT_EQ(dialogs_seen, 0);

  const QStringList probe = probeLines();
  ASSERT_GE(probe.size(), 2);
  EXPECT_EQ(probe.mid(0, 2), (QStringList{u"load "_s + config, u"start"_s}));
  const QHash<QString, PJ::DatasetId> sessions = streamSessions();
  ASSERT_EQ(sessions.keys(), QStringList{u"robot"_s});
  EXPECT_EQ(plotDatasets(u"plot1"_s), std::vector<PJ::DatasetId>{sessions.value(u"robot"_s)});
}

// Saving with "Bind to this data source" records the live stream and what is drawn from
// it; opening that file while the stream still runs binds to it instead of starting a
// second one, and opening it after the stream is gone starts it again.
TEST_F(DesktopStreamLayoutTest, SavedStreamLayoutRoundTrips) {
  const QString config = uR"({"topic":"robot/data","value":3})"_s;
  ASSERT_TRUE(openLayoutFile(robotLayout(config)));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  const PJ::DatasetId first = streamSessions().value(u"robot"_s);
  ASSERT_NE(first, 0U);

  const QString saved_path = probe_dir_.filePath(u"saved.pj4.xml"_s);
  PresetTestPeer::saveLayoutFile(*window_, saved_path, /*include_data_source=*/true);
  QFile saved_file(saved_path);
  ASSERT_TRUE(saved_file.open(QIODevice::ReadOnly));
  QDomDocument saved;
  ASSERT_TRUE(saved.setContent(saved_file.readAll()));
  EXPECT_EQ(saved.documentElement().attribute(u"pj4_version"_s), u"5"_s);
  QString error;
  const QList<PJ::layout_xml::StreamingSourceRef> records = PJ::layout_xml::extractStreamingSources(saved, &error);
  ASSERT_EQ(records.size(), 1) << error.toStdString();
  EXPECT_EQ(records[0].id, u"robot"_s);
  EXPECT_EQ(records[0].plugin_manifest_id, QString::fromLatin1(kManifestId));
  EXPECT_EQ(records[0].plugin_config_json, config);
  ASSERT_GT(saved.elementsByTagName(u"curve"_s).size(), 0);
  EXPECT_EQ(saved.elementsByTagName(u"curve"_s).at(0).toElement().attribute(u"dataset_path"_s), u"pj-stream://robot"_s);
  EXPECT_TRUE(saved.documentElement().firstChildElement(u"left_panel_state"_s).hasAttribute(u"streaming_buffer"_s))
      << "a stream-bound layout records the buffer its streams restart with";

  // Still streaming: the layout binds to the running session.
  ASSERT_TRUE(openLayoutPath(saved_path));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  EXPECT_EQ(probeLines().count(u"start"_s), 1);
  EXPECT_EQ(plotDatasets(u"plot1"_s), std::vector<PJ::DatasetId>{first});

  // Stopped: opening it starts the stream again from the saved configuration.
  PresetTestPeer::streams(*window_).stopAllAndWait(u"test"_s);
  pj_app_test::flushQueuedEvents();
  ASSERT_TRUE(openLayoutPath(saved_path));
  ASSERT_TRUE(pumpUntil([this] { return probeLines().count(u"start"_s) == 2; }));
  EXPECT_EQ(probeLines().filter(u"load "_s).last(), u"load "_s + config);
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  const PJ::DatasetId second = streamSessions().value(u"robot"_s);
  EXPECT_NE(second, 0U);
  EXPECT_EQ(plotDatasets(u"plot1"_s), std::vector<PJ::DatasetId>{second});
}

// A generic save ("Bind to this data source" off) records no stream.
TEST_F(DesktopStreamLayoutTest, GenericSaveRecordsNoStream) {
  ASSERT_TRUE(openLayoutFile(robotLayout()));
  const QString saved_path = probe_dir_.filePath(u"generic.pj4.xml"_s);
  PresetTestPeer::saveLayoutFile(*window_, saved_path, /*include_data_source=*/false);
  QFile saved_file(saved_path);
  ASSERT_TRUE(saved_file.open(QIODevice::ReadOnly));
  const QByteArray bytes = saved_file.readAll();
  EXPECT_FALSE(bytes.contains("streamInfo")) << bytes.toStdString();
  EXPECT_FALSE(bytes.contains("pj-stream://")) << bytes.toStdString();
  EXPECT_FALSE(bytes.contains("streaming_buffer")) << "only a stream-bound layout saves the buffer";
}

// A stream-bound layout's buffer never shrinks a running stream: the stream keeps its window and the spin box shows
// it. A wider buffer applies, even to the stream the layout itself just started.
TEST_F(DesktopStreamLayoutTest, StreamLayoutBufferNeverShrinksARunningStream) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  ASSERT_TRUE(openLayoutFile(withStreamingBuffer(robotLayout(), 20)));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  const PJ::DatasetId robot = streamSessions().value(u"robot"_s);
  ASSERT_NE(robot, 0U);
  EXPECT_EQ(streams.retentionSeconds(), 20);

  setUserBuffer(60);
  ASSERT_EQ(streams.retentionSeconds(), 60);
  ASSERT_TRUE(openLayoutFile(withStreamingBuffer(robotLayout(), 5)));
  EXPECT_EQ(streamSessions().value(u"robot"_s), robot) << "the layout binds to the running stream";
  streams.ingestTickForTests(robot);
  EXPECT_EQ(streams.retentionSeconds(), 60);
  EXPECT_EQ(bufferSpinBox()->value(), 60);
}

// With nothing streaming, a stream-bound layout's buffer applies, smaller or not. The file is loaded first, so the
// layout applies when its stream is declined.
TEST_F(DesktopStreamLayoutTest, StreamLayoutBufferAppliesWhenNothingRuns) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  QFile data(probe_dir_.filePath(u"data.mock"_s));
  ASSERT_TRUE(data.open(QIODevice::WriteOnly) && data.write("data.mock") > 0);
  data.close();
  const QList<Plot> plots = {{u"plot_file"_s, fileCurve(u"data.mock"_s)}};
  ASSERT_TRUE(openLayoutFile(streamLayout(plots, {}, {u"data.mock"_s})));
  setUserBuffer(60);

  answerNextQuestion(u"Load Layout only"_s);
  ASSERT_TRUE(openLayoutFile(
      withStreamingBuffer(streamLayout(plots, {{u"robot"_s, uR"({"topic":"robot/data"})"_s}}, {u"data.mock"_s}), 20),
      /*interactive=*/true));
  EXPECT_TRUE(streamSessions().isEmpty());
  EXPECT_EQ(streams.retentionSeconds(), 20);
  EXPECT_EQ(bufferSpinBox()->value(), 20);
}

// The stream a layout starts itself is not a running stream to protect: with nothing streaming before the load, a
// buffer smaller than the user's still applies.
TEST_F(DesktopStreamLayoutTest, StreamLayoutBufferBelowTheUserDefaultApplies) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  setUserBuffer(60);
  ASSERT_TRUE(openLayoutFile(withStreamingBuffer(robotLayout(), 20)));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  ASSERT_EQ(streamSessions().keys(), QStringList{u"robot"_s});
  EXPECT_EQ(streams.retentionSeconds(), 20);
  EXPECT_EQ(bufferSpinBox()->value(), 20);
}

// A layout without stream records leaves the buffer alone, even when it carries the attribute.
TEST_F(DesktopStreamLayoutTest, FileOnlyLayoutLeavesTheBufferAlone) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  setUserBuffer(30);
  QFile data(probe_dir_.filePath(u"data.mock"_s));
  ASSERT_TRUE(data.open(QIODevice::WriteOnly) && data.write("data.mock") > 0);
  data.close();
  ASSERT_TRUE(openLayoutFile(
      withStreamingBuffer(streamLayout({{u"plot_file"_s, fileCurve(u"data.mock"_s)}}, {}, {u"data.mock"_s}), 20)));
  EXPECT_EQ(streams.retentionSeconds(), 30);
  EXPECT_EQ(bufferSpinBox()->value(), 30);
}

// A progressive restore that aborts (here on a scene element that is not valid) applies none of the layout's left
// panel state: the running stream keeps its window.
TEST_F(DesktopStreamLayoutTest, AnAbortedRestoreLeavesTheBufferAlone) {
  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  const int before = streams.retentionSeconds();
  QFile data(probe_dir_.filePath(u"data.mock"_s));
  ASSERT_TRUE(data.open(QIODevice::WriteOnly) && data.write("data.mock") > 0);
  data.close();
  QByteArray layout = withStreamingBuffer(
      streamLayout(
          {{u"plot_file"_s, fileCurve(u"data.mock"_s)}}, {{u"robot"_s, uR"({"topic":"robot/data"})"_s}},
          {u"data.mock"_s}),
      before + 40);
  layout.replace(
      "</DockSplitter>",
      R"(<DockArea id="bad-area" name="bad"><scene3d><layer object_type="not_a_type"/></scene3d></DockArea>)"
      R"(</DockSplitter>)");
  QStringList ids;
  QObject::connect(
      window_->diagnosticBridge(), &PJ::QtDiagnosticBridge::diagnosticReported, window_.get(),
      [&ids](int, const QString&, const QString& id, const QString&) { ids.push_back(id); });
  QSignalSpy buffer_spy(&streams, &PJ::StreamingSourceManager::retentionWindowChanged);
  EXPECT_FALSE(openLayoutFile(layout));
  EXPECT_TRUE(ids.contains(u"layout-plots-invalid"_s)) << ids.join(u", "_s).toStdString();
  EXPECT_EQ(streams.retentionSeconds(), before);
  EXPECT_EQ(bufferSpinBox()->value(), before);
  for (const QList<QVariant>& emitted : buffer_spy) {
    EXPECT_EQ(emitted.at(1).toLongLong(), static_cast<qint64>(before) * 1'000'000'000LL);
  }
}

// A stream started without a configuration cannot be restarted from a file: the save
// leaves it out and still writes the rest.
TEST_F(DesktopStreamLayoutTest, SaveSkipsAStreamWithoutConfiguration) {
  PJ::layout_xml::StreamingSourceRef bare;
  bare.id = u"bare"_s;
  bare.plugin_id = QString::fromLatin1(kPluginId);
  bare.plugin_manifest_id = QString::fromLatin1(kManifestId);
  QString error;
  ASSERT_NE(PresetTestPeer::streams(*window_).startFromLayout(bare, QString{}, error), 0U) << error.toStdString();
  answerNextQuestion(u"OK"_s);  // a refused save would report in a box; never block on it

  const QString saved_path = probe_dir_.filePath(u"bare.pj4.xml"_s);
  PresetTestPeer::saveLayoutFile(*window_, saved_path, /*include_data_source=*/true);
  QFile saved_file(saved_path);
  ASSERT_TRUE(saved_file.open(QIODevice::ReadOnly));
  const QByteArray bytes = saved_file.readAll();
  EXPECT_FALSE(bytes.contains("streamInfo")) << bytes.toStdString();
}

// Two records with one configuration run as two sessions; reopening the layout while both
// run binds each record to its own session.
TEST_F(DesktopStreamLayoutTest, IdenticalStreamsKeepTheirOwnSessionsOnReopen) {
  const QString config = uR"({"topic":"robot/data"})"_s;
  const QByteArray layout = streamLayout(
      {{u"plot_a"_s, streamCurve(u"robot/data"_s, u"a"_s)}, {u"plot_b"_s, streamCurve(u"robot/data"_s, u"b"_s)}},
      {{u"a"_s, config}, {u"b"_s, config}});
  ASSERT_TRUE(openLayoutFile(layout));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 2; }));
  const QHash<QString, PJ::DatasetId> sessions = streamSessions();
  ASSERT_EQ(sessions.size(), 2);

  ASSERT_TRUE(openLayoutFile(layout));
  EXPECT_EQ(probeLines().count(u"start"_s), 2);
  EXPECT_EQ(plotDatasets(u"plot_a"_s), std::vector<PJ::DatasetId>{sessions.value(u"a"_s)});
  EXPECT_EQ(plotDatasets(u"plot_b"_s), std::vector<PJ::DatasetId>{sessions.value(u"b"_s)});
}

// Opened from the app, the layout names its stream and asks before starting it.
TEST_F(DesktopStreamLayoutTest, AppLoadAsksBeforeStarting) {
  const QByteArray layout = robotLayout();
  QString asked;
  answerNextQuestion(u"Start streaming"_s, &asked);
  ASSERT_TRUE(openLayoutFile(layout, /*interactive=*/true));
  EXPECT_TRUE(asked.contains(QString::fromLatin1(kPluginId))) << asked.toStdString();
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  EXPECT_EQ(probeLines().count(u"start"_s), 1);
}

TEST_F(DesktopStreamLayoutTest, CancellingThePromptStartsNothing) {
  const QByteArray layout = robotLayout();
  answerNextQuestion(u"Cancel"_s);
  EXPECT_FALSE(openLayoutFile(layout, /*interactive=*/true));
  EXPECT_TRUE(probeLines().isEmpty());
  EXPECT_TRUE(streamSessions().isEmpty());
}

// A layout with a file and a stream restores progressively: a stream curve whose topic
// first arrives after the file finished loading still binds to its stream.
TEST_F(DesktopStreamLayoutTest, StreamCurveBindsWhenItsTopicArrivesAfterTheFiles) {
  QFile data(probe_dir_.filePath(u"data.mock"_s));
  ASSERT_TRUE(data.open(QIODevice::WriteOnly) && data.write("data.mock") > 0);
  data.close();
  const QString gate = probe_dir_.filePath(u"gate"_s);
  ASSERT_TRUE(openLayoutFile(streamLayout(
      {{u"plot_file"_s, fileCurve(u"data.mock"_s)}, {u"plot1"_s, streamCurve(u"robot/data"_s, u"robot"_s)}},
      {{u"robot"_s, uR"({"topic":"robot/data","gate_file":"%1"})"_s.arg(gate)}}, {u"data.mock"_s})));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));

  QFile gate_file(gate);
  ASSERT_TRUE(gate_file.open(QIODevice::WriteOnly));
  gate_file.close();
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 2; }));
  EXPECT_EQ(plotDatasets(u"plot1"_s), std::vector<PJ::DatasetId>{streamSessions().value(u"robot"_s)});
}

// A transform saved with a stream-bound layout reads a topic the stream has not sent when the layout opens: the load
// skips it, and it is created once the topic arrives, bound to that stream.
TEST_F(DesktopStreamLayoutTest, StreamTransformIsRestoredWhenItsInputArrives) {
  ASSERT_TRUE(openLayoutFile(gatedTransformLayout()));
  ASSERT_FALSE(doubledIsLive());

  openGate();
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  EXPECT_TRUE(pumpUntil([this] { return doubledIsLive(); }));
  const auto recipes = PresetTestPeer::session(*window_).sessionManager().dataProcessorService().transformRecipes();
  const auto doubled =
      std::find_if(recipes.begin(), recipes.end(), [](const auto& recipe) { return recipe.key == "owner/doubled"; });
  ASSERT_NE(doubled, recipes.end());
  EXPECT_EQ(doubled->dataset_id, streamSessions().value(u"robot"_s));
}

// A stream that subscribes per topic sends only the topics something demands, so the waiting transform demands its
// input until it is restored; afterwards the curve it feeds is what keeps the topic.
TEST_F(DesktopStreamLayoutTest, AWaitingStreamTransformDemandsItsInputTopic) {
  ASSERT_TRUE(openLayoutFile(gatedTransformLayout()));
  ASSERT_FALSE(doubledIsLive());
  const PJ::TopicDemandTracker& tracker = PresetTestPeer::session(*window_).topicDemandTracker();
  const PJ::DatasetId stream = streamSessions().value(u"robot"_s);
  EXPECT_EQ(tracker.activeTopics(stream), std::vector<QString>{u"robot/data"_s});

  openGate();
  EXPECT_TRUE(pumpUntil([this] { return doubledIsLive(); }));
}

// Opened from the app, the same layout does not ask about that transform: its input is a stream the layout starts,
// not missing data, so it waits for the topic as it does under --layout.
TEST_F(DesktopStreamLayoutTest, AppLoadKeepsAStreamTransformForItsInput) {
  QString asked;
  answerNextQuestion(u"Start streaming"_s);
  answerNextQuestion(u"Continue without them"_s, &asked);
  ASSERT_TRUE(openLayoutFile(gatedTransformLayout(), /*interactive=*/true));
  EXPECT_TRUE(asked.isEmpty()) << asked.toStdString();
  ASSERT_FALSE(doubledIsLive());

  openGate();
  EXPECT_TRUE(pumpUntil([this] { return doubledIsLive(); }));
}

// A transform whose input no source of the layout provides is still listed, alone; "Continue without them" drops it
// and keeps the one that waits for its stream.
TEST_F(DesktopStreamLayoutTest, AppLoadAsksOnlyAboutTheDerivedObjectsWhoseDataIsMissing) {
  QString asked;
  answerNextQuestion(u"Start streaming"_s);
  answerNextQuestion(u"Continue without them"_s, &asked);
  ASSERT_TRUE(openLayoutFile(
      gatedTransformLayout(
          doublingTransform(u"lost"_s, uR"(<input name="lost/data/value" topic="lost/data" field="value"/>)"_s)),
      /*interactive=*/true));
  EXPECT_TRUE(asked.contains(u"owner/lost"_s)) << asked.toStdString();
  EXPECT_FALSE(asked.contains(u"owner/doubled"_s)) << asked.toStdString();

  const QString saved_path = probe_dir_.filePath(u"saved.pj4.xml"_s);
  PresetTestPeer::saveLayoutFile(*window_, saved_path, /*include_data_source=*/true);
  QFile saved_file(saved_path);
  ASSERT_TRUE(saved_file.open(QIODevice::ReadOnly));
  const QByteArray saved = saved_file.readAll();
  EXPECT_TRUE(saved.contains(R"(id="doubled")")) << "still waiting: " << saved.toStdString();
  EXPECT_FALSE(saved.contains(R"(id="lost")")) << saved.toStdString();

  openGate();
  EXPECT_TRUE(pumpUntil([this] { return doubledIsLive(); }));
}

// Once the stream has sent the topic, a transform of it that still cannot be restored is not waiting for anything: it
// is listed, here for a field the topic does not have.
TEST_F(DesktopStreamLayoutTest, AppLoadListsAStreamTransformWhoseTopicHasArrived) {
  ASSERT_TRUE(openLayoutFile(robotLayout()));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));

  QString asked;
  answerNextQuestion(u"Continue without them"_s, &asked);
  ASSERT_TRUE(openLayoutFile(
      robotLayout().replace(
          "</root>", uR"(<data_processors>%1</data_processors></root>)"_s
                         .arg(doublingTransform(u"doubled"_s, streamInput(u"nope"_s)))
                         .toUtf8()),
      /*interactive=*/true));
  EXPECT_TRUE(asked.contains(u"owner/doubled"_s)) << asked.toStdString();
  EXPECT_FALSE(doubledIsLive());
}

// A transform that waited for its stream's topic and still cannot be restored once it came, here for a field the
// topic does not have, is reported then: the prompt left it out only because the topic had not arrived.
TEST_F(DesktopStreamLayoutTest, AppLoadReportsAStreamTransformThatFailsOnceItsTopicArrives) {
  expectReportedOnceItsTopicArrives(gatedTransformLayout({}, streamInput(u"nope"_s)), u"nope"_s);
}

// The same for a transform that also reads an input no source of the layout provides.
TEST_F(DesktopStreamLayoutTest, AppLoadReportsAStreamTransformMissingAnotherInputOnceItsTopicArrives) {
  expectReportedOnceItsTopicArrives(
      gatedTransformLayout(
          {}, streamInput(u"value"_s) + uR"(<input name="lost/data/value" topic="lost/data" field="value"/>)"_s),
      u"lost/data/value"_s);
}

// The same for a transform whose script does not run.
TEST_F(DesktopStreamLayoutTest, AppLoadReportsABrokenStreamTransformOnceItsTopicArrives) {
  QByteArray layout = gatedTransformLayout();
  layout.replace("return v * 2", "return v *");
  ASSERT_TRUE(layout.contains("return v * end")) << layout.toStdString();
  expectReportedOnceItsTopicArrives(layout, u"Expected identifier"_s);
}

// A stream input that names no topic waits for as long as its stream runs: nothing tells its series from one still to
// come. The load does not ask about it, and the arrival of the stream's topics neither restores nor reports it.
TEST_F(DesktopStreamLayoutTest, AppLoadKeepsAStreamTransformWhoseInputNamesNoTopic) {
  QString asked;
  answerNextQuestion(u"Start streaming"_s);
  answerNextQuestion(u"Continue without them"_s, &asked);
  ASSERT_TRUE(openLayoutFile(
      gatedTransformLayout({}, uR"(<input name="robot/data/value" field="value" dataset_path="pj-stream://robot"/>)"_s),
      /*interactive=*/true));
  EXPECT_TRUE(asked.isEmpty()) << asked.toStdString();
  QStringList failures;
  QObject scope;
  watchRestoreFailures(scope, failures);

  openGate();
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  pj_app_test::flushQueuedEvents();
  EXPECT_TRUE(failures.isEmpty()) << failures.join(u"\n"_s).toStdString();
  EXPECT_FALSE(doubledIsLive());
  const QString saved_path = probe_dir_.filePath(u"saved.pj4.xml"_s);
  PresetTestPeer::saveLayoutFile(*window_, saved_path, /*include_data_source=*/true);
  QFile saved_file(saved_path);
  ASSERT_TRUE(saved_file.open(QIODevice::ReadOnly));
  const QByteArray saved = saved_file.readAll();
  EXPECT_TRUE(saved.contains(R"(id="doubled")")) << saved.toStdString();
  EXPECT_TRUE(saved.contains(R"(dataset_path="pj-stream://robot")")) << saved.toStdString();
}

// A stream that stops before it sends the topic shows nothing missing: the same stream started again may still send
// it. The transform stays kept through the stop and through an unrelated load, without a report, and is restored once
// the restarted stream sends the topic.
TEST_F(DesktopStreamLayoutTest, AppLoadKeepsAStreamTransformWhileItsStreamIsStopped) {
  QString asked;
  answerNextQuestion(u"Start streaming"_s);
  answerNextQuestion(u"Continue without them"_s, &asked);
  ASSERT_TRUE(openLayoutFile(gatedTransformLayout(), /*interactive=*/true));
  EXPECT_TRUE(asked.isEmpty()) << asked.toStdString();
  QStringList failures;
  QObject scope;
  watchRestoreFailures(scope, failures);

  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  streams.stopAllAndWait(u"test"_s);
  pj_app_test::flushQueuedEvents();
  ASSERT_TRUE(streamSessions().isEmpty());
  QFile data(probe_dir_.filePath(u"data.mock"_s));
  ASSERT_TRUE(data.open(QIODevice::WriteOnly) && data.write("data.mock") > 0);
  data.close();
  const auto file_loaded = [this] {
    const auto items = PresetTestPeer::session(*window_).catalogModel().items();
    return std::any_of(
        items.begin(), items.end(), [](const auto& item) { return item.topic_name == "mock/file_data"_L1; });
  };
  ASSERT_TRUE(PresetTestPeer::fileLoader(*window_).loadFile(data.fileName(), window_.get()));
  ASSERT_TRUE(pumpUntil(file_loaded));
  pj_app_test::flushQueuedEvents();
  EXPECT_TRUE(failures.isEmpty()) << failures.join(u"\n"_s).toStdString();
  EXPECT_FALSE(doubledIsLive());
  const QString saved_path = probe_dir_.filePath(u"saved.pj4.xml"_s);
  PresetTestPeer::saveLayoutFile(*window_, saved_path, /*include_data_source=*/true);
  QFile saved_file(saved_path);
  ASSERT_TRUE(saved_file.open(QIODevice::ReadOnly));
  const QByteArray saved = saved_file.readAll();
  EXPECT_TRUE(saved.contains(R"(id="doubled")")) << "still waiting: " << saved.toStdString();

  PJ::layout_xml::StreamingSourceRef robot;
  robot.id = u"robot"_s;
  robot.plugin_id = QString::fromLatin1(kPluginId);
  robot.plugin_manifest_id = QString::fromLatin1(kManifestId);
  robot.plugin_config_json = uR"({"topic":"robot/data","gate_file":"%1"})"_s.arg(gatePath());
  QString error;
  const PJ::DatasetId restarted = streams.startFromLayout(robot, robot.plugin_config_json, error);
  ASSERT_NE(restarted, 0U) << error.toStdString();
  openGate();
  EXPECT_TRUE(pumpUntil([this] { return doubledIsLive(); }));
  EXPECT_TRUE(failures.isEmpty()) << failures.join(u"\n"_s).toStdString();
  const auto recipes = PresetTestPeer::session(*window_).sessionManager().dataProcessorService().transformRecipes();
  const auto doubled =
      std::find_if(recipes.begin(), recipes.end(), [](const auto& recipe) { return recipe.key == "owner/doubled"; });
  ASSERT_NE(doubled, recipes.end());
  EXPECT_EQ(doubled->dataset_id, restarted);
}

// Dropping a waiting transform that still fails once its topic arrives releases the topic it demanded. No curve here
// reads that topic, so nothing else holds it.
TEST_F(DesktopStreamLayoutTest, DroppingAReportedStreamTransformReleasesItsInputTopic) {
  QByteArray layout = gatedTransformLayout({}, streamInput(u"nope"_s));
  const QByteArray curve = streamCurve(u"robot/data"_s, u"robot"_s).toUtf8();
  ASSERT_TRUE(layout.contains(curve)) << layout.toStdString();
  layout.replace(curve, "");
  answerNextQuestion(u"Start streaming"_s);
  answerNextQuestion(u"Continue without them"_s);
  ASSERT_TRUE(openLayoutFile(layout, /*interactive=*/true));
  const PJ::TopicDemandTracker& tracker = PresetTestPeer::session(*window_).topicDemandTracker();
  const PJ::DatasetId stream = streamSessions().value(u"robot"_s);
  ASSERT_NE(stream, 0U);
  ASSERT_EQ(tracker.activeTopics(stream), std::vector<QString>{u"robot/data"_s});
  QStringList failures;
  QObject scope;
  watchRestoreFailures(scope, failures);

  openGate();
  ASSERT_TRUE(pumpUntil([&failures] { return !failures.isEmpty(); }));
  pj_app_test::flushQueuedEvents();
  EXPECT_FALSE(doubledIsLive());
  EXPECT_TRUE(tracker.activeTopics(stream).empty());
}

// The topic may arrive while the missing-data prompt is still open, when nothing is kept yet: the transform is
// restored once the load ends, without waiting for another topic.
TEST_F(DesktopStreamLayoutTest, StreamTransformIsRestoredWhenItsInputArrivedUnderThePrompt) {
  answerNextQuestion(u"Start streaming"_s);
  bool gate_open = false;
  answerNextQuestion(u"Continue without them"_s, nullptr, [this, &gate_open] {
    if (!gate_open) {
      openGate();
      gate_open = true;
    }
    const auto items = PresetTestPeer::session(*window_).catalogModel().items();
    return std::any_of(items.begin(), items.end(), [](const auto& item) { return item.topic_name == "robot/data"_L1; });
  });
  ASSERT_TRUE(openLayoutFile(
      gatedTransformLayout(
          doublingTransform(u"lost"_s, uR"(<input name="lost/data/value" topic="lost/data" field="value"/>)"_s)),
      /*interactive=*/true));
  ASSERT_TRUE(gate_open);
  EXPECT_TRUE(pumpUntil([this] { return doubledIsLive(); }));
}

// The restored transform is data that arrived late, not an edit: undoing an edit made before it arrived keeps it,
// and so does the redo.
TEST_F(DesktopStreamLayoutTest, UndoKeepsAStreamTransformRestoredAfterTheEdit) {
  ASSERT_TRUE(openLayoutFile(gatedTransformLayout()));
  PJ::PlotWidget* plot = PresetTestPeer::plot(*window_, u"plot1"_s);
  ASSERT_NE(plot, nullptr);
  plot->setStateId(u"edited"_s);
  PresetTestPeer::recordDiscreteState(*window_);

  openGate();
  ASSERT_TRUE(pumpUntil([this] { return doubledIsLive(); }));
  const PJ::NodeId node = doubledNode();

  // Every history state holds the transform as a capture writes it, so neither step rebuilds it.
  PresetTestPeer::undo(*window_);
  ASSERT_NE(PresetTestPeer::plot(*window_, u"plot1"_s), nullptr) << "the edit is undone";
  EXPECT_EQ(doubledNode(), node);
  PresetTestPeer::redo(*window_);
  ASSERT_NE(PresetTestPeer::plot(*window_, u"edited"_s), nullptr) << "the edit is redone";
  EXPECT_EQ(doubledNode(), node);
}

// The report of a stream that could not start is a modal box in the app; the file the
// layout reloads may finish while it is open, and the restore must still settle.
TEST_F(DesktopStreamLayoutTest, RestoreSettlesWhenTheFilesFinishUnderTheStreamReport) {
  QFile data(probe_dir_.filePath(u"data.mock"_s));
  ASSERT_TRUE(data.open(QIODevice::WriteOnly) && data.write("data.mock") > 0);
  data.close();
  answerNextQuestion(u"Reload and start streaming"_s);
  answerNextQuestion(u"OK"_s, nullptr, [this] { return !PresetTestPeer::fileLoader(*window_).isBusy(); });
  EXPECT_TRUE(openLayoutFile(
      streamLayout(
          {{u"plot_file"_s, fileCurve(u"data.mock"_s)}}, {{u"bad"_s, uR"({"topic":"bad/data","fail_start":true})"_s}},
          {u"data.mock"_s}),
      /*interactive=*/true));
  EXPECT_EQ(PresetTestPeer::curveKeys(*window_).size(), 1);
}

// A stream that cannot start is named; the rest of the layout still applies.
TEST_F(DesktopStreamLayoutTest, AStreamThatFailsToStartIsReported) {
  // Unattended: reported as a diagnostic, never a dialog.
  QStringList warnings;
  QObject::connect(
      window_->diagnosticBridge(), &PJ::QtDiagnosticBridge::diagnosticReported, window_.get(),
      [&warnings](int, const QString&, const QString& id, const QString& message) {
        if (id == u"layout-streams-not-started"_s) {
          warnings.push_back(message);
        }
      });
  ASSERT_TRUE(openLayoutFile(streamLayout(
      {{u"plot1"_s, streamCurve(u"good/data"_s, u"good"_s)}},
      {{u"good"_s, uR"({"topic":"good/data"})"_s}, {u"bad"_s, uR"({"topic":"bad/data","fail_start":true})"_s}})));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));
  EXPECT_EQ(streamSessions().keys(), QStringList{u"good"_s});
  EXPECT_EQ(visibleDialogs(), 0);
  ASSERT_EQ(warnings.size(), 1) << warnings.join(u'\n').toStdString();
  EXPECT_TRUE(warnings.front().contains(u"'bad'"_s)) << warnings.front().toStdString();
}

std::optional<std::pair<PJ::Timestamp, PJ::Timestamp>> datasetTimeBounds(
    const PJ::DataEngine& engine, PJ::DatasetId ds) {
  const PJ::DataReader reader(engine);
  std::optional<PJ::Timestamp> lo;
  std::optional<PJ::Timestamp> hi;
  for (const PJ::TopicId tid : engine.listTopics(ds)) {
    if (const auto meta = reader.getMetadata(tid); meta.has_value() && meta->total_row_count > 0) {
      lo = lo ? std::min(*lo, meta->time_range_min) : meta->time_range_min;
      hi = hi ? std::max(*hi, meta->time_range_max) : meta->time_range_max;
    }
  }
  if (!lo.has_value()) {
    return std::nullopt;
  }
  return std::pair<PJ::Timestamp, PJ::Timestamp>{*lo, *hi};
}

// Clearing streaming data via the Stream bar button (and Ctrl+Shift+C) empties active streams in place without
// disconnecting them, dropping bound plots, showing a confirmation dialog, or touching co-loaded files.
TEST_F(DesktopStreamLayoutTest, ClearStreamingDataKeepsConnectionPlotsAndFiles) {
  auto* clear_button = window_->findChild<QPushButton*>(u"buttonStreamingClear"_s);
  ASSERT_NE(clear_button, nullptr);
  EXPECT_FALSE(clear_button->isEnabled()) << "disabled before any stream starts";

  QFile data(probe_dir_.filePath(u"ref.mock"_s));
  ASSERT_TRUE(data.open(QIODevice::WriteOnly) && data.write("ref.mock") > 0);
  data.close();

  ASSERT_TRUE(openLayoutFile(streamLayout(
      {{u"plot_file"_s, fileCurve(u"ref.mock"_s)}, {u"plot_stream"_s, streamCurve(u"live/data"_s, u"live"_s)}},
      {{u"live"_s, uR"({"topic":"live/data"})"_s}}, {u"ref.mock"_s})));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 2; }));
  EXPECT_TRUE(clear_button->isEnabled());

  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  const PJ::DatasetId stream_ds = streamSessions().value(u"live"_s);
  ASSERT_NE(stream_ds, 0U);
  PJ::DataEngine& primary = PresetTestPeer::session(*window_).sessionManager().dataEngine();
  PJ::DatasetId file_ds = 0;
  for (const PJ::DatasetId id : primary.listDatasets()) {
    if (id != stream_ds) {
      file_ds = id;
    }
  }
  ASSERT_NE(file_ds, 0U);
  ASSERT_TRUE(
      pumpUntil([&] { return datasetRowCount(primary, stream_ds) >= 2 && datasetRowCount(primary, file_ds) > 0; }));
  const std::size_t file_rows_before = datasetRowCount(primary, file_ds);
  const QStringList curves_before = PresetTestPeer::curveKeys(*window_);
  const auto pre_clear_bounds = datasetTimeBounds(primary, stream_ds);
  ASSERT_TRUE(pre_clear_bounds.has_value());

  clear_button->click();
  EXPECT_EQ(visibleDialogs(), 0) << "clearing active streaming data runs immediately without confirmation";
  EXPECT_TRUE(streams.hasActiveSession()) << "stream stays connected";
  EXPECT_EQ(datasetRowCount(primary, file_ds), file_rows_before) << "co-loaded file is untouched";
  EXPECT_EQ(PresetTestPeer::curveKeys(*window_), curves_before) << "plots keep their bound curves";
  if (const auto immediate_bounds = datasetTimeBounds(primary, stream_ds); immediate_bounds.has_value()) {
    EXPECT_GT(immediate_bounds->first, pre_clear_bounds->second) << "pre-clear stream samples must be dropped";
  }

  // New samples continue flowing into the same live dataset and plot, all strictly newer than pre-clear samples.
  ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(primary, stream_ds) > 0; }));
  const auto post_clear_bounds = datasetTimeBounds(primary, stream_ds);
  ASSERT_TRUE(post_clear_bounds.has_value());
  EXPECT_GT(post_clear_bounds->first, pre_clear_bounds->second);
  EXPECT_TRUE(streams.stopDatasetAndWait(stream_ds, u"test done"_s));
  EXPECT_FALSE(clear_button->isEnabled()) << "disabled again once the last stream stops";
}

// Clearing while streaming is paused empties both the frozen primary view and the accumulated pause buffer (and resets
// the playback range to [0, 0]) so resuming does not replay pre-clear buffered samples, and still follows live.
TEST_F(DesktopStreamLayoutTest, ClearStreamingDataWhilePausedClearsPrimaryAndPauseBuffer) {
  ASSERT_TRUE(openLayoutFile(streamLayout(
      {{u"plot1"_s, streamCurve(u"live/data"_s, u"live"_s)}}, {{u"live"_s, uR"({"topic":"live/data"})"_s}})));
  ASSERT_TRUE(pumpUntil([this] { return PresetTestPeer::curveKeys(*window_).size() == 1; }));

  PJ::StreamingSourceManager& streams = PresetTestPeer::streams(*window_);
  const PJ::DatasetId stream_ds = streamSessions().value(u"live"_s);
  ASSERT_NE(stream_ds, 0U);
  PJ::DataEngine& primary = PresetTestPeer::session(*window_).sessionManager().dataEngine();
  PJ::DataEngine& paused = streams.secondaryEngineForTests();
  auto& playback = PresetTestPeer::session(*window_).playbackEngine();
  ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(primary, stream_ds) >= 2 && playback.rangeMax().value > 0.0; }));

  auto* pause_button = window_->findChild<QPushButton*>(u"buttonStreamingPause"_s);
  auto* clear_button = window_->findChild<QPushButton*>(u"buttonStreamingClear"_s);
  ASSERT_NE(pause_button, nullptr);
  ASSERT_NE(clear_button, nullptr);

  pause_button->click();
  ASSERT_TRUE(pause_button->isChecked());
  ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(paused, stream_ds) > 0; }));

  const auto paused_bounds_before = datasetTimeBounds(paused, stream_ds);
  ASSERT_TRUE(paused_bounds_before.has_value());
  ASSERT_GT(playback.rangeMax().value, 0.0);

  clear_button->click();
  EXPECT_EQ(datasetRowCount(primary, stream_ds), 0U) << "frozen primary view clears immediately";
  EXPECT_DOUBLE_EQ(playback.rangeMin().value, 0.0) << "stale pre-clear range must reset while empty";
  EXPECT_DOUBLE_EQ(playback.rangeMax().value, 0.0);
  EXPECT_DOUBLE_EQ(playback.currentTime().value, 0.0);
  if (const auto paused_bounds_after = datasetTimeBounds(paused, stream_ds); paused_bounds_after.has_value()) {
    EXPECT_GT(paused_bounds_after->first, paused_bounds_before->second) << "pre-clear paused rows were dropped";
  }
  EXPECT_TRUE(streams.pauseBufferViolations().isEmpty());

  // Resuming stays clean, never replays pre-clear paused rows, and continues receiving new samples.
  pause_button->click();
  ASSERT_FALSE(pause_button->isChecked());
  EXPECT_TRUE(playback.isPlaying()) << "the resume follows live";
  ASSERT_TRUE(pumpUntil([&] { return datasetRowCount(primary, stream_ds) > 0; }));
  const auto primary_bounds_after = datasetTimeBounds(primary, stream_ds);
  ASSERT_TRUE(primary_bounds_after.has_value());
  EXPECT_GT(primary_bounds_after->first, paused_bounds_before->second);
  EXPECT_TRUE(streams.pauseBufferViolations().isEmpty());
}

}  // namespace
