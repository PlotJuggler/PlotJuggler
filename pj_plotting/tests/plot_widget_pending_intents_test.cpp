// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <gtest/gtest.h>

#include <QApplication>
#include <QDomDocument>
#include <QDomElement>
#include <QSignalSpy>

#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"

using namespace Qt::StringLiterals;

namespace {

QDomElement pendingCurve(QDomDocument& doc, const QString& topic) {
  QDomElement curve = doc.createElement(u"curve"_s);
  curve.setAttribute(u"topic"_s, topic);
  curve.setAttribute(u"pending_intent"_s, u"true"_s);
  return curve;
}

}  // namespace

// The data a plot's pending intents wait for is gone for good ("Remove all"): forgotten, none is left for a saved
// layout to write or for the next binding rebuild to stage again.
TEST(PlotWidgetPendingIntents, ForgettingAllLeavesNothingToSave) {
  PJ::SessionManager session;
  PJ::CatalogModel catalog(&session);
  PJ::PlotWidget plot(&session, &catalog);
  QDomDocument doc;
  ASSERT_TRUE(plot.rememberPendingCurveIntent(pendingCurve(doc, u"/late"_s)));
  ASSERT_TRUE(plot.rememberPendingCurveIntent(pendingCurve(doc, u"/later"_s)));
  ASSERT_EQ(plot.pendingCurveIntentCount(), 2U);
  QSignalSpy changed(&plot, &PJ::PlotWidget::pendingCurveIntentsChanged);

  plot.forgetAllPendingCurveIntents();
  EXPECT_EQ(plot.pendingCurveIntentCount(), 0U);
  EXPECT_EQ(changed.count(), 1);
  QDomDocument saved_doc;
  EXPECT_TRUE(plot.xmlSaveState(saved_doc).firstChildElement(u"curve"_s).isNull());

  plot.forgetAllPendingCurveIntents();
  EXPECT_EQ(changed.count(), 1) << "nothing left to forget, nothing to announce";
}
