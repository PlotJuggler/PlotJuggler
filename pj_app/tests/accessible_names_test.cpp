// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// Screen readers and UI automation find a control by its accessible name. Most of the toolbar is icons, whose only
// words are their tooltips.

#include <gtest/gtest.h>

#include <QAbstractButton>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAccessible>
#include <QApplication>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QStringList>
#include <QTest>
#include <QVBoxLayout>

#include "MainWindow.h"
#include "WidgetTuner.h"
#include "pj_widgets/DoubleScrubber.h"

using namespace Qt::StringLiterals;

namespace {

QString accessibleName(QWidget* w) {
  QAccessibleInterface* iface = QAccessible::queryAccessibleInterface(w);
  return iface != nullptr ? iface->text(QAccessible::Name) : QString();
}

class AccessibleNamesTest : public ::testing::Test {
 protected:
  void SetUp() override {
    qApp->installEventFilter(&tuner_);
  }

  // Shows `w` in a window, which polishes it.
  void show(QWidget* w) {
    layout_->addWidget(w);
    host_.show();
    QCoreApplication::processEvents();
  }

 private:
  PJ::WidgetTuner tuner_;
  QWidget host_;
  QVBoxLayout* layout_ = new QVBoxLayout(&host_);
};

TEST_F(AccessibleNamesTest, EveryVisibleControlOfTheMainWindowHasOne) {
  PJ::MainWindow window;
  window.resize(1600, 860);
  window.show();
  QTest::qWait(50);

  int controls = 0;
  QStringList unnamed;
  for (QWidget* w : window.findChildren<QWidget*>()) {
    const bool control = qobject_cast<QAbstractButton*>(w) != nullptr || qobject_cast<QAbstractSlider*>(w) != nullptr ||
                         qobject_cast<QAbstractSpinBox*>(w) != nullptr || qobject_cast<QComboBox*>(w) != nullptr ||
                         qobject_cast<QLineEdit*>(w) != nullptr || qobject_cast<PJ::ScrubberBase*>(w) != nullptr;
    // A control the mouse passes through is decoration (the search field's magnifying glass).
    if (!control || !w->isVisible() || w->testAttribute(Qt::WA_TransparentForMouseEvents)) {
      continue;
    }
    ++controls;
    if (accessibleName(w).isEmpty()) {
      unnamed << QString::fromLatin1(w->metaObject()->className()) + u'#' + w->objectName() + u" in "_s +
                     w->parentWidget()->objectName();
    }
  }
  EXPECT_GT(controls, 30) << "the window did not show its toolbars";
  EXPECT_TRUE(unnamed.isEmpty()) << unnamed.size() << " of " << controls << " have none:\n  "
                                 << unnamed.join(u"\n  "_s).toStdString();
}

TEST_F(AccessibleNamesTest, AnIconButtonIsNamedByItsToolTip) {
  auto* button = new QPushButton;
  button->setToolTip(u"<b>Loop</b> the\n playback"_s);
  show(button);
  EXPECT_EQ(accessibleName(button), u"Loop the playback"_s);
}

TEST_F(AccessibleNamesTest, TheNameFollowsAToolTipThatChanges) {
  auto* button = new QPushButton;
  button->setToolTip(u"Play"_s);
  show(button);
  button->setToolTip(u"Pause"_s);
  EXPECT_EQ(accessibleName(button), u"Pause"_s);
}

TEST_F(AccessibleNamesTest, AControlThatShowsTextKeepsItAsItsName) {
  // uic sets the tooltip before the text.
  auto* button = new QPushButton;
  button->setToolTip(u"Writes the file"_s);
  button->setText(u"Save"_s);
  show(button);
  auto* label = new QLabel(u"Rate"_s);
  label->setToolTip(u"Speed multiplier"_s);
  show(label);
  button->setToolTip(u"Writes the file again"_s);

  EXPECT_EQ(accessibleName(button), u"Save"_s);
  EXPECT_EQ(accessibleName(label), u"Rate"_s);
}

TEST_F(AccessibleNamesTest, AButtonThatGainsAndLosesTextGoesBackToItsToolTip) {
  auto* button = new QPushButton;
  button->setToolTip(u"Record"_s);
  show(button);
  button->setText(u"Stop"_s);
  button->setToolTip(u"Stops the recording"_s);
  EXPECT_EQ(accessibleName(button), u"Stop"_s);
  button->setText(QString());
  button->setToolTip(u"Record again"_s);
  EXPECT_EQ(accessibleName(button), u"Record again"_s);
}

TEST_F(AccessibleNamesTest, ANameSetByHandWins) {
  auto* button = new QPushButton;
  button->setAccessibleName(u"Delete dataset"_s);
  button->setToolTip(u"Removes it from the session"_s);
  show(button);
  button->setToolTip(u"Nothing to remove"_s);
  EXPECT_EQ(accessibleName(button), u"Delete dataset"_s);
}

}  // namespace
