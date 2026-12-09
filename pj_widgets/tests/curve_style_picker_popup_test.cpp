// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// Contract for CurveStylePickerPopup: a click on an option button reports that option's id, the reset button reports
// itself, and setState (the host's answer) checks buttons and enables the reset button without emitting anything.
// (Layout and look follow the plot-config page's sections and are checked by eye.)

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QApplication>
#include <QPushButton>
#include <QSignalSpy>

#include "pj_widgets/CurveStylePickerPopup.h"

using namespace Qt::StringLiterals;

namespace {

using Option = PJ::CurveStylePickerPopup::Option;

constexpr auto kIcon = ":/resources/svg/style_lines.svg";

void fill(PJ::CurveStylePickerPopup& popup) {
  popup.setStyleOptions({Option{10, u"a"_s, kIcon}, Option{11, u"b"_s, kIcon}, Option{12, u"c"_s, kIcon}});
  popup.setWidthOptions({Option{0, u"thin"_s, kIcon}, Option{1, u"thick"_s, kIcon}});
}

QAbstractButton* buttonWithTip(const PJ::CurveStylePickerPopup& popup, const QString& tip) {
  for (auto* button : popup.findChildren<QAbstractButton*>()) {
    if (button->toolTip() == tip) {
      return button;
    }
  }
  return nullptr;
}

TEST(CurveStylePickerPopupTest, ClickReportsTheOptionId) {
  PJ::CurveStylePickerPopup popup;
  fill(popup);
  QSignalSpy styles(&popup, &PJ::CurveStylePickerPopup::styleChosen);
  QSignalSpy widths(&popup, &PJ::CurveStylePickerPopup::widthChosen);

  QAbstractButton* style = buttonWithTip(popup, u"b"_s);
  QAbstractButton* width = buttonWithTip(popup, u"thick"_s);
  ASSERT_NE(style, nullptr);
  ASSERT_NE(width, nullptr);
  style->click();
  width->click();

  ASSERT_EQ(styles.count(), 1);
  EXPECT_EQ(styles.takeFirst().at(0).toInt(), 11);
  ASSERT_EQ(widths.count(), 1);
  EXPECT_EQ(widths.takeFirst().at(0).toInt(), 1);
}

TEST(CurveStylePickerPopupTest, SetStateChecksAndStaysSilent) {
  PJ::CurveStylePickerPopup popup;
  fill(popup);
  QSignalSpy styles(&popup, &PJ::CurveStylePickerPopup::styleChosen);
  QSignalSpy widths(&popup, &PJ::CurveStylePickerPopup::widthChosen);

  popup.setState(12, 0, /*overridden=*/true);

  EXPECT_TRUE(buttonWithTip(popup, u"c"_s)->isChecked());
  EXPECT_FALSE(buttonWithTip(popup, u"a"_s)->isChecked());
  EXPECT_TRUE(buttonWithTip(popup, u"thin"_s)->isChecked());
  EXPECT_EQ(styles.count(), 0);
  EXPECT_EQ(widths.count(), 0);
}

TEST(CurveStylePickerPopupTest, ResetIsEnabledOnlyWhileSomethingIsOverridden) {
  PJ::CurveStylePickerPopup popup;
  fill(popup);
  popup.setResetText(u"Follow plot"_s, u"tip"_s);
  QPushButton* reset = nullptr;
  for (auto* button : popup.findChildren<QPushButton*>()) {
    if (button->text() == u"Follow plot"_s) {
      reset = button;
    }
  }
  ASSERT_NE(reset, nullptr);
  QSignalSpy resets(&popup, &PJ::CurveStylePickerPopup::resetRequested);

  popup.setState(10, 0, false);
  EXPECT_FALSE(reset->isEnabled());
  popup.setState(10, 1, true);
  EXPECT_TRUE(reset->isEnabled());

  reset->click();
  EXPECT_EQ(resets.count(), 1);
}

}  // namespace
