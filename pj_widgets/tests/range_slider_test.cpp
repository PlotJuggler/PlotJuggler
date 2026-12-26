// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <gtest/gtest.h>

#include <QApplication>
#include <QSignalSpy>

#include "pj_widgets/RangeSlider.h"

namespace {

// The host's widget binding forwards every lowerValueChanged and upperValueChanged emission to the plugin as a full
// event round trip, so a setter that re-emits an unchanged value turns one handle drag into an event storm: the setters
// are no-ops (no signal, no repaint) when the post-clamp value equals the current one.
TEST(RangeSliderTest, SetLowerValueEmitsOnlyOnRealChange) {
  PJ::RangeSlider slider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles);
  slider.setRange(0, 1000);
  QSignalSpy spy(&slider, &PJ::RangeSlider::lowerValueChanged);

  slider.setLowerValue(200);
  EXPECT_EQ(spy.count(), 1);
  EXPECT_EQ(slider.getLowerValue(), 200);

  slider.setLowerValue(200);  // same value: must not emit again
  EXPECT_EQ(spy.count(), 1);
}

TEST(RangeSliderTest, SetUpperValueEmitsOnlyOnRealChange) {
  PJ::RangeSlider slider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles);
  slider.setRange(0, 1000);
  QSignalSpy spy(&slider, &PJ::RangeSlider::upperValueChanged);

  slider.setUpperValue(800);
  EXPECT_EQ(spy.count(), 1);
  EXPECT_EQ(slider.getUpperValue(), 800);

  slider.setUpperValue(800);  // same value: must not emit again
  EXPECT_EQ(spy.count(), 1);
}

// A value that clamps back onto the current one is also "unchanged": dragging a handle past the track end floods
// setLowerValue and setUpperValue with out-of-range positions that all clamp to the same boundary.
TEST(RangeSliderTest, ClampedToCurrentValueDoesNotEmit) {
  PJ::RangeSlider slider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles);
  slider.setRange(0, 1000);
  QSignalSpy lower_spy(&slider, &PJ::RangeSlider::lowerValueChanged);
  QSignalSpy upper_spy(&slider, &PJ::RangeSlider::upperValueChanged);

  slider.setLowerValue(-50);  // clamps to 0 == current
  EXPECT_EQ(lower_spy.count(), 0);
  slider.setUpperValue(2000);  // clamps to 1000 == current
  EXPECT_EQ(upper_spy.count(), 0);
}

// A range wholly above or below the current one lands as given, whichever way the ends move past each other.
TEST(RangeSliderTest, SetRangeAppliesARangeThatDoesNotOverlapTheOldOne) {
  PJ::RangeSlider slider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles);
  const auto expect_range = [&slider](int minimum, int maximum) {
    EXPECT_EQ(slider.getMinimun(), minimum);
    EXPECT_EQ(slider.getMaximun(), maximum);
    EXPECT_EQ(slider.getLowerValue(), minimum);
    EXPECT_EQ(slider.getUpperValue(), maximum);
  };
  slider.setRange(200, 300);  // above the default 0..100
  expect_range(200, 300);
  slider.setRange(-50, -10);
  expect_range(-50, -10);
  slider.setRange(30, 10);  // inverted: the same range
  expect_range(10, 30);
}

// The dialog host reads both handles on either signal: a range change never shows them crossed.
TEST(RangeSliderTest, SetRangeNeverReportsCrossedHandles) {
  PJ::RangeSlider slider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles);
  int signals_seen = 0;
  const auto check = [&slider, &signals_seen](int) {
    ++signals_seen;
    EXPECT_LE(slider.getLowerValue(), slider.getUpperValue());
  };
  QObject::connect(&slider, &PJ::RangeSlider::lowerValueChanged, &slider, check);
  QObject::connect(&slider, &PJ::RangeSlider::upperValueChanged, &slider, check);
  slider.setRange(200, 300);
  slider.setRange(-50, -10);
  EXPECT_EQ(signals_seen, 4);
  // Handles inside the range: one end set alone would pass the other handle.
  slider.setRange(0, 100);
  slider.setLowerValue(20);
  slider.setUpperValue(40);
  slider.setRange(60, 90);
  EXPECT_EQ(slider.getLowerValue(), 60);
  EXPECT_EQ(slider.getUpperValue(), 90);
}

}  // namespace
