// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// Headless TrailLayer tests (no GPU, no session): renderKey coalescing and split counts, timeRange sentinel, XML
// round-trip (style-only load), synchronous TF rebuild against a hand-fed TransformBuffer, the renderer's fixed-frame
// adoption with its async rebuild, and live-edge append with the ring cap. GUI-thread-only Qt pieces run under a
// QCoreApplication.

#include "pj_scene3d_widgets/layers/trail_layer.h"

#include <gtest/gtest.h>

#include <QCoreApplication>
#include <QDomDocument>
#include <QThread>
#include <chrono>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "pj_base/time.hpp"
#include "pj_tf/tf_buffer.h"

namespace pj::scene3d {
namespace {

using pj::tf::StampedTransform;
using pj::tf::Transform;

using namespace std::chrono_literals;
using namespace Qt::StringLiterals;

constexpr TimePoint tp(std::chrono::nanoseconds ns) {
  return TimePoint{ns};
}

StampedTransform stampedAt(std::chrono::nanoseconds ns, std::string parent, std::string child, double x) {
  StampedTransform tf;
  tf.stamp = tp(ns);
  tf.parent_frame = std::move(parent);
  tf.child_frame = std::move(child);
  tf.transform.t = glm::dvec3(x, 0.0, 0.0);
  return tf;
}

TrailPolyline linePolyline(int count, int64_t stamp_step_ns) {
  TrailPolyline polyline;
  polyline.reserve(static_cast<std::size_t>(count));
  for (int i = 0; i < count; ++i) {
    polyline.push_back(
        TrailPoint{tp(std::chrono::nanoseconds(i * stamp_step_ns)), glm::dvec3(static_cast<double>(i), 0.0, 0.0)});
  }
  return polyline;
}

TEST(TrailLayerTest, RenderKeyStableBetweenSamplesAndSplitCounts) {
  TrailLayer layer(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base"_s));
  layer.adoptPolylineForTest(linePolyline(5, 100));

  EXPECT_EQ(layer.pastCountForTest(tp(-1ns)), 0U);
  EXPECT_EQ(layer.pastCountForTest(tp(0ns)), 1U);
  EXPECT_EQ(layer.pastCountForTest(tp(250ns)), 3U);
  EXPECT_EQ(layer.pastCountForTest(tp(9999ns)), 5U);

  // Scrubbing BETWEEN samples must not change the key (repaint coalescing) ...
  EXPECT_EQ(layer.renderKey(tp(210ns)), layer.renderKey(tp(290ns)));
  // ... crossing a sample must.
  EXPECT_NE(layer.renderKey(tp(290ns)), layer.renderKey(tp(310ns)));
  // A style edit must repaint even at the same time.
  const uint64_t key_before = layer.renderKey(tp(250ns));
  layer.setPastColor(QColor(u"#ff0000"_s));
  EXPECT_NE(layer.renderKey(tp(250ns)), key_before);
}

TEST(TrailLayerTest, TimeRangeIsSpanOrInvertedSentinel) {
  TrailLayer layer(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base"_s));
  const auto empty_range = layer.timeRange();
  EXPECT_GT(empty_range.min, empty_range.max);  // inverted: must not widen the timeline

  TrailPolyline polyline;
  polyline.push_back(TrailPoint{tp(100ns), glm::dvec3(0.0)});
  polyline.push_back(TrailPoint{tp(900ns), glm::dvec3(1.0, 0.0, 0.0)});
  layer.adoptPolylineForTest(std::move(polyline));
  EXPECT_EQ(layer.timeRange().min, tp(100ns));
  EXPECT_EQ(layer.timeRange().max, tp(900ns));
}

TEST(TrailLayerTest, XmlRoundTripStyleOnly) {
  TrailLayer layer(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base_link"_s));
  layer.setPastColor(QColor(u"#112233"_s));
  layer.setFutureColor(QColor(u"#445566"_s));
  layer.setThickness(5.0F);
  EXPECT_FLOAT_EQ(layer.thickness(), 5.0F);  // default is 4.0F
  layer.setPastVisible(false);
  EXPECT_TRUE(layer.futureVisible());  // toggles are independent
  QDomDocument doc;
  const QDomElement saved = layer.xmlSaveState(doc);
  EXPECT_EQ(saved.tagName(), u"trail"_s);
  EXPECT_EQ(saved.attribute(u"source_kind"_s), u"tf_frame"_s);
  EXPECT_EQ(saved.attribute(u"frame"_s), u"base_link"_s);

  TrailLayer restored(PJ::ObjectTopicId{43}, TrailSource::tfFrame(u"other"_s));
  ASSERT_TRUE(restored.xmlLoadState(saved));
  EXPECT_EQ(restored.pastColor().name(), u"#112233"_s);
  EXPECT_EQ(restored.futureColor().name(), u"#445566"_s);
  EXPECT_FLOAT_EQ(restored.thickness(), 5.0F);
  EXPECT_FALSE(restored.pastVisible());
  EXPECT_TRUE(restored.futureVisible());
  EXPECT_EQ(restored.source().frame, u"other"_s);  // load NEVER retargets the source

  QDomElement bad_color = doc.createElement(u"trail"_s);
  bad_color.setAttribute(u"past_color"_s, u"not-a-color"_s);
  EXPECT_FALSE(restored.xmlLoadState(bad_color));

  QDomElement bad_thickness = doc.createElement(u"trail"_s);
  bad_thickness.setAttribute(u"thickness"_s, u"nan"_s);
  EXPECT_FALSE(restored.xmlLoadState(bad_thickness));

  QDomElement wrong_tag = doc.createElement(u"poses_in_frame"_s);
  EXPECT_FALSE(restored.xmlLoadState(wrong_tag));

  const TrailLayer pose_trail(PJ::ObjectTopicId{44}, TrailSource::poseTopic(PJ::ObjectTopicId{7}));
  const QDomElement pose_saved = pose_trail.xmlSaveState(doc);
  EXPECT_EQ(pose_saved.attribute(u"source_kind"_s), u"pose_topic"_s);
  EXPECT_FALSE(pose_saved.hasAttribute(u"frame"_s));
}

TEST(TrailLayerTest, XmlLoadStateResultInstallsSourceOrDefers) {
  TrailLayer saved(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base_link"_s));
  saved.setPastColor(QColor(u"#112233"_s));
  QDomDocument doc;
  const QDomElement tf_payload = saved.xmlSaveState(doc);

  TrailLayer restored(PJ::ObjectTopicId{43});
  ASSERT_EQ(restored.xmlLoadStateResult(tf_payload), TrailLayer::XmlLoadResult::kRestored);
  EXPECT_EQ(restored.source().kind, TrailSource::Kind::kTfFrame);
  EXPECT_EQ(restored.source().frame, u"base_link"_s);
  EXPECT_EQ(restored.pastColor().name(), u"#112233"_s);

  // A pose source needs the session's resolution ladder: without one, defer.
  QDomElement pose_payload = doc.createElement(u"trail"_s);
  pose_payload.setAttribute(u"source_kind"_s, u"pose_topic"_s);
  pose_payload.setAttribute(u"source_topic_name"_s, u"/odom"_s);
  TrailLayer pose_restored(PJ::ObjectTopicId{44});
  EXPECT_EQ(pose_restored.xmlLoadStateResult(pose_payload), TrailLayer::XmlLoadResult::kDeferred);

  QDomElement bad = doc.createElement(u"trail"_s);
  bad.setAttribute(u"source_kind"_s, u"warp_drive"_s);
  EXPECT_EQ(pose_restored.xmlLoadStateResult(bad), TrailLayer::XmlLoadResult::kInvalid);
}

TEST(TrailLayerTest, SynchronousTfRebuildAgainstBuffer) {
  auto buffer = std::make_shared<TransformBuffer>(TransformBuffer::kKeepAll);
  (void)buffer->setTransform(stampedAt(10ns, "odom", "base", 1.0));
  (void)buffer->setTransform(stampedAt(20ns, "odom", "base", 2.0));

  TrailLayer layer(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base"_s));
  layer.injectContextForTest(buffer);
  layer.rebuildNowForTest(u"odom"_s);
  EXPECT_EQ(layer.pointCountForTest(), 2U);
  EXPECT_TRUE(layer.statusWarning().isEmpty());

  layer.rebuildNowForTest(u"mars"_s);
  EXPECT_EQ(layer.pointCountForTest(), 0U);
  EXPECT_FALSE(layer.statusWarning().isEmpty());
}

TEST(TrailLayerTest, LiveAppendGrowsTrailAndRespectsRevisionGate) {
  auto buffer = std::make_shared<TransformBuffer>(TransformBuffer::kKeepAll);
  (void)buffer->setTransform(stampedAt(10ns, "odom", "base", 1.0));
  (void)buffer->setTransform(stampedAt(20ns, "odom", "base", 2.0));

  TrailLayer layer(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base"_s));
  layer.injectContextForTest(buffer);
  layer.rebuildNowForTest(u"odom"_s);
  ASSERT_EQ(layer.pointCountForTest(), 2U);
  const uint64_t key_before = layer.renderKey(tp(9999ns));

  layer.setTrackerTime(tp(20ns));
  EXPECT_EQ(layer.pointCountForTest(), 2U);

  (void)buffer->setTransform(stampedAt(30ns, "odom", "base", 3.0));
  (void)buffer->setTransform(stampedAt(40ns, "odom", "base", 4.0));
  layer.setTrackerTime(tp(40ns));
  EXPECT_EQ(layer.pointCountForTest(), 4U);
  EXPECT_EQ(layer.timeRange().max, tp(40ns));
  EXPECT_NE(layer.renderKey(tp(9999ns)), key_before);
}

// Spin the event loop until `done` returns true (QFutureWatcher::finished is
// a queued signal, so the async rebuild only lands through the loop).
template <typename Predicate>
void spinUntil(Predicate&& done) {
  for (int i = 0; i < 400 && !done(); ++i) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(5);
  }
}

TEST(TrailLayerTest, RenderSelfHealsFixedFrameAndAsyncRebuildLands) {
  auto buffer = std::make_shared<TransformBuffer>(TransformBuffer::kKeepAll);
  (void)buffer->setTransform(stampedAt(10ns, "odom", "base", 1.0));
  (void)buffer->setTransform(stampedAt(20ns, "odom", "base", 2.0));

  TrailLayer layer(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base"_s));
  layer.injectContextForTest(buffer);

  // The PRODUCTION rebuild entry point: the renderer's once-per-frame
  // syncFixedFrame() adopts the view's fixed frame and launches the ASYNC
  // rebuild; the adopting frame must not draw the stale polyline.
  const uint64_t revision_before = layer.buildRevision();
  EXPECT_FALSE(layer.syncFixedFrame("odom"));
  spinUntil([&layer]() { return layer.pointCountForTest() > 0; });
  ASSERT_EQ(layer.pointCountForTest(), 2U);
  EXPECT_TRUE(layer.statusWarning().isEmpty());
  EXPECT_NE(layer.buildRevision(), revision_before);
  ASSERT_EQ(layer.points().size(), 2U);
  EXPECT_EQ(layer.points()[0], glm::dvec3(1.0, 0.0, 0.0));
  EXPECT_EQ(layer.points()[1], glm::dvec3(2.0, 0.0, 0.0));
  EXPECT_TRUE(layer.syncFixedFrame("odom")) << "an unchanged fixed frame draws without a rebuild";

  // Latest-wins: adopting a DISCONNECTED fixed frame mid-flight must end on
  // the newest parameters — an empty trail plus a warning, never the stale one.
  EXPECT_FALSE(layer.syncFixedFrame("mars"));
  EXPECT_TRUE(layer.syncFixedFrame("mars"));  // second frame while possibly inflight: coalesced
  spinUntil([&layer]() { return !layer.statusWarning().isEmpty(); });
  EXPECT_EQ(layer.pointCountForTest(), 0U);
  EXPECT_TRUE(layer.points().empty());
  EXPECT_FALSE(layer.statusWarning().isEmpty());
}

TEST(TrailLayerTest, EmptyTrailRevivesWhenTfDataArrives) {
  auto buffer = std::make_shared<TransformBuffer>(TransformBuffer::kKeepAll);
  (void)buffer->setTransform(stampedAt(10ns, "odom", "decoy", 1.0));

  TrailLayer layer(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base"_s));
  layer.injectContextForTest(buffer);
  layer.rebuildNowForTest(u"odom"_s);
  ASSERT_EQ(layer.pointCountForTest(), 0U);
  ASSERT_FALSE(layer.statusWarning().isEmpty());

  // The frame starts publishing: the next tracker tick must REVIVE the trail
  // (a full rebuild), not stay stuck behind the empty-trail append gate.
  (void)buffer->setTransform(stampedAt(30ns, "odom", "base", 3.0));
  (void)buffer->setTransform(stampedAt(40ns, "odom", "base", 4.0));
  layer.setTrackerTime(tp(40ns));
  spinUntil([&layer]() { return layer.pointCountForTest() > 0; });
  EXPECT_EQ(layer.pointCountForTest(), 2U);
  EXPECT_TRUE(layer.statusWarning().isEmpty());
}

// The buffer the trail holds can have its whole history replaced behind the same
// handle (a reload commit, an invalidation, a merge rebuild): that is not an
// extension of the trail, so the next tick rebuilds it instead of appending to a
// tail built on the old history.
TEST(TrailLayerTest, ReplacedTfHistoryRebuildsTheTrail) {
  auto buffer = std::make_shared<TransformBuffer>(TransformBuffer::kKeepAll);
  (void)buffer->setTransform(stampedAt(10ns, "odom", "base", 1.0));
  (void)buffer->setTransform(stampedAt(20ns, "odom", "base", 2.0));

  TrailLayer layer(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base"_s));
  layer.injectContextForTest(buffer);
  layer.rebuildNowForTest(u"odom"_s);
  ASSERT_EQ(layer.timeRange().min, tp(10ns));

  buffer->clear();
  (void)buffer->setTransform(stampedAt(15ns, "odom", "base", 5.0));
  (void)buffer->setTransform(stampedAt(25ns, "odom", "base", 6.0));
  layer.setTrackerTime(tp(25ns));
  spinUntil([&layer]() { return layer.timeRange().min == tp(15ns); });
  EXPECT_EQ(layer.timeRange().min, tp(15ns)) << "the trail kept samples of the replaced history";
  EXPECT_EQ(layer.pointCountForTest(), 2U);
}

TEST(TrailLayerTest, ClearTrailEmptiesPointsAndBumpsRenderKey) {
  auto buffer = std::make_shared<TransformBuffer>(TransformBuffer::kKeepAll);
  (void)buffer->setTransform(stampedAt(10ns, "odom", "base", 1.0));
  (void)buffer->setTransform(stampedAt(20ns, "odom", "base", 2.0));

  TrailLayer layer(PJ::ObjectTopicId{42}, TrailSource::tfFrame(u"base"_s));
  layer.injectContextForTest(buffer);
  layer.rebuildNowForTest(u"odom"_s);
  ASSERT_EQ(layer.pointCountForTest(), 2U);
  const uint64_t key_before = layer.renderKey(tp(20ns));

  buffer->clear();
  layer.clearTrail();
  EXPECT_EQ(layer.pointCountForTest(), 0U);
  EXPECT_TRUE(layer.points().empty());
  EXPECT_NE(layer.renderKey(tp(20ns)), key_before) << "renderKey must move so tracker gate repaints empty trail";
}

}  // namespace
}  // namespace pj::scene3d
