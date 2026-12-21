// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// The undo audit's comparison: each difference a restore makes by design is accepted, and the same shape of difference
// outside that allowance is still reported.

#include <gtest/gtest.h>

#include <QByteArray>
#include <QString>

#include "RuntimeAudit.h"

using namespace Qt::StringLiterals;

namespace {

QByteArray layout(const QString& body) {
  return (u"<root>"_s + body + u"</root>"_s).toUtf8();
}

// Whether the audit takes the restore of `target` as `restored` to be the history state.
bool sameAfterRestore(const QString& target, const QString& restored, const QString& live_full = {}) {
  const auto [want, got] = PJ::audit::historyComparable(layout(target), layout(restored), layout(live_full));
  return want == got;
}

constexpr auto kPlot =
    u"<plot id=\"p\"><range left=\"0\" right=\"1\"/><curve name=\"k\" topic=\"/a\" field=\"v\"/></plot>";

TEST(HistoryComparable, ReportsAnyOtherDifference) {
  EXPECT_TRUE(sameAfterRestore(QString(kPlot), QString(kPlot)));
  EXPECT_FALSE(sameAfterRestore(QString(kPlot), QString(kPlot).replace(u"/a"_s, u"/b"_s)));
}

TEST(HistoryComparable, TheSelectedTabIsNotUndoState) {
  EXPECT_TRUE(sameAfterRestore(u"<currentTabIndex>0</currentTabIndex>"_s, u"<currentTabIndex>2</currentTabIndex>"_s));
}

TEST(HistoryComparable, AnEntryWhoseLiveTwinIsHistoryExemptIsKept) {
  const QString entry = u"<data_processors><transform owner_plugin=\"agent\" id=\"x\"/></data_processors>"_s;
  const QString none = u"<data_processors/>"_s;
  EXPECT_TRUE(sameAfterRestore(
      entry, none,
      u"<data_processors><transform owner_plugin=\"agent\" id=\"x\" history_exempt=\"1\"/></data_processors>"_s));
  EXPECT_FALSE(sameAfterRestore(entry, none, entry)) << "a live twin that is not exempt";
}

TEST(HistoryComparable, APendingCurveBindsOnceItsDataIsThere) {
  const QString pending = u"<plot><curve pending_intent=\"true\" topic=\"/a\" field=\"v\" dataset_id=\"1\"/></plot>"_s;
  EXPECT_TRUE(sameAfterRestore(
      pending,
      u"<plot><curve name=\"k\" topic=\"/a\" field=\"v\" dataset_id=\"1\" dataset_source=\"a.csv\"/></plot>"_s));
  EXPECT_FALSE(sameAfterRestore(
      pending,
      u"<plot><curve name=\"k\" topic=\"/a\" field=\"v\" dataset_id=\"2\" dataset_source=\"b.csv\"/></plot>"_s))
      << "the same series of another dataset";
}

TEST(HistoryComparable, APlotSavedWithoutARangeGetsOne) {
  const QString restored = u"<plot id=\"p\"><range left=\"0\" right=\"1\"/><curve name=\"k\"/></plot>"_s;
  EXPECT_TRUE(sameAfterRestore(u"<plot id=\"p\"><curve name=\"k\"/></plot>"_s, restored));
  EXPECT_FALSE(
      sameAfterRestore(u"<plot id=\"p\"><range left=\"0\" right=\"2\"/><curve name=\"k\"/></plot>"_s, restored))
      << "a saved range that comes back different";
}

TEST(HistoryComparable, ASplitterComesBackToTheNearestPixel) {
  const auto split = [](const QString& sizes) {
    return u"<DockSplitter orientation=\"-\" count=\"2\" sizes=\"%1\"><DockArea name=\"a\"/></DockSplitter>"_s.arg(
        sizes);
  };
  // The same halves, saved 761 pixels tall and restored at 735.
  EXPECT_TRUE(sameAfterRestore(split(u"0.50065703;0.49934297"_s), split(u"0.50068027;0.49931973"_s)));
  EXPECT_FALSE(sameAfterRestore(split(u"0.50065703;0.49934297"_s), split(u"0.52000000;0.48000000"_s)))
      << "a splitter the user moved";
  EXPECT_FALSE(sameAfterRestore(split(u"0.50000000;0.50000000"_s), split(u"0.50000000;0.50000000;0.00000000"_s)))
      << "another number of panes";
}

TEST(HistoryComparable, ABareSceneGetsItsCamera) {
  const QString bare = u"<scene3d id=\"s\"/>"_s;
  EXPECT_TRUE(sameAfterRestore(bare, u"<scene3d id=\"s\"><camera distance=\"5\"/></scene3d>"_s));
  EXPECT_FALSE(sameAfterRestore(bare, u"<scene3d id=\"t\"><camera distance=\"5\"/></scene3d>"_s))
      << "a saved attribute that changed";
  EXPECT_FALSE(sameAfterRestore(bare, u"<scene3d id=\"s\"><curve name=\"k\"/></scene3d>"_s)) << "a curve came back";
}

}  // namespace
