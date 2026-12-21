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
#include <QMenuBar>
#include <QPushButton>
#include <QScrollBar>
#include <QStringList>
#include <QTest>
#include <QTextDocument>
#include <QVBoxLayout>
#include <algorithm>

#include "MainWindow.h"
#include "PreferencesDialog.h"
#include "Theme.h"
#include "WidgetTuner.h"
#include "pj_widgets/DualOptionsWidget.h"
#include "pj_widgets/ScrubberBase.h"
#include "pj_widgets/ToggleSwitch.h"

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

// The controls under `root` without a name in plain words, panels not on screen yet included, each with its parent;
// `controls` counts all of them.
QStringList unnamedControls(QWidget& root, int& controls) {
  QStringList unnamed;
  for (QWidget* w : root.findChildren<QWidget*>()) {
    const bool control = qobject_cast<QAbstractButton*>(w) != nullptr || qobject_cast<QAbstractSlider*>(w) != nullptr ||
                         qobject_cast<QAbstractSpinBox*>(w) != nullptr || qobject_cast<QComboBox*>(w) != nullptr ||
                         qobject_cast<QLineEdit*>(w) != nullptr || qobject_cast<PJ::ScrubberBase*>(w) != nullptr ||
                         qobject_cast<PJ::ToggleSwitch*>(w) != nullptr ||
                         qobject_cast<PJ::DualOptionsWidget*>(w) != nullptr;
    // A control the mouse passes through is decoration (the search field's magnifying glass). Scroll bars, and what Qt
    // puts inside a combo, a spin box, a line edit or a menu bar, belong to the widget around them. The ingest bar's
    // second button gets its text and tooltip when an import offers a second action.
    const QWidget* parent = w->parentWidget();
    if (!control || w->testAttribute(Qt::WA_TransparentForMouseEvents) || qobject_cast<QScrollBar*>(w) != nullptr ||
        qobject_cast<const QComboBox*>(parent) != nullptr || qobject_cast<const QAbstractSpinBox*>(parent) != nullptr ||
        qobject_cast<const QLineEdit*>(parent) != nullptr || qobject_cast<const QMenuBar*>(parent) != nullptr ||
        w->objectName() == u"ingestSecondaryButton"_s) {
      continue;
    }
    ++controls;
    w->ensurePolished();
    QString name = accessibleName(w);
    // On Unix Qt names a combo by its value, elsewhere like any other widget: ask for the name that works everywhere.
    if (auto* combo = qobject_cast<QComboBox*>(w); combo != nullptr && name == combo->currentText()) {
      const QList<QLabel*> labels = w->parentWidget()->findChildren<QLabel*>(Qt::FindDirectChildrenOnly);
      const bool labelled = std::ranges::any_of(labels, [w](const QLabel* label) { return label->buddy() == w; });
      name = labelled ? u"by its label"_s : w->accessibleName() + w->toolTip();
    }
    if (name.isEmpty() || Qt::mightBeRichText(name)) {
      unnamed << QString::fromLatin1(w->metaObject()->className()) + u'#' + w->objectName() + u" in "_s +
                     w->parentWidget()->metaObject()->className() + u'#' + w->parentWidget()->objectName();
    }
  }
  return unnamed;
}

TEST_F(AccessibleNamesTest, EveryControlOfTheMainWindowHasOne) {
  PJ::MainWindow window;
  window.resize(1600, 860);
  window.show();
  QTest::qWait(50);

  int controls = 0;
  const QStringList unnamed = unnamedControls(window, controls);
  EXPECT_GT(controls, 60) << "the window did not build its panels";
  EXPECT_TRUE(unnamed.isEmpty()) << unnamed.size() << " of " << controls << " have none:\n  "
                                 << unnamed.join(u"\n  "_s).toStdString();
}

TEST_F(AccessibleNamesTest, EveryControlOfThePreferencesHasOne) {
  PJ::Theme theme;
  PJ::PreferencesDialog dialog(theme);
  dialog.show();

  int controls = 0;
  const QStringList unnamed = unnamedControls(dialog, controls);
  EXPECT_GT(controls, 30) << "the dialog did not build its pages";
  EXPECT_TRUE(unnamed.isEmpty()) << unnamed.size() << " of " << controls << " have none:\n  "
                                 << unnamed.join(u"\n  "_s).toStdString();
}

TEST_F(AccessibleNamesTest, ASwitchIsNamedByItsLabelNotItsToolTip) {
  // Every labelled checkbox of a plugin dialog becomes one.
  auto* toggle = new PJ::ToggleSwitch;
  toggle->setText(u"Use the message's timestamp"_s);
  toggle->setToolTip(u"Reads header.stamp"_s);
  show(toggle);
  EXPECT_EQ(accessibleName(toggle), u"Use the message's timestamp"_s);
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
