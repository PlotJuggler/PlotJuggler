// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MIT
// Tests for the dialog widget binding: the PjUiLoader widget vocabulary, the RangeSlider data binding (bounds, values,
// duration labels), the field-validity indicator (setFieldValid), and table sort keys (typed cells, rank ordering,
// ragged deliveries, sort indicator, header-click events).

#include <pj_widgets/ComboBox.h>
#include <pj_widgets/ComboBoxGradientDelegate.h>
#include <pj_widgets/CredentialsEditor.h>
#include <pj_widgets/DateRangePicker.h>
#include <pj_widgets/DualOptionsWidget.h>
#include <pj_widgets/RangeSlider.h>
#include <pj_widgets/Scrollbar.h>
#include <pj_widgets/ToggleSwitch.h>

#include <QAbstractScrollArea>
#include <QApplication>
#include <QBuffer>
#include <QButtonGroup>
#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateTimeEdit>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QImage>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSignalSpy>
#include <QSpacerItem>
#include <QSpinBox>
#include <QSplitter>
#include <QStyleOptionViewItem>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextList>
#include <QTextTable>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWidget>
#include <QWidgetAction>
#include <algorithm>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <pj_plugins/host/widget_data_view.hpp>
#include <pj_plugins/host/widget_event_builder.hpp>
#include <pj_plugins/host_qt/pj_ui_loader.hpp>
#include <pj_plugins/host_qt/widget_adapters.hpp>
#include <pj_plugins/host_qt/widget_binding.hpp>
#include <pj_plugins/sdk/widget_data.hpp>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "gtest/gtest.h"
#include "pj_widgets/FrameworkTokens.h"
#include "pj_widgets/SvgUtil.h"
using namespace Qt::StringLiterals;

namespace {

// The runner's shared main (cmake/test_mains/pj_test_main_gui.cpp) owns the QApplication; this only returns the
// instance.
QApplication* qapp() {
  return qobject_cast<QApplication*>(QCoreApplication::instance());
}

struct Event {
  std::string name;
  std::string json;
};

class UrlReceiver : public QObject {
  Q_OBJECT

 public slots:
  void open(const QUrl& url) {
    opened = url;
  }

 public:
  QUrl opened;
};

// Wires connectWidgetSignals to a recorder, to assert what the plugin would have received.
std::vector<Event>* recorder() {
  static std::vector<Event> events;
  return &events;
}

// PjUiLoader resolves the host's custom widget classes by name; plain Qt classes fall through to QUiLoader.
TEST(PjUiLoader, RegistersBuildingBlocks) {
  qapp();
  const QByteArray ui = R"(<?xml version="1.0" encoding="UTF-8"?>
<ui version="4.0">
 <class>Root</class>
 <widget class="QWidget" name="Root">
  <layout class="QVBoxLayout">
   <item><widget class="RangeSlider" name="rangeSlider"/></item>
   <item><widget class="DateRangePicker" name="datePicker"/></item>
   <item><widget class="CredentialsEditor" name="certContents"/></item>
   <item><widget class="PJ::ComboBox" name="pjCombo"/></item>
   <item><widget class="QLineEdit" name="plainEdit"/></item>
  </layout>
 </widget>
</ui>)";
  QByteArray data(ui);
  QBuffer buffer(&data);
  buffer.open(QIODevice::ReadOnly);
  PJ::PjUiLoader loader;
  QWidget* root = loader.load(&buffer);
  ASSERT_NE(root, nullptr);
  EXPECT_NE(root->findChild<PJ::RangeSlider*>("rangeSlider"), nullptr);
  EXPECT_NE(root->findChild<PJ::DateRangePicker*>("datePicker"), nullptr);
  EXPECT_NE(root->findChild<PJ::CredentialsEditor*>("certContents"), nullptr);
  // The canonical dropdown comes back as the real PJ::ComboBox (gradient popup), not the plain QComboBox the base
  // loader would create.
  EXPECT_NE(root->findChild<PJ::ComboBox*>("pjCombo"), nullptr);
  // A cert dialog addresses CredentialsEditor's inner inputs by name: they are reachable, so the plugin's
  // setText("certPath", ...) lands.
  EXPECT_NE(root->findChild<QLineEdit*>("certPath"), nullptr);
  EXPECT_NE(root->findChild<QLineEdit*>("apiKey"), nullptr);
  EXPECT_NE(root->findChild<QLineEdit*>("plainEdit"), nullptr);
  delete root;
}

// A plugin .ui that names a host SVG in a raw <iconset> gets the themed rendering: in the dark theme the authored
// #3D3D3D ink would be near-invisible on the dark dialog.
TEST(PjUiLoader, RetintsHostIconsets) {
  qapp();
  const QVariant saved_theme = PJ::appSettings().value(QString::fromLatin1(PJ::kThemeSettingsKey));
  PJ::appSettings().setValue(QString::fromLatin1(PJ::kThemeSettingsKey), u"dark"_s);
  const QByteArray ui = R"(<?xml version="1.0" encoding="UTF-8"?>
<ui version="4.0">
 <class>Root</class>
 <widget class="QWidget" name="Root">
  <layout class="QVBoxLayout">
   <item>
    <widget class="QPushButton" name="saveButton">
     <property name="icon">
      <iconset>
       <normaloff>:/resources/svg/save.svg</normaloff>:/resources/svg/save.svg</iconset>
     </property>
    </widget>
   </item>
  </layout>
 </widget>
</ui>)";
  QByteArray data(ui);
  QBuffer buffer(&data);
  buffer.open(QIODevice::ReadOnly);
  PJ::PjUiLoader loader;
  QWidget* root = loader.load(&buffer);
  ASSERT_NE(root, nullptr);
  auto* button = root->findChild<QPushButton*>("saveButton");
  ASSERT_NE(button, nullptr);

  // Every opaque pixel of the icon is in the theme's icon ink.
  const auto expectInk = [button](PJ::theme::Theme theme) {
    const QImage image = button->icon().pixmap(QSize(64, 64)).toImage();
    const QRgb ink = PJ::theme::iconInk(theme).rgb();
    int opaque = 0;
    int inked = 0;
    for (int y = 0; y < image.height(); ++y) {
      for (int x = 0; x < image.width(); ++x) {
        const QColor c = image.pixelColor(x, y);
        if (c.alpha() == 255) {
          ++opaque;
          inked += c.rgb() == ink ? 1 : 0;
        }
      }
    }
    EXPECT_GT(opaque, 0);
    EXPECT_EQ(inked, opaque);
  };
  expectInk(PJ::theme::Theme::Dark);

  // A long-lived panel re-tints on a theme switch.
  PJ::appSettings().setValue(QString::fromLatin1(PJ::kThemeSettingsKey), u"light"_s);
  PJ::PjUiLoader::retintHostIcons(root);
  expectInk(PJ::theme::Theme::Light);
  delete root;
  if (saved_theme.isValid()) {
    PJ::appSettings().setValue(QString::fromLatin1(PJ::kThemeSettingsKey), saved_theme);
  } else {
    PJ::appSettings().remove(QString::fromLatin1(PJ::kThemeSettingsKey));
  }
}

// Bounds and handle values are applied, and a time span turns on the floating duration labels.
TEST(WidgetBindingRangeSlider, AppliesBoundsValuesAndTimeSpan) {
  qapp();
  QWidget root;
  auto* slider = new PJ::RangeSlider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles, &root);
  slider->setObjectName("rangeSlider");

  PJ::WidgetData wd;
  wd.setRangeSliderBounds("rangeSlider", 0, 1000);
  wd.setRangeSliderValues("rangeSlider", 200, 800);
  wd.setRangeSliderTimeSpan("rangeSlider", 0, 1'000'000'000'000LL);
  PJ::WidgetDataView view(wd.toJson());
  PJ::applyWidgetData(&root, view);

  EXPECT_EQ(slider->getMaximun(), 1000);
  EXPECT_EQ(slider->getLowerValue(), 200);
  EXPECT_EQ(slider->getUpperValue(), 800);
  EXPECT_TRUE(slider->floatingLabelsVisible());
}

// The time span maps onto [minimum, maximum], whatever the minimum: a handle at either end reads the same as on a
// slider that starts at 0.
TEST(WidgetBindingRangeSlider, TimeLabelsFollowANonZeroMinimum) {
  qapp();
  QWidget root;
  auto* from_zero = new PJ::RangeSlider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles, &root);
  from_zero->setObjectName("fromZero");
  auto* shifted = new PJ::RangeSlider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles, &root);
  shifted->setObjectName("shifted");

  PJ::WidgetData wd;
  wd.setRangeSliderBounds("fromZero", 0, 100);
  wd.setRangeSliderTimeSpan("fromZero", 0, 100'000'000'000LL);
  wd.setRangeSliderBounds("shifted", 200, 300);
  wd.setRangeSliderTimeSpan("shifted", 0, 100'000'000'000LL);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  EXPECT_EQ(shifted->formatHandleValue(200), from_zero->formatHandleValue(0));
  EXPECT_EQ(shifted->formatHandleValue(250), from_zero->formatHandleValue(50));
  EXPECT_EQ(shifted->formatHandleValue(300), from_zero->formatHandleValue(100));
  EXPECT_NE(from_zero->formatHandleValue(0), from_zero->formatHandleValue(100));
}

// A programmatic apply never re-enters the plugin event path: the RangeSlider setters emit value-changed signals
// (setRange even resets both handles), and connectWidgetSignals forwards every emission as a
// rangeChanged event, which would cascade a full widget_data round trip per emission and make slider drags slow.
TEST(WidgetBindingRangeSlider, ApplyDoesNotFireEventCallback) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* slider = new PJ::RangeSlider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles, &root);
  slider->setObjectName("rangeSlider");
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  PJ::WidgetData wd;
  wd.setRangeSliderBounds("rangeSlider", 0, 1000);
  wd.setRangeSliderValues("rangeSlider", 200, 800);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  EXPECT_EQ(slider->getLowerValue(), 200);
  EXPECT_EQ(slider->getUpperValue(), 800);
  EXPECT_TRUE(recorder()->empty()) << "programmatic apply re-entered the event callback " << recorder()->size()
                                   << " time(s)";
}

// Re-applying an entry whose bounds already match does not reset the handle values: the whole rangeSlider entry rides
// every diff (values, bounds, span and markers share one key), so during a drag the bounds arrive unchanged every tick,
// and setRange would slam both handles to the extremes.
TEST(WidgetBindingRangeSlider, UnchangedBoundsReapplyKeepsHandleValues) {
  qapp();
  QWidget root;
  auto* slider = new PJ::RangeSlider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles, &root);
  slider->setObjectName("rangeSlider");

  PJ::WidgetData initial;
  initial.setRangeSliderBounds("rangeSlider", 0, 1000);
  initial.setRangeSliderValues("rangeSlider", 200, 800);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(initial.toJson()));
  ASSERT_EQ(slider->getLowerValue(), 200);
  ASSERT_EQ(slider->getUpperValue(), 800);

  PJ::WidgetData same_bounds;  // bounds only, unchanged — e.g. a diff where only markers moved
  same_bounds.setRangeSliderBounds("rangeSlider", 0, 1000);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(same_bounds.toJson()));

  EXPECT_EQ(slider->getLowerValue(), 200);
  EXPECT_EQ(slider->getUpperValue(), 800);
}

// Bounds wholly outside the slider's current ones (a plugin whose window moved on) are applied as sent.
TEST(WidgetBindingRangeSlider, BoundsPastTheCurrentOnesAreAppliedAsSent) {
  qapp();
  QWidget root;
  auto* slider = new PJ::RangeSlider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles, &root);
  slider->setObjectName("rangeSlider");

  for (const auto& [minimum, maximum] : {std::pair{200, 300}, std::pair{600, 900}, std::pair{10, 20}}) {
    PJ::WidgetData wd;
    wd.setRangeSliderBounds("rangeSlider", minimum, maximum);
    wd.setRangeSliderValues("rangeSlider", minimum + 2, maximum - 2);
    PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
    EXPECT_EQ(slider->getMinimun(), minimum);
    EXPECT_EQ(slider->getMaximun(), maximum);
    EXPECT_EQ(slider->getLowerValue(), minimum + 2);
    EXPECT_EQ(slider->getUpperValue(), maximum - 2);
  }
}

// An inverted pair is stored in order, so sending it again is no change either.
TEST(WidgetBindingRangeSlider, InvertedBoundsReapplyKeepsHandleValues) {
  qapp();
  QWidget root;
  auto* slider = new PJ::RangeSlider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles, &root);
  slider->setObjectName("rangeSlider");

  PJ::WidgetData initial;
  initial.setRangeSliderBounds("rangeSlider", 300, 200);
  initial.setRangeSliderValues("rangeSlider", 220, 280);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(initial.toJson()));

  PJ::WidgetData same_bounds;
  same_bounds.setRangeSliderBounds("rangeSlider", 300, 200);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(same_bounds.toJson()));

  EXPECT_EQ(slider->getMinimun(), 200);
  EXPECT_EQ(slider->getMaximun(), 300);
  EXPECT_EQ(slider->getLowerValue(), 220);
  EXPECT_EQ(slider->getUpperValue(), 280);
}

// Real bounds changes reset the handle values (setRangeSliderValues in the same tick restores them): the
// unchanged-bounds skip above must not swallow this.
TEST(WidgetBindingRangeSlider, ChangedBoundsStillResetHandleValues) {
  qapp();
  QWidget root;
  auto* slider = new PJ::RangeSlider(Qt::Horizontal, PJ::RangeSlider::kDoubleHandles, &root);
  slider->setObjectName("rangeSlider");

  PJ::WidgetData initial;
  initial.setRangeSliderBounds("rangeSlider", 0, 1000);
  initial.setRangeSliderValues("rangeSlider", 200, 800);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(initial.toJson()));

  PJ::WidgetData new_bounds;  // bounds only, CHANGED: values reset to the new range
  new_bounds.setRangeSliderBounds("rangeSlider", 0, 500);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(new_bounds.toJson()));

  EXPECT_EQ(slider->getMaximun(), 500);
  EXPECT_EQ(slider->getLowerValue(), 0);
  EXPECT_EQ(slider->getUpperValue(), 500);
}

// The plugin owns the rule and pushes {valid, tooltip}; the host renders the tooltip plus an outline when invalid and
// clears it when valid.
TEST(WidgetBindingFieldValidity, RendersTooltipAndBorder) {
  qapp();
  QWidget root;
  auto* edit = new QLineEdit(&root);
  edit->setObjectName("apiKey");

  PJ::WidgetData bad;
  bad.setFieldValid("apiKey", false, "invalid key");
  PJ::applyWidgetData(&root, PJ::WidgetDataView(bad.toJson()));
  EXPECT_EQ(edit->toolTip().toStdString(), "invalid key");
  // The invalid cue is a Highlight border and keeps the nominal background (never red).
  EXPECT_TRUE(edit->styleSheet().contains("border:")) << "invalid field should show a border cue";
  EXPECT_FALSE(edit->styleSheet().contains("background-color")) << "invalid field must not repaint its background";

  PJ::WidgetData good;
  good.setFieldValid("apiKey", true);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(good.toJson()));
  EXPECT_TRUE(edit->styleSheet().isEmpty()) << "valid field should clear the cue";
}

// Return in a docked line edit invokes the declared default exactly once and respects the disabled state.
TEST(WidgetBindingDefaultButton, ReturnClicksEnabledDefaultOnceAndIgnoresDisabledDefault) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* edit = new QLineEdit(&root);
  edit->setObjectName("input");
  auto* button = new QPushButton("Run", &root);
  button->setObjectName("run");
  button->setDefault(true);
  layout->addWidget(edit);
  layout->addWidget(button);
  int clicks = 0;
  PJ::connectWidgetSignals(&root, [&](const std::string& name, const std::string&) {
    if (name == "run") {
      ++clicks;
    }
  });
  root.show();
  edit->setFocus();
  QTest::keyClick(edit, Qt::Key_Return);
  EXPECT_EQ(clicks, 1);
  button->setEnabled(false);
  QTest::keyClick(edit, Qt::Key_Return);
  EXPECT_EQ(clicks, 1);
}

// Return does not activate a default action hidden by a plugin or a declarative visibility rule.
TEST(WidgetBindingDefaultButton, ReturnDoesNotClickHiddenDefault) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* edit = new QLineEdit(&root);
  edit->setObjectName("input");
  auto* button = new QPushButton("Run", &root);
  button->setObjectName("run");
  button->setDefault(true);
  layout->addWidget(edit);
  layout->addWidget(button);
  int clicks = 0;
  PJ::connectWidgetSignals(&root, [&](const std::string& name, const std::string&) {
    if (name == "run") {
      ++clicks;
    }
  });
  root.show();
  PJ::WidgetData data;
  data.setVisible("run", false);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(data.toJson()));
  ASSERT_TRUE(button->isHidden());
  edit->setFocus();
  QTest::keyClick(edit, Qt::Key_Return);
  EXPECT_EQ(clicks, 0) << "Return invoked an invisible plugin action";
}

// Moving a bound panel into a QDialog leaves only Qt's native Return dispatch active.
TEST(WidgetBindingDefaultButton, ReparentIntoDialogDoesNotDoubleClickDefault) {
  qapp();
  QDialog dialog;
  auto* panel = new QWidget;
  auto* layout = new QVBoxLayout(panel);
  auto* edit = new QLineEdit(panel);
  edit->setObjectName("input");
  auto* button = new QPushButton("Run", panel);
  button->setObjectName("run");
  button->setDefault(true);
  button->setAutoDefault(false);
  layout->addWidget(edit);
  layout->addWidget(button);
  int clicks = 0;
  PJ::connectWidgetSignals(panel, [&](const std::string& name, const std::string&) {
    if (name == "run") {
      ++clicks;
    }
  });
  auto* dialog_layout = new QVBoxLayout(&dialog);
  dialog_layout->addWidget(panel);
  button->setDefault(false);
  button->setDefault(true);
  dialog.show();
  edit->setFocus();
  QTest::keyClick(edit, Qt::Key_Return);
  EXPECT_EQ(clicks, 1);
}

// A presentation may move a plugin widget out of the panel tree (a side drawer hoisted next to the title bar). The
// root's pjHoistedWidgets property keeps by-name data reaching it; otherwise setVisible and setLabel on the moved
// widget would do nothing.
TEST(WidgetBindingHoisted, DataReachesAWidgetMovedOutOfTheRootTree) {
  qapp();
  QWidget window;
  auto* root = new QWidget(&window);
  auto* drawer = new QWidget(root);
  drawer->setObjectName("drawer");
  auto* label = new QLabel(drawer);
  label->setObjectName("drawerTitle");

  // The drawer leaves the root's subtree for a sibling slot.
  drawer->setParent(&window);
  ASSERT_EQ(root->findChild<QWidget*>("drawer"), nullptr) << "precondition: the plain lookup no longer finds it";
  root->setProperty(PJ::kHoistedWidgetsProperty, QVariantList{QVariant::fromValue<QObject*>(drawer)});

  PJ::WidgetData data;
  data.setVisible("drawer", false);
  data.setLabel("drawerTitle", "Conversations");
  PJ::applyWidgetData(root, PJ::WidgetDataView(data.toJson()));
  EXPECT_TRUE(drawer->isHidden()) << "the hoisted widget itself";
  EXPECT_EQ(label->text().toStdString(), "Conversations") << "and its children";
}

// --- pjFollowTail: transcripts open on, and follow, their newest lines ---

namespace {

QString numberedLines(int first, int last) {
  QString out;
  for (int i = first; i <= last; ++i) {
    out += QStringLiteral("line %1\n").arg(i);
  }
  return out;
}

void pushPlainText(QWidget* root, const char* name, const QString& text) {
  PJ::WidgetData data;
  data.setPlainText(name, text.toStdString());
  PJ::applyWidgetData(root, PJ::WidgetDataView(data.toJson()));
}

}  // namespace

TEST(WidgetBindingFollowTail, TranscriptOpensOnItsNewestLinesAndAReplacementLandsThereToo) {
  qapp();
  QWidget root;
  auto* transcript = new QPlainTextEdit(&root);
  transcript->setObjectName("transcript");
  transcript->setProperty("pjFollowTail", true);
  transcript->setFixedSize(300, 80);  // a few lines tall, so 200 lines have to scroll
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  pushPlainText(&root, "transcript", numberedLines(1, 200));
  QScrollBar* bar = transcript->verticalScrollBar();
  ASSERT_GT(bar->maximum(), 0);
  EXPECT_EQ(bar->value(), bar->maximum()) << "first population opens at the end, not at line 1";

  bar->setValue(0);                                             // the reader goes back to the start …
  pushPlainText(&root, "transcript", numberedLines(500, 700));  // … and another conversation is swapped in
  EXPECT_EQ(bar->value(), bar->maximum()) << "a replacement is a fresh transcript: newest lines again";
}

TEST(WidgetBindingFollowTail, GrowthKeepsAScrolledUpReaderInPlaceAndOffersTheWayBack) {
  qapp();
  QWidget root;
  auto* transcript = new QPlainTextEdit(&root);
  transcript->setObjectName("transcript");
  transcript->setProperty("pjFollowTail", true);
  transcript->setFixedSize(300, 80);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  pushPlainText(&root, "transcript", numberedLines(1, 200));
  QScrollBar* bar = transcript->verticalScrollBar();
  auto* overlay = transcript->viewport()->findChild<QWidget*>("tailFollowOverlay");
  ASSERT_NE(overlay, nullptr) << "the tagged transcript carries the jump-to-latest overlay";
  EXPECT_TRUE(overlay->isHidden()) << "nothing newer to go to while at the end";

  bar->setValue(10);
  EXPECT_FALSE(overlay->isHidden()) << "scrolled away from the end: the way back is offered";
  pushPlainText(&root, "transcript", numberedLines(1, 240));  // the transcript grows
  EXPECT_EQ(bar->value(), 10) << "growth does not yank a reader who is reading further up";
  // The app applies on a 20 Hz tick with the event loop running in between, and QPlainTextEdit adjusts its scroll range
  // lazily: a second growth after that adjustment must still leave the reader where they were.
  QTest::qWait(50);
  pushPlainText(&root, "transcript", numberedLines(1, 280));
  QTest::qWait(50);
  EXPECT_EQ(bar->value(), 10) << "nor after the lazy scroll-range adjustment has run";

  auto* button = overlay->findChild<QAbstractButton*>("tailFollowButton");
  ASSERT_NE(button, nullptr);
  button->click();
  EXPECT_EQ(bar->value(), bar->maximum());
  EXPECT_TRUE(overlay->isHidden());
}

// Growth while the reader sits at the end calls moveCursor(End) unconditionally, which collapsed a selection made near
// the tail.
TEST(WidgetBindingFollowTail, GrowthAtTheEndKeepsTheReadersSelection) {
  qapp();
  QWidget root;
  auto* transcript = new QPlainTextEdit(&root);
  transcript->setObjectName("transcript");
  transcript->setProperty("pjFollowTail", true);
  transcript->setFixedSize(300, 80);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  pushPlainText(&root, "transcript", numberedLines(1, 200));
  QScrollBar* bar = transcript->verticalScrollBar();
  ASSERT_EQ(bar->value(), bar->maximum());

  QTextCursor selection = transcript->textCursor();
  selection.movePosition(QTextCursor::End);
  selection.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, 8);  // "line 200"
  transcript->setTextCursor(selection);
  ASSERT_TRUE(transcript->textCursor().hasSelection());
  ASSERT_EQ(bar->value(), bar->maximum()) << "selecting the last line keeps the reader at the end";

  pushPlainText(&root, "transcript", numberedLines(1, 240));
  EXPECT_TRUE(transcript->textCursor().hasSelection()) << "growth collapsed the reader's selection";
}

// Lines that wrap: QPlainTextEdit lays blocks out lazily, so right after a wholesale setPlainText its scroll range
// reads low and "was the reader at the end?" comes out true for a reader who was not, and the next growth would yank
// them to the bottom. Growth is inserted, not re-set, so this cannot happen.
TEST(WidgetBindingFollowTail, WrappedLinesGrowingOverSeveralTicksKeepAScrolledUpReaderInPlace) {
  qapp();
  QWidget root;
  auto* transcript = new QPlainTextEdit(&root);
  transcript->setObjectName("transcript");
  transcript->setProperty("pjFollowTail", true);
  transcript->setFixedSize(300, 120);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  const auto long_lines = [](int first, int last) {
    QString out;
    for (int i = first; i <= last; ++i) {
      out += QStringLiteral("turn %1: ").arg(i) + QString(220, u'x') + u'\n';  // wraps several times at 300 px
    }
    return out;
  };
  pushPlainText(&root, "transcript", long_lines(1, 60));
  QTest::qWait(50);
  QScrollBar* bar = transcript->verticalScrollBar();
  ASSERT_GT(bar->maximum(), 20);
  bar->setValue(20);
  const int top_block_before = transcript->cursorForPosition(QPoint(0, 0)).blockNumber();

  for (int i = 61; i <= 66; ++i) {  // several growth ticks, event loop running in between
    pushPlainText(&root, "transcript", long_lines(1, i));
    QTest::qWait(30);
  }
  EXPECT_EQ(transcript->cursorForPosition(QPoint(0, 0)).blockNumber(), top_block_before)
      << "the reader's top line must not move while the transcript grows below them";
  EXPECT_LT(bar->value(), bar->maximum());
}

TEST(WidgetBindingFollowTail, UntaggedPlainTextStillOpensAtTheTop) {
  qapp();
  QWidget root;
  auto* doc = new QPlainTextEdit(&root);
  doc->setObjectName("doc");
  doc->setFixedSize(300, 80);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  pushPlainText(&root, "doc", numberedLines(1, 200));
  EXPECT_EQ(doc->verticalScrollBar()->value(), 0) << "document-style text keeps Qt's default";
}

// --- pjMarkdown: post-load promotion and rich transcript binding ---

namespace {

QTextBrowser* makeMarkdownTranscript(QWidget* root, const QString& name = u"transcript"_s) {
  auto* layout = new QVBoxLayout(root);
  auto* authored = new QPlainTextEdit(root);
  authored->setObjectName(name);
  authored->setProperty("pjMarkdown", true);
  authored->setProperty("pjFollowTail", true);
  authored->setFixedSize(420, 140);
  layout->addWidget(authored);
  PJ::adaptStyledWidgets(root);
  return root->findChild<QTextBrowser*>(name);
}

QTextCursor findText(QTextDocument* document, const QString& text) {
  QTextCursor cursor = document->find(text);
  EXPECT_FALSE(cursor.isNull()) << text.toStdString();
  return cursor;
}

}  // namespace

TEST(WidgetBindingMarkdown, PromotesOnlyOptedInChildAndPreservesBindingProperties) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* opted = new QPlainTextEdit(&root);
  opted->setObjectName("richTranscript");
  opted->setProperty("pjMarkdown", true);
  opted->setProperty("pjFollowTail", true);
  opted->setToolTip("rendered transcript");
  opted->setPlainText("authored fallback");
  layout->addWidget(opted);
  QPointer<QPlainTextEdit> old_opted(opted);

  auto* plain = new QPlainTextEdit(&root);
  plain->setObjectName("plainDocument");
  plain->setProperty("pjMarkdown", false);
  layout->addWidget(plain);

  PJ::adaptStyledWidgets(&root);

  EXPECT_TRUE(old_opted.isNull());
  auto* browser = root.findChild<QTextBrowser*>("richTranscript");
  ASSERT_NE(browser, nullptr);
  EXPECT_TRUE(browser->property("pjMarkdown").toBool());
  EXPECT_TRUE(browser->property("pjFollowTail").toBool());
  EXPECT_EQ(browser->toolTip(), u"rendered transcript"_s);
  EXPECT_EQ(browser->toPlainText(), u"authored fallback"_s);
  EXPECT_EQ(root.findChild<QPlainTextEdit*>("plainDocument"), plain)
      << "an untagged QPlainTextEdit keeps its class and behavior";
}

TEST(WidgetBindingMarkdown, RendersGitHubMarkdownUnicodeAndBlocksEmbeddedResources) {
  qapp();
  QWidget root;
  QTextBrowser* browser = makeMarkdownTranscript(&root);
  ASSERT_NE(browser, nullptr);

  const QString markdown =
      u"**bold text**\n\n- first item\n- second item\n\n"
      u"| Name | Value |\n| --- | ---: |\n| α | 42 |\n\n"
      u"```cpp\nprintf(\"✓\");\n```\n\n"
      u"<b>raw html</b> ![blocked](file:///etc/passwd)\n"_s;
  pushPlainText(&root, "transcript", markdown);

  QTextCursor bold = findText(browser->document(), u"bold text"_s);
  EXPECT_GT(bold.charFormat().fontWeight(), QFont::Normal);
  EXPECT_NE(findText(browser->document(), u"first item"_s).currentList(), nullptr);
  EXPECT_NE(findText(browser->document(), u"Value"_s).currentTable(), nullptr);
  QTextCursor code = findText(browser->document(), u"printf"_s);
  EXPECT_EQ(code.blockFormat().property(QTextFormat::BlockCodeFence).toString(), u"`"_s);
  EXPECT_EQ(code.blockFormat().property(QTextFormat::BlockCodeLanguage).toString(), u"cpp"_s);
  EXPECT_TRUE(code.charFormat().fontFamilies().toStringList().contains(u"monospace"_s))
      << "the Markdown importer requests the generic \"monospace\" family for a code fence "
         "(fontFixedPitch() is not set); QFontInfo would instead report whatever face the host actually "
         "resolved, which is environment-dependent";
  EXPECT_TRUE(browser->toPlainText().contains(u"✓"_s));
  EXPECT_TRUE(browser->toPlainText().contains(u"<b>raw html</b>"_s)) << "MarkdownNoHTML renders tags literally";
  EXPECT_TRUE(browser->document()
                  ->resource(QTextDocument::ImageResource, QUrl::fromLocalFile(u"/etc/passwd"_s))
                  .toByteArray()
                  .isEmpty());
  EXPECT_FALSE(browser->openLinks());
  EXPECT_FALSE(browser->openExternalLinks());
  EXPECT_TRUE(browser->isReadOnly());
  EXPECT_TRUE(browser->textInteractionFlags().testFlag(Qt::LinksAccessibleByMouse));
  EXPECT_TRUE(browser->textInteractionFlags().testFlag(Qt::LinksAccessibleByKeyboard));
}

// Markdown blocks a real readable image, not merely an invalid or missing image path.
TEST(WidgetBindingMarkdown, BlocksExistingLocalImageThatOrdinaryQtCanLoad) {
  qapp();
  QTemporaryDir dir;
  ASSERT_TRUE(dir.isValid());
  QImage png(2, 2, QImage::Format_RGB32);
  png.fill(Qt::red);
  const QString path = dir.filePath(u"valid.png"_s);
  ASSERT_TRUE(png.save(path));
  const QUrl url = QUrl::fromLocalFile(path);
  const QString control_path = dir.filePath(u"control.png"_s);
  ASSERT_TRUE(png.save(control_path));
  const auto contains_image = [](const QVariant& resource) {
    return !resource.value<QImage>().isNull() || !resource.value<QPixmap>().isNull() ||
           !QImage::fromData(resource.toByteArray()).isNull();
  };
  QTextDocument ordinary;
  ASSERT_TRUE(contains_image(ordinary.resource(QTextDocument::ImageResource, QUrl::fromLocalFile(control_path))));
  QWidget root;
  auto* browser = makeMarkdownTranscript(&root);
  ASSERT_NE(browser, nullptr);
  pushPlainText(&root, "transcript", u"![blocked](%1)"_s.arg(url.toString()));
  EXPECT_FALSE(contains_image(browser->document()->resource(QTextDocument::ImageResource, url)));
}

TEST(WidgetBindingMarkdown, ReparseCompletesStreamingMarkupAndIdenticalTextIsANoOp) {
  qapp();
  QWidget root;
  QTextBrowser* browser = makeMarkdownTranscript(&root);
  ASSERT_NE(browser, nullptr);

  pushPlainText(&root, "transcript", u"**Assistant:**\n\nThis is **streaming\n\n"_s);
  pushPlainText(&root, "transcript", u"**Assistant:**\n\nThis is **streaming**\n\n"_s);
  QTextCursor completed = findText(browser->document(), u"streaming"_s);
  EXPECT_GT(completed.charFormat().fontWeight(), QFont::Normal)
      << "the full Markdown source must be reparsed when closing syntax arrives";

  QSignalSpy changes(browser->document(), &QTextDocument::contentsChanged);
  pushPlainText(&root, "transcript", u"**Assistant:**\n\nThis is **streaming**\n\n"_s);
  EXPECT_EQ(changes.count(), 0) << "20 Hz identical payloads must not reset the rich document";
}

TEST(WidgetBindingMarkdown, PluginShapedTailRewritePreservesReaderAnchorAndSelection) {
  qapp();
  QWidget root;
  QTextBrowser* browser = makeMarkdownTranscript(&root);
  ASSERT_NE(browser, nullptr);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  QString stable = u"**User:**\n\nShow a program.\n\n**Assistant:**\n\n"_s;
  for (int i = 1; i <= 90; ++i) {
    stable += QStringLiteral("context line %1 with enough text to keep the transcript tall\n\n").arg(i);
  }
  const QString partial = stable + u"```cpp\nvoid write() {\n\n  emit(\"par\n\n```\n\n"_s;
  pushPlainText(&root, "transcript", partial);
  QTest::qWait(30);

  QTextCursor selected = findText(browser->document(), u"context line 20"_s);
  browser->setTextCursor(selected);
  browser->ensureCursorVisible();
  QScrollBar* bar = browser->verticalScrollBar();
  ASSERT_GT(bar->value(), 0);
  ASSERT_LT(bar->value(), bar->maximum());
  const int top_position = browser->cursorForPosition(QPoint(0, 0)).position();
  const QString selected_text = browser->textCursor().selectedText();

  const QString completed = stable + u"```cpp\nvoid write() {\n\n  emit(\"partial ✓\");\n\n```\n\n"_s;
  pushPlainText(&root, "transcript", completed);
  QTest::qWait(30);
  EXPECT_EQ(browser->textCursor().selectedText(), selected_text);
  EXPECT_EQ(browser->cursorForPosition(QPoint(0, 0)).position(), top_position)
      << "a full reparse that moves the synthetic closing fence keeps the rendered top anchor";
  EXPECT_LT(bar->value(), bar->maximum());
}

TEST(WidgetBindingMarkdown, StreamingFenceClosureMayShrinkSourceWithoutResettingReader) {
  qapp();
  QWidget root;
  QTextBrowser* browser = makeMarkdownTranscript(&root);
  ASSERT_NE(browser, nullptr);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  QString prefix;
  for (int i = 1; i <= 100; ++i) {
    prefix += QStringLiteral("line %1\n\n").arg(i);
  }
  pushPlainText(&root, "transcript", prefix + u"```cpp\nx\n``\n```\n\n"_s);
  QTextCursor selected = findText(browser->document(), u"line 25"_s);
  browser->setTextCursor(selected);
  browser->ensureCursorVisible();
  const int top_position = browser->cursorForPosition(QPoint(0, 0)).position();
  const QString selected_text = browser->textCursor().selectedText();

  // The streamed third backtick completes the real fence, so the renderer's temporary close disappears and the complete
  // source becomes shorter.
  pushPlainText(&root, "transcript", prefix + u"```cpp\nx\n```\n\n"_s);
  EXPECT_EQ(browser->textCursor().selectedText(), selected_text);
  EXPECT_EQ(browser->cursorForPosition(QPoint(0, 0)).position(), top_position);
}

TEST(WidgetBindingMarkdown, ReplacementAndEmptyConversationOpenAtTheEnd) {
  qapp();
  QWidget root;
  QTextBrowser* browser = makeMarkdownTranscript(&root);
  ASSERT_NE(browser, nullptr);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  pushPlainText(&root, "transcript", u"**Assistant:**\n\n"_s + numberedLines(1, 160));
  ASSERT_GT(browser->verticalScrollBar()->maximum(), 0);
  EXPECT_EQ(browser->verticalScrollBar()->value(), browser->verticalScrollBar()->maximum());

  browser->verticalScrollBar()->setValue(0);
  pushPlainText(&root, "transcript", u"**Different conversation:**\n\n"_s + numberedLines(500, 680));
  EXPECT_EQ(browser->verticalScrollBar()->value(), browser->verticalScrollBar()->maximum());

  pushPlainText(&root, "transcript", QString());
  EXPECT_TRUE(browser->toPlainText().isEmpty());
  EXPECT_EQ(browser->verticalScrollBar()->value(), browser->verticalScrollBar()->maximum());
}

TEST(WidgetBindingMarkdown, HttpLinkOpensOnlyThroughExplicitActivation) {
  qapp();
  QWidget root;
  QTextBrowser* browser = makeMarkdownTranscript(&root);
  ASSERT_NE(browser, nullptr);
  pushPlainText(&root, "transcript", u"[documentation](https://example.invalid/help)"_s);

  UrlReceiver http_receiver;
  UrlReceiver file_receiver;
  QDesktopServices::setUrlHandler(u"https"_s, &http_receiver, "open");
  QDesktopServices::setUrlHandler(u"file"_s, &file_receiver, "open");

  Q_EMIT browser->anchorClicked(QUrl(u"https://example.invalid/help"_s));
  Q_EMIT browser->anchorClicked(QUrl(u"file:///etc/passwd"_s));

  QDesktopServices::unsetUrlHandler(u"https"_s);
  QDesktopServices::unsetUrlHandler(u"file"_s);

  EXPECT_EQ(http_receiver.opened, QUrl(u"https://example.invalid/help"_s));
  EXPECT_EQ(file_receiver.opened, QUrl()) << "the production handler only opens http/https, so a file: link must "
                                             "never reach QDesktopServices";
  EXPECT_TRUE(browser->source().isEmpty()) << "the browser never navigates itself";
}

// --- Editable QComboBox handling ---

TEST(WidgetBindingCombo, EditableComboForwardsTypedTextAsTextChanged) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* combo = new QComboBox(&root);
  combo->setObjectName("comboUri");
  combo->setEditable(true);

  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  combo->setEditText("grpc+tls://my.server:6726");

  // At least one event carries the typed text under the "text" key, so the typed dispatcher routes it to onTextChanged.
  bool saw_text = false;
  for (const auto& ev : *recorder()) {
    if (ev.name != "comboUri") {
      continue;
    }
    auto j = nlohmann::json::parse(ev.json, nullptr, false);
    if (!j.is_discarded() && j.contains("text") && j["text"] == "grpc+tls://my.server:6726") {
      saw_text = true;
    }
  }
  EXPECT_TRUE(saw_text) << "editable combo edit-text must emit a text_changed event";
}

TEST(WidgetBindingCombo, EditableComboReflectsPluginText) {
  qapp();
  QWidget root;
  auto* combo = new QComboBox(&root);
  combo->setObjectName("comboUri");
  combo->setEditable(true);

  PJ::WidgetData wd;
  wd.setText("comboUri", "host.example:9999");
  PJ::WidgetDataView view(wd.toJson());
  PJ::applyWidgetData(&root, view);

  EXPECT_EQ(combo->currentText().toStdString(), "host.example:9999");
}

TEST(WidgetBindingCombo, NonEditableComboEmitsIndexNotText) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* combo = new QComboBox(&root);
  combo->setObjectName("mode");
  combo->addItems({"alpha", "beta", "gamma"});

  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  combo->setCurrentIndex(2);

  bool saw_index = false;
  for (const auto& ev : *recorder()) {
    if (ev.name != "mode") {
      continue;
    }
    auto j = nlohmann::json::parse(ev.json, nullptr, false);
    if (!j.is_discarded() && j.contains("current_index")) {
      saw_index = true;
      EXPECT_FALSE(j.contains("text")) << "non-editable combo must not masquerade as text";
    }
  }
  EXPECT_TRUE(saw_index) << "non-editable combo selection must emit an index event";
}

TEST(WidgetBindingCombo, IdenticalItemsPreserveTypedText) {
  // Re-applying the same item set does not clear an editable combo's line edit, which would bounce the caret to the end
  // while the user is typing.
  qapp();
  QWidget root;
  auto* combo = new QComboBox(&root);
  combo->setObjectName("c");
  combo->setEditable(true);
  combo->addItems({"alpha", "beta"});
  combo->setCurrentText("user.typed.host:1");

  PJ::WidgetData wd;
  wd.setItems("c", {"alpha", "beta"});  // same items, no text field
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  EXPECT_EQ(combo->currentText().toStdString(), "user.typed.host:1");
}

TEST(WidgetBindingCombo, ChangedItemsRebuild) {
  qapp();
  QWidget root;
  auto* combo = new QComboBox(&root);
  combo->setObjectName("c");
  combo->setEditable(true);
  combo->addItems({"alpha"});

  PJ::WidgetData wd;
  wd.setItems("c", {"alpha", "beta", "gamma"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  EXPECT_EQ(combo->count(), 3);
}

TEST(WidgetBindingRadioGroupAdapter, ConvertsSafePairAndPreservesRadioEvents) {
  qapp();
  recorder()->clear();

  QWidget root;
  auto* root_layout = new QVBoxLayout(&root);
  auto* row = new QWidget(&root);
  auto* row_layout = new QHBoxLayout(row);
  auto* frame = new QRadioButton(u"Frame"_s, row);
  frame->setObjectName("frameMode");
  frame->setChecked(true);
  auto* arrow = new QRadioButton(u"Arrow"_s, row);
  arrow->setObjectName("arrowMode");
  auto* group = new QButtonGroup(row);
  group->addButton(frame);
  group->addButton(arrow);
  row_layout->addWidget(frame);
  row_layout->addWidget(arrow);
  root_layout->addWidget(row);

  PJ::adaptRadioGroups(&root);

  auto* dual = row->findChild<PJ::DualOptionsWidget*>();
  ASSERT_NE(dual, nullptr);
  EXPECT_TRUE(frame->isHidden());
  EXPECT_TRUE(arrow->isHidden());
  EXPECT_EQ(dual->selectedIndex(), 0);
  EXPECT_EQ(dual->accessibleName(), u"Frame / Arrow"_s);

  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  dual->setSelectedIndex(1);

  EXPECT_TRUE(arrow->isChecked());
  EXPECT_FALSE(frame->isChecked());
  bool saw_arrow_checked = false;
  for (const auto& ev : *recorder()) {
    if (ev.name != "arrowMode") {
      continue;
    }
    const auto j = nlohmann::json::parse(ev.json, nullptr, false);
    saw_arrow_checked = !j.is_discarded() && j.value("checked", false);
  }
  EXPECT_TRUE(saw_arrow_checked) << "the hidden original radio button must still drive plugin onToggled callbacks";
}

TEST(WidgetBindingRadioGroupAdapter, WidgetDataSyncsVisibleDualOptionsWidget) {
  qapp();

  QWidget root;
  auto* row_layout = new QHBoxLayout(&root);
  auto* frame = new QRadioButton(u"Frame"_s, &root);
  frame->setObjectName("frameMode");
  frame->setChecked(true);
  auto* arrow = new QRadioButton(u"Arrow"_s, &root);
  arrow->setObjectName("arrowMode");
  auto* group = new QButtonGroup(&root);
  group->addButton(frame);
  group->addButton(arrow);
  row_layout->addWidget(frame);
  row_layout->addWidget(arrow);

  PJ::adaptRadioGroups(&root);
  auto* dual = root.findChild<PJ::DualOptionsWidget*>();
  ASSERT_NE(dual, nullptr);
  ASSERT_EQ(dual->selectedIndex(), 0);

  PJ::WidgetData wd;
  wd.setChecked("arrowMode", true);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  EXPECT_TRUE(frame->isHidden());
  EXPECT_TRUE(arrow->isHidden());
  EXPECT_TRUE(arrow->isChecked());
  EXPECT_EQ(dual->selectedIndex(), 1);
}

TEST(WidgetBindingRadioGroupAdapter, ConvertsAfterInitialWidgetDataSelectsRadio) {
  qapp();

  QWidget root;
  auto* row_layout = new QHBoxLayout(&root);
  auto* frame = new QRadioButton(u"Frame"_s, &root);
  frame->setObjectName("frameMode");
  auto* arrow = new QRadioButton(u"Arrow"_s, &root);
  arrow->setObjectName("arrowMode");
  auto* group = new QButtonGroup(&root);
  group->addButton(frame);
  group->addButton(arrow);
  row_layout->addWidget(frame);
  row_layout->addWidget(arrow);

  PJ::adaptRadioGroups(&root);
  EXPECT_EQ(root.findChild<PJ::DualOptionsWidget*>(), nullptr)
      << "no-selection pairs stay untouched until plugin data chooses an option";

  PJ::WidgetData wd;
  wd.setChecked("arrowMode", true);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  auto* dual = root.findChild<PJ::DualOptionsWidget*>();
  ASSERT_NE(dual, nullptr);
  EXPECT_TRUE(frame->isHidden());
  EXPECT_TRUE(arrow->isHidden());
  EXPECT_EQ(dual->selectedIndex(), 1);
}

TEST(WidgetBindingRadioGroupAdapter, ConvertsPairEmbeddedInMixedBoxRow) {
  qapp();

  QWidget root;
  auto* row_layout = new QHBoxLayout(&root);
  auto* label = new QLabel(u"Timestamp:"_s, &root);
  auto* publish = new QRadioButton(u"publish"_s, &root);
  publish->setObjectName("publishTimestamp");
  publish->setChecked(true);
  auto* log = new QRadioButton(u"log"_s, &root);
  log->setObjectName("logTimestamp");
  auto* group = new QButtonGroup(&root);
  group->addButton(publish);
  group->addButton(log);
  auto* header = new QCheckBox(u"Use timestamp inside message (header)"_s, &root);
  row_layout->addWidget(label);
  row_layout->addWidget(publish);
  row_layout->addWidget(log);
  row_layout->addStretch();
  row_layout->addWidget(header);

  PJ::adaptRadioGroups(&root);

  auto* dual = root.findChild<PJ::DualOptionsWidget*>();
  ASSERT_NE(dual, nullptr);
  EXPECT_TRUE(publish->isHidden());
  EXPECT_TRUE(log->isHidden());
  EXPECT_FALSE(label->isHidden());
  EXPECT_FALSE(header->isHidden());
  EXPECT_EQ(dual->selectedIndex(), 0);
}

TEST(WidgetBindingRadioGroupAdapter, LeavesUngroupedTwoRadioRowUntouched) {
  qapp();

  QWidget root;
  auto* row_layout = new QHBoxLayout(&root);
  auto* first = new QRadioButton(u"First"_s, &root);
  first->setChecked(true);
  auto* second = new QRadioButton(u"Second"_s, &root);
  row_layout->addWidget(first);
  row_layout->addWidget(second);

  PJ::adaptRadioGroups(&root);

  EXPECT_EQ(root.findChild<PJ::DualOptionsWidget*>(), nullptr);
  EXPECT_FALSE(first->isHidden());
  EXPECT_FALSE(second->isHidden());
}

TEST(WidgetBindingRadioGroupAdapter, ConvertsButtonGroupsInsideNestedLayouts) {
  qapp();

  QWidget root;
  auto* outer_layout = new QVBoxLayout(&root);

  auto* array_row = new QHBoxLayout();
  auto* spin = new QSpinBox(&root);
  auto* clamp = new QRadioButton(u"Clamp"_s, &root);
  auto* skip = new QRadioButton(u"Skip"_s, &root);
  auto* array_group = new QButtonGroup(&root);
  array_group->addButton(clamp);
  array_group->addButton(skip);
  skip->setChecked(true);
  array_row->addWidget(new QLabel(u"When an array size exceeds:"_s, &root));
  array_row->addWidget(spin);
  array_row->addStretch();
  array_row->addWidget(clamp);
  array_row->addWidget(skip);
  outer_layout->addLayout(array_row);

  auto* timestamp_row = new QHBoxLayout();
  auto* publish = new QRadioButton(u"publish"_s, &root);
  auto* log = new QRadioButton(u"log"_s, &root);
  auto* timestamp_group = new QButtonGroup(&root);
  timestamp_group->addButton(publish);
  timestamp_group->addButton(log);
  publish->setChecked(true);
  timestamp_row->addWidget(new QLabel(u"Timestamp:"_s, &root));
  timestamp_row->addWidget(publish);
  timestamp_row->addWidget(log);
  timestamp_row->addStretch();
  timestamp_row->addWidget(new QCheckBox(u"Use timestamp inside message (header)"_s, &root));
  outer_layout->addLayout(timestamp_row);

  PJ::adaptRadioGroups(&root);

  const auto duals = root.findChildren<PJ::DualOptionsWidget*>();
  ASSERT_EQ(duals.size(), 2);
  EXPECT_TRUE(clamp->isHidden());
  EXPECT_TRUE(skip->isHidden());
  EXPECT_TRUE(publish->isHidden());
  EXPECT_TRUE(log->isHidden());
}

TEST(WidgetBindingRadioGroupAdapter, ConvertsIndependentButtonGroupsSharingParent) {
  qapp();

  QWidget root;
  auto* row_layout = new QHBoxLayout(&root);
  auto* publish = new QRadioButton(u"publish"_s, &root);
  auto* log = new QRadioButton(u"log"_s, &root);
  auto* clamp = new QRadioButton(u"Clamp"_s, &root);
  auto* skip = new QRadioButton(u"Skip"_s, &root);
  auto* timestamp_group = new QButtonGroup(&root);
  timestamp_group->addButton(publish);
  timestamp_group->addButton(log);
  auto* overflow_group = new QButtonGroup(&root);
  overflow_group->addButton(clamp);
  overflow_group->addButton(skip);
  publish->setChecked(true);
  skip->setChecked(true);
  row_layout->addWidget(new QLabel(u"Timestamp:"_s, &root));
  row_layout->addWidget(publish);
  row_layout->addWidget(log);
  row_layout->addStretch();
  row_layout->addWidget(new QLabel(u"When an array size exceeds:"_s, &root));
  row_layout->addWidget(clamp);
  row_layout->addWidget(skip);

  PJ::adaptRadioGroups(&root);

  const auto duals = root.findChildren<PJ::DualOptionsWidget*>();
  ASSERT_EQ(duals.size(), 2);
  EXPECT_TRUE(publish->isHidden());
  EXPECT_TRUE(log->isHidden());
  EXPECT_TRUE(clamp->isHidden());
  EXPECT_TRUE(skip->isHidden());
}

TEST(WidgetBindingRadioGroupAdapter, ConvertsGroupedPairInsideGridRow) {
  qapp();

  QWidget root;
  auto* grid = new QGridLayout(&root);
  auto* spin = new QSpinBox(&root);
  auto* clamp = new QRadioButton(u"Clamp"_s, &root);
  auto* skip = new QRadioButton(u"Skip"_s, &root);
  skip->setChecked(true);
  auto* overflow_group = new QButtonGroup(&root);
  overflow_group->addButton(clamp);
  overflow_group->addButton(skip);
  grid->addWidget(new QLabel(u"When an array size exceeds:"_s, &root), 0, 0);
  grid->addWidget(spin, 0, 1);
  grid->addItem(
      new QSpacerItem(
          PJ::theme::space(PJ::theme::Space::Section), PJ::theme::space(PJ::theme::Space::Tight),
          QSizePolicy::Expanding, QSizePolicy::Minimum),
      0, 2);
  grid->addWidget(clamp, 0, 3);
  grid->addWidget(skip, 0, 4);
  grid->addWidget(new QCheckBox(u"Use timestamp inside message (header)"_s, &root), 1, 0, 1, 5);

  PJ::adaptRadioGroups(&root);

  auto* dual = root.findChild<PJ::DualOptionsWidget*>();
  ASSERT_NE(dual, nullptr);
  EXPECT_TRUE(clamp->isHidden());
  EXPECT_TRUE(skip->isHidden());
  EXPECT_EQ(dual->selectedIndex(), 1);
}

TEST(WidgetBindingRadioGroupAdapter, LeavesUngroupedLargerRadioSetUntouched) {
  qapp();

  QWidget root;
  auto* row_layout = new QHBoxLayout(&root);
  auto* a = new QRadioButton(u"A"_s, &root);
  a->setChecked(true);
  auto* b = new QRadioButton(u"B"_s, &root);
  auto* c = new QRadioButton(u"C"_s, &root);
  auto* d = new QRadioButton(u"D"_s, &root);
  row_layout->addWidget(a);
  row_layout->addWidget(b);
  row_layout->addWidget(c);
  row_layout->addWidget(d);

  PJ::adaptRadioGroups(&root);

  EXPECT_EQ(root.findChild<PJ::DualOptionsWidget*>(), nullptr);
  EXPECT_FALSE(a->isHidden());
  EXPECT_FALSE(b->isHidden());
  EXPECT_FALSE(c->isHidden());
  EXPECT_FALSE(d->isHidden());
}

TEST(WidgetBindingRadioGroupAdapter, ConvertsExplicitThreeButtonGroup) {
  qapp();

  QWidget root;
  auto* row_layout = new QHBoxLayout(&root);
  auto* contains = new QRadioButton(u"Contains"_s, &root);
  contains->setObjectName("filterContains");
  auto* wildcard = new QRadioButton(u"Wildcard"_s, &root);
  wildcard->setObjectName("filterWildcard");
  wildcard->setChecked(true);
  auto* regexp = new QRadioButton(u"RegExp"_s, &root);
  regexp->setObjectName("filterRegExp");
  auto* group = new QButtonGroup(&root);
  group->addButton(contains);
  group->addButton(wildcard);
  group->addButton(regexp);
  row_layout->addWidget(contains);
  row_layout->addWidget(wildcard);
  row_layout->addWidget(regexp);

  PJ::adaptRadioGroups(&root);

  auto* dual = root.findChild<PJ::DualOptionsWidget*>();
  ASSERT_NE(dual, nullptr);
  EXPECT_EQ(dual->optionCount(), 3);
  EXPECT_TRUE(contains->isHidden());
  EXPECT_TRUE(wildcard->isHidden());
  EXPECT_TRUE(regexp->isHidden());
  EXPECT_EQ(dual->selectedIndex(), 1);

  dual->setSelectedIndex(2);
  EXPECT_TRUE(regexp->isChecked());
  EXPECT_FALSE(wildcard->isChecked());

  PJ::WidgetData wd;
  wd.setChecked("filterContains", true);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  EXPECT_EQ(dual->selectedIndex(), 0);
  EXPECT_TRUE(contains->isHidden());
}

TEST(WidgetCheckBoxAdapter, ConvertsCheckBoxToLabeledToggleAndPreservesEvents) {
  qapp();
  recorder()->clear();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* check = new QCheckBox(u"Enable streaming"_s, &root);
  check->setObjectName("enableStreaming");
  layout->addWidget(check);

  PJ::adaptCheckBoxes(&root);

  auto* toggle = root.findChild<PJ::ToggleSwitch*>();
  ASSERT_NE(toggle, nullptr);
  EXPECT_TRUE(check->isHidden());
  EXPECT_EQ(toggle->text(), u"Enable streaming"_s);
  EXPECT_EQ(toggle->labelSide(), PJ::ToggleSwitch::LabelSide::Left);
  EXPECT_FALSE(toggle->isChecked());

  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  // Flipping the toggle emits `toggled` only once its slide animation settles, so the test waits, then asserts the
  // hidden checkbox followed and drove the plugin callback.
  toggle->setChecked(true);
  QTest::qWait(300);

  EXPECT_TRUE(check->isChecked());
  bool saw_checked = false;
  for (const auto& ev : *recorder()) {
    if (ev.name != "enableStreaming") {
      continue;
    }
    const auto j = nlohmann::json::parse(ev.json, nullptr, false);
    saw_checked = !j.is_discarded() && j.value("checked", false);
  }
  EXPECT_TRUE(saw_checked) << "the hidden original checkbox must still drive plugin onToggled callbacks";
}

TEST(WidgetCheckBoxAdapter, WidgetDataSyncsToggle) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* check = new QCheckBox(u"Loop"_s, &root);
  check->setObjectName("loop");
  layout->addWidget(check);

  PJ::adaptCheckBoxes(&root);
  auto* toggle = root.findChild<PJ::ToggleSwitch*>();
  ASSERT_NE(toggle, nullptr);
  ASSERT_FALSE(toggle->isChecked());

  PJ::WidgetData wd;
  wd.setChecked("loop", true);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  EXPECT_TRUE(check->isHidden());
  EXPECT_TRUE(check->isChecked());
  EXPECT_TRUE(toggle->isChecked());
}

TEST(WidgetCheckBoxAdapter, LeavesTristateCheckBoxUntouched) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* check = new QCheckBox(u"Partial"_s, &root);
  check->setTristate(true);
  layout->addWidget(check);

  PJ::adaptCheckBoxes(&root);

  EXPECT_EQ(root.findChild<PJ::ToggleSwitch*>(), nullptr);
  EXPECT_FALSE(check->isHidden());
}

TEST(WidgetCheckBoxAdapter, LeavesTextlessCheckBoxUntouched) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* check = new QCheckBox(&root);  // no label
  layout->addWidget(check);

  PJ::adaptCheckBoxes(&root);

  EXPECT_EQ(root.findChild<PJ::ToggleSwitch*>(), nullptr);
  EXPECT_FALSE(check->isHidden());
}

TEST(WidgetCheckBoxAdapter, LeavesHostCompositeInternalCheckBoxUntouched) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  // CredentialsEditor owns an internal "allow insecure" checkbox: the adapter treats composites as opaque and leaves
  // their internals alone.
  auto* creds = new PJ::CredentialsEditor(&root);
  layout->addWidget(creds);

  PJ::adaptCheckBoxes(&root);

  for (auto* cb : creds->findChildren<QCheckBox*>()) {
    EXPECT_EQ(cb->property("_pj_toggle_switch").value<QObject*>(), nullptr);
    EXPECT_FALSE(cb->isHidden());
  }
}

TEST(WidgetComboBoxAdapter, UpgradesPlainComboBoxInPlacePreservingState) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* combo = new QComboBox(&root);
  combo->setObjectName("mode");
  combo->addItems({u"a"_s, u"b"_s, u"c"_s});
  combo->setCurrentIndex(2);
  layout->addWidget(combo);

  PJ::adaptComboBoxes(&root);

  // The same widget object: model and current index survive (no swap).
  EXPECT_EQ(root.findChild<QComboBox*>("mode"), combo);
  EXPECT_EQ(combo->count(), 3);
  EXPECT_EQ(combo->currentIndex(), 2);
  // The gradient delegate is installed.
  EXPECT_NE(qobject_cast<PJ::ComboBoxGradientDelegate*>(combo->itemDelegate()), nullptr);
}

TEST(WidgetComboBoxAdapter, LeavesPromotedComboBoxStyled) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* combo = new PJ::ComboBox(&root);  // already promoted in the .ui
  layout->addWidget(combo);

  PJ::adaptComboBoxes(&root);

  // Still its own class, still gradient-styled (from its constructor).
  EXPECT_NE(qobject_cast<PJ::ComboBox*>(root.findChild<QComboBox*>()), nullptr);
  EXPECT_NE(qobject_cast<PJ::ComboBoxGradientDelegate*>(combo->itemDelegate()), nullptr);
}

// Full-width tabs (a document-mode tab bar): a tab bar gets the whole pane width only in documentMode, and Qt's
// setDocumentMode(true) resets QTabBar::expanding to false during the .ui load, so the QTabWidget binding re-asserts
// expanding on apply or document-mode tabs stop stretching. Pins both halves.
TEST(WidgetBindingTabWidget, DocumentModeSurvivesLoadAndApplyRestoresExpanding) {
  qapp();
  const QByteArray ui = R"(<?xml version="1.0" encoding="UTF-8"?>
<ui version="4.0">
 <class>Root</class>
 <widget class="QWidget" name="Root">
  <layout class="QVBoxLayout">
   <item>
    <widget class="QTabWidget" name="filterTabs">
     <property name="documentMode"><bool>true</bool></property>
     <widget class="QWidget" name="basicTab">
      <attribute name="title"><string>Basic</string></attribute>
      <layout class="QVBoxLayout"/>
     </widget>
     <widget class="QWidget" name="advancedTab">
      <attribute name="title"><string>Advanced</string></attribute>
      <layout class="QVBoxLayout"/>
     </widget>
    </widget>
   </item>
  </layout>
 </widget>
</ui>)";
  QByteArray data(ui);
  QBuffer buffer(&data);
  buffer.open(QIODevice::ReadOnly);
  PJ::PjUiLoader loader;
  QWidget* root = loader.load(&buffer);
  ASSERT_NE(root, nullptr);
  auto* tabs = root->findChild<QTabWidget*>("filterTabs");
  ASSERT_NE(tabs, nullptr);
  EXPECT_TRUE(tabs->documentMode()) << "QUiLoader must honor the .ui documentMode property";
  EXPECT_FALSE(tabs->tabBar()->expanding()) << "precondition: setDocumentMode(true) resets expanding";
  EXPECT_TRUE(tabs->tabBar()->drawBase()) << "precondition: Qt defaults to drawing the tab-bar base";

  PJ::WidgetData wd;
  wd.setTabIndex("filterTabs", 1);
  PJ::applyWidgetData(root, PJ::WidgetDataView(wd.toJson()));

  EXPECT_TRUE(tabs->tabBar()->expanding()) << "apply must re-assert expanding after the documentMode reset";
  EXPECT_FALSE(tabs->tabBar()->drawBase())
      << "apply must drop the document-mode base line (stray line over the unselected tab)";
  EXPECT_EQ(tabs->currentIndex(), 1);
  delete root;
}

// --- adaptScrollAreas ---

// A QScrollArea under root gets one horizontal and one vertical PJ::Scrollbar in reserved-gutter placement (the native
// bars keep their AsNeeded policy, still reserving the layout gutter; the pill is their visual), and a second call adds
// no duplicates.
TEST(WidgetScrollAreaAdapter, AttachesHAndVScrollbarsInGutterPlacement) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* area = new QScrollArea(&root);
  auto* inner = new QWidget();
  inner->setMinimumSize(2000, 2000);
  area->setWidget(inner);
  layout->addWidget(area);

  PJ::adaptScrollAreas(&root);

  const auto scrollbars = root.findChildren<PJ::Scrollbar*>();
  ASSERT_EQ(scrollbars.size(), 2) << "expect one H + one V Scrollbar per area";
  for (const auto* pill : scrollbars) {
    EXPECT_EQ(pill->placement(), PJ::Scrollbar::Placement::kReservedGutter)
        << "adapted areas must use the reserved gutter, never the content-covering overlay";
  }

  EXPECT_EQ(area->horizontalScrollBarPolicy(), Qt::ScrollBarAsNeeded)
      << "gutter placement must leave the horizontal policy untouched (the bar reserves the gutter)";
  EXPECT_EQ(area->verticalScrollBarPolicy(), Qt::ScrollBarAsNeeded)
      << "gutter placement must leave the vertical policy untouched (the bar reserves the gutter)";

  // Idempotent: a second call adds no scrollbars.
  PJ::adaptScrollAreas(&root);
  EXPECT_EQ(root.findChildren<PJ::Scrollbar*>().size(), 2)
      << "pjScrollbarAttached marker must prevent duplicate overlays";
}

// A pjScrollbarAutoHide=false property on the area propagates to both pills, which go straight to the shown state (full
// opacity).
TEST(WidgetScrollAreaAdapter, PropagatesAutoHideFalseConfig) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* area = new QScrollArea(&root);
  auto* inner = new QWidget();
  inner->setMinimumSize(2000, 2000);
  area->setWidget(inner);
  area->setProperty("pjScrollbarAutoHide", false);
  layout->addWidget(area);

  PJ::adaptScrollAreas(&root);

  const auto scrollbars = root.findChildren<PJ::Scrollbar*>();
  ASSERT_EQ(scrollbars.size(), 2);
  for (auto* sb : scrollbars) {
    EXPECT_TRUE(sb->isShown()) << "auto-hide=false must force the pill to the shown state immediately";
  }
}

// A plugin that pinned an axis to ScrollBarAlwaysOn wants a persistent native bar there: adaptScrollAreas skips that
// axis (no pill, policy untouched) and still adapts the other.
TEST(WidgetScrollAreaAdapter, RespectsAlwaysOnPolicyPerAxis) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* area = new QScrollArea(&root);
  auto* inner = new QWidget();
  inner->setMinimumSize(2000, 2000);
  area->setWidget(inner);
  area->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOn);  // plugin wants the native V bar
  layout->addWidget(area);

  PJ::adaptScrollAreas(&root);

  EXPECT_EQ(root.findChildren<PJ::Scrollbar*>().size(), 1) << "only the horizontal (default) axis is adapted";
  EXPECT_EQ(area->verticalScrollBarPolicy(), Qt::ScrollBarAlwaysOn) << "pinned AlwaysOn vertical bar is left untouched";
  EXPECT_EQ(area->horizontalScrollBarPolicy(), Qt::ScrollBarAsNeeded)
      << "default horizontal axis gets a gutter pill with its policy untouched";
}

// An axis pinned ScrollBarAlwaysOff is deliberately suppressed (the reflow-based "never scroll this way" pattern, a
// widgetResizable page): no gutter ever appears there, so adaptScrollAreas skips it and still adapts the other axis.
TEST(WidgetScrollAreaAdapter, SkipsAlwaysOffAxis) {
  qapp();

  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* area = new QScrollArea(&root);
  auto* inner = new QWidget();
  inner->setMinimumSize(2000, 2000);
  area->setWidget(inner);
  area->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);  // suppressed axis
  layout->addWidget(area);

  PJ::adaptScrollAreas(&root);

  const auto scrollbars = root.findChildren<PJ::Scrollbar*>();
  ASSERT_EQ(scrollbars.size(), 1) << "only the vertical (default) axis is adapted";
  EXPECT_EQ(scrollbars.front()->orientation(), Qt::Vertical);
  EXPECT_EQ(area->horizontalScrollBarPolicy(), Qt::ScrollBarAlwaysOff) << "the suppressed axis stays suppressed";
}

// setDateTime and setDateTimeRange land on a QDateTimeEdit (range first, so the value is not clamped by a stale default
// range).
TEST(WidgetBindingDateTime, AppliesValueAndRange) {
  qapp();
  QWidget root;
  auto* edit = new QDateTimeEdit(&root);
  edit->setObjectName("startTime");

  PJ::WidgetData wd;
  wd.setDateTime("startTime", "2026-05-21T13:45:00");
  wd.setDateTimeRange("startTime", "2026-05-01T00:00:00", "2026-06-01T00:00:00");
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  EXPECT_EQ(edit->dateTime(), QDateTime::fromString(u"2026-05-21T13:45:00"_s, Qt::ISODate));
  EXPECT_EQ(edit->minimumDateTime(), QDateTime::fromString(u"2026-05-01T00:00:00"_s, Qt::ISODate));
  EXPECT_EQ(edit->maximumDateTime(), QDateTime::fromString(u"2026-06-01T00:00:00"_s, Qt::ISODate));
}

// An edited QDateTimeEdit reports back as a datetime_iso event, so the typed dispatcher routes it to onDateTimeChanged.
TEST(WidgetBindingDateTime, UserEditEmitsDateTimeIso) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* edit = new QDateTimeEdit(&root);
  edit->setObjectName("startTime");

  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  edit->setDateTime(QDateTime::fromString(u"2026-01-02T03:04:05"_s, Qt::ISODate));

  bool saw_datetime = false;
  for (const auto& ev : *recorder()) {
    if (ev.name != "startTime") {
      continue;
    }
    auto j = nlohmann::json::parse(ev.json, nullptr, false);
    if (!j.is_discarded() && j.contains("datetime_iso") && j["datetime_iso"] == "2026-01-02T03:04:05") {
      saw_datetime = true;
    }
  }
  EXPECT_TRUE(saw_datetime) << "QDateTimeEdit edit must emit a datetime_iso event";
}

// Editors whose display format carries milliseconds round-trip them (the event serializes with ISODateWithMs;
// whole-second values stay bare).
TEST(WidgetBindingDateTime, MillisecondEditorEmitsFractionalSeconds) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* edit = new QDateTimeEdit(&root);
  edit->setObjectName("stamp");
  edit->setDisplayFormat(u"yyyy-MM-dd HH:mm:ss.zzz"_s);

  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  edit->setDateTime(QDateTime::fromString(u"2026-01-02T03:04:05.678"_s, Qt::ISODateWithMs));

  bool saw_ms = false;
  for (const auto& ev : *recorder()) {
    if (ev.name != "stamp") {
      continue;
    }
    auto j = nlohmann::json::parse(ev.json, nullptr, false);
    if (!j.is_discarded() && j.contains("datetime_iso") && j["datetime_iso"] == "2026-01-02T03:04:05.678") {
      saw_ms = true;
    }
  }
  EXPECT_TRUE(saw_ms) << "ms-precision editors must not truncate fractional seconds";
}

// --- Table sort keys (typed cells riding the dialog protocol) ---
//
// Every sort below runs through QTableWidgetItem::operator<: QTableWidget::sortItems and a sorting-enabled header click
// both end in QTableModel::sort's std::stable_sort. Qt implements DescendingOrder by swapping the operands of the same
// operator< (QTableModel::itemGreaterThan is `right < left`), so descending is the exact reverse of ascending: the
// keyless "text rank" flips from the bottom to the top of the view.

// Widget-data JSON for one table as a plugin delivery produces it: display rows plus the sparse per-column sort keys.
// Returned dump()ed, so every test round-trips the real C-ABI wire encoding (a string); nlohmann's dump() serializes a
// NaN or Inf double as JSON null, so such a key arrives at the host as a keyless cell.
std::string tableJson(
    const char* name, const std::vector<std::vector<std::string>>& rows,
    const nlohmann::json& column_values = nlohmann::json()) {
  nlohmann::json d;
  const std::size_t cols = rows.empty() ? 0 : rows.front().size();
  nlohmann::json headers = nlohmann::json::array();
  for (std::size_t c = 0; c < cols; ++c) {
    headers.push_back("H" + std::to_string(c));
  }
  d[name]["headers"] = headers;
  d[name]["rows"] = rows;
  if (!column_values.is_null()) {
    d[name]["column_values"] = column_values;
  }
  return d.dump();
}

// Top-to-bottom text of one column: the current view order after any sort.
std::vector<std::string> columnTexts(const QTableWidget* tw, int col) {
  std::vector<std::string> out;
  for (int r = 0; r < tw->rowCount(); ++r) {
    const QTableWidgetItem* item = tw->item(r, col);
    out.push_back(item != nullptr ? item->text().toStdString() : std::string());
  }
  return out;
}

TEST(WidgetBindingTableDelete, DeletableTableInstallsDelegateAndEmitsPluginRow) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  layout->addWidget(tw);

  PJ::WidgetData wd;
  wd.setTableHeaders("tbl", {"Topic"});
  wd.setTableRows("tbl", std::vector<std::vector<std::string>>{{"first"}, {"second"}});
  wd.setListItemsDeletable("tbl", true);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  EXPECT_TRUE(tw->property("pj_deletable").toBool());

  auto* default_delegate = tw->itemDelegate();
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });
  ASSERT_NE(tw->itemDelegate(), default_delegate) << "deletable tables need the row-delete delegate";

  // Plugin row 1 goes to visual row 0. The delegate emits the delivered plugin index carried by kPluginRowRole, not the
  // visual row after sorting.
  tw->sortItems(0, Qt::DescendingOrder);
  ASSERT_EQ(tw->item(0, 0)->text(), u"second"_s);

  root.resize(500, 300);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));
  const QRect cell = tw->visualItemRect(tw->item(0, 0));
  ASSERT_FALSE(cell.isEmpty());
  const QPoint trash_pos(cell.right() - 14, cell.center().y());
  ASSERT_TRUE(tw->viewport()->rect().contains(trash_pos));
  QTest::mouseClick(tw->viewport(), Qt::LeftButton, Qt::NoModifier, trash_pos);

  const std::string expected = PJ::WidgetEventBuilder::itemDeleteRequested(1);
  bool saw_delete = false;
  for (const auto& ev : *recorder()) {
    if (ev.name == "tbl" && ev.json == expected) {
      saw_delete = true;
    }
  }
  EXPECT_TRUE(saw_delete) << "trash click must emit itemDeleteRequested(plugin row)";
}

TEST(WidgetBindingTableDelete, ThreeColumnTableUsesDeleteAffordanceOnlyInLastColumn) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  layout->addWidget(tw);

  PJ::WidgetData wd;
  wd.setTableHeaders("tbl", {"Source", "Type", "Primary"});
  wd.setTableRows("tbl", std::vector<std::vector<std::string>>{{"", "", ""}, {"", "", ""}});
  wd.setListItemsDeletable("tbl", true);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  root.resize(720, 320);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  auto* delegate = tw->itemDelegate();
  ASSERT_NE(delegate, nullptr);
  QStyleOptionViewItem option;
  option.rect = QRect(0, 0, 120, 40);
  option.state = QStyle::State_Enabled;
  option.palette = tw->palette();
  option.font = tw->font();
  option.fontMetrics = QFontMetrics(option.font);
  option.widget = tw;

  QStyledItemDelegate baseline_delegate(tw);
  for (int row = 0; row < tw->rowCount(); ++row) {
    int affordance_count = 0;
    for (int column = 0; column < tw->columnCount(); ++column) {
      const QModelIndex index = tw->model()->index(row, column);
      const QSize baseline_hint = baseline_delegate.sizeHint(option, index);
      const QSize deletable_hint = delegate->sizeHint(option, index);
      const bool has_trash = deletable_hint.width() > baseline_hint.width();
      EXPECT_EQ(has_trash, column == tw->columnCount() - 1) << "row " << row << ", column " << column;
      affordance_count += has_trash ? 1 : 0;
    }
    EXPECT_EQ(affordance_count, 1) << "each row should paint exactly one trash affordance";
  }

  const auto delete_event_count = []() {
    int count = 0;
    for (const auto& ev : *recorder()) {
      if (ev.name != "tbl") {
        continue;
      }
      const auto json = nlohmann::json::parse(ev.json, nullptr, false);
      if (!json.is_discarded() && json.contains("item_delete_index")) {
        ++count;
      }
    }
    return count;
  };

  constexpr int kTargetRow = 1;
  for (int column = 0; column < tw->columnCount() - 1; ++column) {
    const QRect cell = tw->visualItemRect(tw->item(kTargetRow, column));
    ASSERT_FALSE(cell.isEmpty());
    recorder()->clear();
    QTest::mouseClick(tw->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(cell.right() - 14, cell.center().y()));
    EXPECT_EQ(delete_event_count(), 0) << "a trailing click in column " << column << " must not request deletion";
  }

  const QRect last_cell = tw->visualItemRect(tw->item(kTargetRow, tw->columnCount() - 1));
  ASSERT_FALSE(last_cell.isEmpty());
  recorder()->clear();
  QTest::mouseClick(
      tw->viewport(), Qt::LeftButton, Qt::NoModifier, QPoint(last_cell.right() - 14, last_cell.center().y()));
  ASSERT_EQ(delete_event_count(), 1);
  EXPECT_EQ(recorder()->back().name, "tbl");
  EXPECT_EQ(recorder()->back().json, PJ::WidgetEventBuilder::itemDeleteRequested(kTargetRow));
}

// --- Row tooltip on elision (ListRowDeleteDelegate::helpEvent) ---
//
// Direct delegate invocation with a hand-built QStyleOptionViewItem, as
// ThreeColumnTableUsesDeleteAffordanceOnlyInLastColumn does for sizeHint: helpEvent needs no live tooltip popup or
// event-loop spin.

TEST(WidgetBindingListTooltip, ElidedRowReportsTooltipShortRowReportsNone) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* lw = new QListWidget(&root);
  lw->setObjectName("lst");
  layout->addWidget(lw);

  const std::string long_text = "a row label far too long to fit a narrow list without eliding";
  PJ::WidgetData wd;
  wd.setListItems("lst", {long_text, "short"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  PJ::connectWidgetSignals(&root, [](const std::string&, const std::string&) {});

  auto* delegate = lw->itemDelegate();
  ASSERT_NE(delegate, nullptr);

  QStyleOptionViewItem option;
  option.state = QStyle::State_Enabled;
  option.palette = lw->palette();
  option.font = lw->font();
  option.fontMetrics = QFontMetrics(option.font);
  option.widget = lw;

  // Not pj_deletable: the budget is the full row width, with no icon reservation.
  option.rect = QRect(0, 0, 60, 20);  // far narrower than the long row's text
  const QModelIndex wide_index = lw->model()->index(0, 0);
  QHelpEvent wide_help(QEvent::ToolTip, QPoint(5, 5), QPoint(5, 5));
  EXPECT_TRUE(delegate->helpEvent(&wide_help, lw, option, wide_index)) << "an elided row must answer its own tooltip";

  option.rect = QRect(0, 0, 200, 20);  // comfortably fits "short"
  const QModelIndex short_index = lw->model()->index(1, 0);
  QHelpEvent short_help(QEvent::ToolTip, QPoint(5, 5), QPoint(5, 5));
  EXPECT_FALSE(delegate->helpEvent(&short_help, lw, option, short_index)) << "a row that fits shows no tooltip";
}

// A pj_deletable list reserves the icon width from the same budget the trash icon paints into: a row that would fit
// without the icon still reports a tooltip once the reservation is counted.
TEST(WidgetBindingListTooltip, DeletableListReservesIconWidthFromTheTooltipBudgetToo) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* lw = new QListWidget(&root);
  lw->setObjectName("lst");
  layout->addWidget(lw);

  PJ::WidgetData wd;
  wd.setListItems("lst", {"just fits without the trash icon"});
  wd.setListItemsDeletable("lst", true);
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  PJ::connectWidgetSignals(&root, [](const std::string&, const std::string&) {});

  auto* delegate = lw->itemDelegate();
  ASSERT_NE(delegate, nullptr);
  const QModelIndex index = lw->model()->index(0, 0);

  QStyleOptionViewItem option;
  option.state = QStyle::State_Enabled;
  option.palette = lw->palette();
  option.font = lw->font();
  option.fontMetrics = QFontMetrics(option.font);
  option.widget = lw;
  // Wide enough for the bare text, not for the text plus the icon's reserved width.
  const int text_width = option.fontMetrics.horizontalAdvance(QString::fromUtf8("just fits without the trash icon"));
  option.rect = QRect(0, 0, text_width + 4, 20);

  QHelpEvent help(QEvent::ToolTip, QPoint(5, 5), QPoint(5, 5));
  EXPECT_TRUE(delegate->helpEvent(&help, lw, option, index))
      << "the icon reservation must be counted even though the bare text alone would fit";
}

namespace {
void sendToolTipThroughViewport(QAbstractItemView* view, QPoint pos) {
  QHelpEvent help(QEvent::ToolTip, pos, view->viewport()->mapToGlobal(pos));
  QApplication::sendEvent(view->viewport(), &help);
}
}  // namespace

// Where no cell is (below the last row, an empty view), Qt hands helpEvent indexAt(pos): an invalid index with no
// model. QStyledItemDelegate does not clear the role data of the last cell it styled for it, so after a paint an
// empty-area tooltip would show that cell's text.
TEST(WidgetBindingListTooltip, EmptyAreaBelowTheRowsShowsNoTooltip) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* lw = new QListWidget(&root);
  lw->setObjectName("lst");
  layout->addWidget(lw);
  PJ::WidgetData wd;
  wd.setListItems("lst", {"first", "second"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  PJ::connectWidgetSignals(&root, [](const std::string&, const std::string&) {});
  root.resize(300, 300);
  root.show();
  (void)root.grab();  // paints every row through the delegate

  const QPoint below_rows(10, lw->viewport()->height() - 5);
  const QModelIndex index = lw->indexAt(below_rows);
  ASSERT_FALSE(index.isValid());
  const QStyleOptionViewItem option;
  QHelpEvent help(QEvent::ToolTip, below_rows, lw->viewport()->mapToGlobal(below_rows));
  EXPECT_FALSE(lw->itemDelegate()->helpEvent(&help, lw, option, index));

  sendToolTipThroughViewport(lw, below_rows);  // the path the tooltip timer takes; a crash fails the test
}

TEST(WidgetBindingListTooltip, ToolTipOverAnEmptyTableDoesNotCrash) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  layout->addWidget(tw);
  PJ::WidgetData wd;
  wd.setTableHeaders("tbl", {"Topic", "Type"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  PJ::connectWidgetSignals(&root, [](const std::string&, const std::string&) {});
  root.resize(300, 300);
  root.show();

  ASSERT_EQ(tw->rowCount(), 0);
  sendToolTipThroughViewport(tw, tw->viewport()->rect().center());
}

// --- Row context menu (pj_context_actions) ---

TEST(WidgetBindingListContextMenu, AbsentPropertyLeavesTheDefaultContextMenuPolicy) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* lw = new QListWidget(&root);
  lw->setObjectName("lst");
  layout->addWidget(lw);

  PJ::WidgetData wd;
  wd.setListItems("lst", {"a", "b"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  PJ::connectWidgetSignals(&root, [](const std::string&, const std::string&) {});

  EXPECT_NE(lw->contextMenuPolicy(), Qt::CustomContextMenu) << "today's behaviour: no menu, no policy change";
}

TEST(WidgetBindingListContextMenu, MalformedClauseIsSkippedRestBuildsAndFiresWithPluginIndex) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* lw = new QListWidget(&root);
  lw->setObjectName("lst");
  layout->addWidget(lw);

  PJ::WidgetData wd;
  // Delivered order [first, second]; the sorted view flips them, so a menu choice reports the delivered index (0), not
  // the view row (1).
  wd.setListItems("lst", {"first", "second"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  lw->setSortingEnabled(true);
  // "broken" (no '=') is skipped; "rename" and "remove" still build, in order.
  lw->setProperty("pj_context_actions", u"broken;rename=Rename;remove=Remove"_s);
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });
  EXPECT_EQ(lw->contextMenuPolicy(), Qt::CustomContextMenu);

  lw->sortItems(Qt::DescendingOrder);
  ASSERT_EQ(lw->item(0)->text(), u"second"_s) << "view order now differs from delivered order";

  root.resize(300, 200);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));
  const QRect cell = lw->visualItemRect(lw->item(0));
  ASSERT_FALSE(cell.isEmpty());

  // QMenu::exec() blocks: the popup is opened, inspected, and its first entry clicked once the nested event loop it
  // starts begins pumping.
  QTimer::singleShot(0, &root, [&]() {
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_NE(menu, nullptr);
    EXPECT_EQ(menu->objectName(), u"PJMenu"_s);
    const auto actions = menu->actions();
    ASSERT_EQ(actions.size(), 2) << "the malformed clause must not block the well-formed ones";
    const auto label_of = [](QAction* action) {
      auto* widget_action = qobject_cast<QWidgetAction*>(action);
      return widget_action != nullptr ? qobject_cast<QPushButton*>(widget_action->defaultWidget())->text() : QString();
    };
    EXPECT_EQ(label_of(actions[0]), u"Rename"_s);
    EXPECT_EQ(label_of(actions[1]), u"Remove"_s);
    qobject_cast<QPushButton*>(qobject_cast<QWidgetAction*>(actions[0])->defaultWidget())->click();
  });
  lw->customContextMenuRequested(cell.center());

  ASSERT_FALSE(recorder()->empty());
  EXPECT_EQ(recorder()->back().name, "lst");
  // View row 0 is "second", delivered at index 1: the event carries that delivered index, not the view row the click
  // landed on.
  EXPECT_EQ(recorder()->back().json, PJ::WidgetEventBuilder::itemContextAction(1, "rename"))
      << "must report the delivered-order index, not the sorted view row";
}

TEST(WidgetBindingListContextMenu, EmptyAreaShowsNoMenu) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* lw = new QListWidget(&root);
  lw->setObjectName("lst");
  layout->addWidget(lw);

  PJ::WidgetData wd;
  wd.setListItems("lst", {"only"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  lw->setProperty("pj_context_actions", u"rename=Rename"_s);
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  root.resize(300, 200);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  // Below the single row there is no item under the cursor, so no menu, and exec() is never entered (it would hang the
  // test).
  lw->customContextMenuRequested(QPoint(10, 190));
  EXPECT_TRUE(recorder()->empty());
}

// A panel tick during the menu's nested loop can deliver a new listItems payload, which rebuilds the list and deletes
// the row the menu was opened on. Choosing an action afterwards must not fire for a row that no longer exists, nor
// dereference the item that held it.
TEST(WidgetBindingListContextMenu, RowReplacedWhileMenuIsOpenFiresNoAction) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* lw = new QListWidget(&root);
  lw->setObjectName("lst");
  layout->addWidget(lw);

  PJ::WidgetData wd;
  wd.setListItems("lst", {"first", "second"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  lw->setProperty("pj_context_actions", u"rename=Rename"_s);
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  root.resize(300, 200);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));
  const QRect cell = lw->visualItemRect(lw->item(1));
  ASSERT_FALSE(cell.isEmpty());

  QTimer::singleShot(0, &root, [&]() {
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_NE(menu, nullptr);
    // The tick: a shorter list replaces the rows under the open menu.
    PJ::WidgetData replacement;
    replacement.setListItems("lst", {"only"});
    PJ::applyWidgetData(&root, PJ::WidgetDataView(replacement.toJson()));
    ASSERT_EQ(lw->count(), 1);
    qobject_cast<QPushButton*>(qobject_cast<QWidgetAction*>(menu->actions()[0])->defaultWidget())->click();
  });
  lw->customContextMenuRequested(cell.center());

  // The right-click's own selection change is still reported; the action is not.
  for (const Event& event : *recorder()) {
    EXPECT_EQ(event.json.find("item_context_action"), std::string::npos)
        << "fired " << event.json << " for a row that vanished under the menu";
  }
}

// setCurrentItem() on the right-clicked row emits itemSelectionChanged synchronously, and the plugin's reply can
// replace the list before the menu opens: the row is resolved through the model, never through the item pointer the
// click handed over.
TEST(WidgetBindingListContextMenu, RowReplacedBySelectionReplyFiresNoAction) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* lw = new QListWidget(&root);
  lw->setObjectName("lst");
  layout->addWidget(lw);

  PJ::WidgetData wd;
  wd.setListItems("lst", {"first", "second"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  lw->setProperty("pj_context_actions", u"rename=Rename"_s);
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });
  // The plugin's synchronous reply to the selection change: a shorter list.
  QObject::connect(lw, &QListWidget::itemSelectionChanged, &root, [&]() {
    PJ::WidgetData replacement;
    replacement.setListItems("lst", {"only"});
    PJ::applyWidgetData(&root, PJ::WidgetDataView(replacement.toJson()));
  });

  root.resize(300, 200);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));
  const QRect cell = lw->visualItemRect(lw->item(1));
  ASSERT_FALSE(cell.isEmpty());

  QTimer::singleShot(0, &root, [&]() {
    auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    ASSERT_NE(menu, nullptr);
    qobject_cast<QPushButton*>(qobject_cast<QWidgetAction*>(menu->actions()[0])->defaultWidget())->click();
  });
  lw->customContextMenuRequested(cell.center());

  for (const Event& event : *recorder()) {
    EXPECT_EQ(event.json.find("item_context_action"), std::string::npos)
        << "fired " << event.json << " for a row the selection reply replaced";
  }
}

TEST(WidgetBindingChartPlaceholder, EmptyTextHidesAndChangedTextRemeasuresSerieslessFrame) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* frame = new QFrame(&root);
  frame->setObjectName("preview");
  frame->setFixedSize(800, 200);
  layout->addWidget(frame);

  root.resize(900, 300);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  PJ::WidgetData short_message;
  short_message.setChartPlaceholder("preview", "boom");
  PJ::applyWidgetData(&root, PJ::WidgetDataView(short_message.toJson()));

  auto* overlay = frame->findChild<QLabel*>(u"chartPlaceholderOverlay"_s, Qt::FindDirectChildrenOnly);
  ASSERT_NE(overlay, nullptr);
  EXPECT_EQ(overlay->text(), u"boom"_s);
  EXPECT_TRUE(overlay->isVisibleTo(frame));
  const int short_width = overlay->width();
  ASSERT_GT(short_width, 0);

  PJ::WidgetData empty_message;
  empty_message.setChartPlaceholder("preview", "");
  PJ::applyWidgetData(&root, PJ::WidgetDataView(empty_message.toJson()));
  EXPECT_TRUE(overlay->isHidden()) << "an empty chart placeholder is the command to hide the HUD";

  const QString long_text = u"This subsequent placeholder message is substantially longer than boom"_s;
  PJ::WidgetData long_message;
  long_message.setChartPlaceholder("preview", long_text.toStdString());
  PJ::applyWidgetData(&root, PJ::WidgetDataView(long_message.toJson()));

  EXPECT_EQ(overlay->text(), long_text);
  EXPECT_TRUE(overlay->isVisibleTo(frame));
  EXPECT_GT(overlay->width(), short_width) << "a text change at fixed host size must invalidate the cached measurement";
}

// A .ui that hides the horizontal header still needs its columns to span the viewport: the row-delete trash sits at the
// cell's right edge, so a column frozen at Qt's default section width parks the icon mid-row, over the text.
TEST(WidgetBindingTableDelete, HiddenHeaderStillSpansTheViewport) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  tw->horizontalHeader()->hide();
  layout->addWidget(tw);

  PJ::WidgetData wd;
  wd.setTableHeaders("tbl", {"Topic"});
  wd.setTableRows("tbl", std::vector<std::vector<std::string>>{{"test/cos/value"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  root.resize(500, 300);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  EXPECT_EQ(tw->columnWidth(0), tw->viewport()->width())
      << "the single column of a headerless table must fill the viewport";

  // Widening the panel widens the column with it. A hidden QHeaderView never receives the resize event its own stretch
  // logic reacts to, which is what left rows stranded at a fraction of the table width.
  root.resize(1100, 300);
  QTest::qWait(50);
  EXPECT_EQ(tw->columnWidth(0), tw->viewport()->width()) << "the column must follow the table as it widens";

  root.resize(400, 300);
  QTest::qWait(50);
  EXPECT_EQ(tw->columnWidth(0), tw->viewport()->width()) << "the column must follow the table as it narrows";
}

// Every column of a headerless table shares the width, not just the last one (which would leave the leading columns at
// Qt's default section size).
TEST(WidgetBindingTableDelete, HiddenHeaderSpreadsEveryColumnAcrossTheViewport) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  tw->horizontalHeader()->hide();
  layout->addWidget(tw);

  PJ::WidgetData wd;
  wd.setTableHeaders("tbl", {"Topic", "Type"});
  wd.setTableRows("tbl", std::vector<std::vector<std::string>>{{"test/cos/value", "double"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  root.resize(900, 300);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  EXPECT_EQ(tw->columnWidth(0) + tw->columnWidth(1), tw->viewport()->width())
      << "the columns together must span the viewport";
  EXPECT_GT(tw->columnWidth(0), 200) << "a leading column must not stay at the default section width";
}

// Keyed cells order by value, not by rendered text: a text sort of "720", "7", "65" gives 65, 7, 720 ascending.
TEST(WidgetBindingTableSort, NumericKeysSortNumericallyBothDirections) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"720"}, {"7"}, {"65"}}, {{"0", {720, 7, 65}}})));
  ASSERT_EQ(tw->rowCount(), 3);

  tw->sortItems(0, Qt::AscendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"7", "65", "720"}));
  EXPECT_NE(columnTexts(tw, 0), (std::vector<std::string>{"65", "7", "720"})) << "must not be the string order";

  tw->sortItems(0, Qt::DescendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"720", "65", "7"}));
}

// A plugin that sends no column_values keeps the legacy lexicographic text order (the escape hatch for text-only
// tables).
TEST(WidgetBindingTableSort, NoColumnValuesKeepsLexicographicOrder) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"720"}, {"7"}, {"65"}})));
  ASSERT_EQ(tw->rowCount(), 3);

  tw->sortItems(0, Qt::AscendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"65", "7", "720"}));
}

// Hidden key: identical-looking date texts sort by their int64 keys, so a column can display one thing and order by
// another.
TEST(WidgetBindingTableSort, HiddenKeysOverrideTextOrder) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  // The keys deliberately disagree with the texts' lexicographic order.
  const std::string wire = tableJson("tbl", {{"2026-07-01"}, {"2026-06-30"}, {"2026-07-02"}}, {{"0", {300, 100, 200}}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wire));
  ASSERT_EQ(tw->rowCount(), 3);

  tw->sortItems(0, Qt::AscendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"2026-06-30", "2026-07-02", "2026-07-01"}));

  tw->sortItems(0, Qt::DescendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"2026-07-01", "2026-07-02", "2026-06-30"}));
}

// int64 exactness: these two keys collapse to the same double, so a comparator (or JSON decode) that coerces through
// double would tie them and stable_sort would keep the delivered a, b order; only an exact integer compare gives b, a.
TEST(WidgetBindingTableSort, Int64KeysCompareExactlyWithoutDoubleCoercion) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  const std::string wire = tableJson("tbl", {{"a"}, {"b"}}, {{"0", {1780000000000000124ULL, 1780000000000000123ULL}}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wire));
  ASSERT_EQ(tw->rowCount(), 2);

  tw->sortItems(0, Qt::AscendingOrder);
  // ...123 < ...124 exactly; a double tie (or a text compare "a" < "b") would both leave a, b.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"b", "a"}));
}

// Cross-signedness: the wire decodes 2^64-1 as uint64 and -5 as int64 in one column; std::cmp_less orders them exactly
// (an int64 cast would wrap the max to -1, a uint64 cast would wrap -5 huge, both misplacing a row).
TEST(WidgetBindingTableSort, CrossSignednessIntegerCompareIsExact) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  const std::string wire = tableJson("tbl", {{"umax"}, {"neg"}, {"three"}}, {{"0", {18446744073709551615ULL, -5, 3}}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wire));
  ASSERT_EQ(tw->rowCount(), 3);

  tw->sortItems(0, Qt::AscendingOrder);
  // Exact order -5 < 3 < 2^64-1. An int64-wrapped compare would give neg, umax, three; a uint64-wrapped one three, neg,
  // umax; a text compare max, neg, three.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"neg", "three", "umax"}));
}

// Keyless cells among keyed ones ("N/A"): null keys take the text rank, which sits after every number ascending and
// first descending, because Qt reverses by swapping operator<'s operands, flipping the rank order wholesale.
TEST(WidgetBindingTableSort, KeylessCellsRankAfterNumbersAscendingFirstDescending) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  const std::string wire = tableJson("tbl", {{"N/A"}, {"10"}, {"5"}, {"Aardvark"}}, {{"0", {nullptr, 10, 5, nullptr}}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wire));
  ASSERT_EQ(tw->rowCount(), 4);

  tw->sortItems(0, Qt::AscendingOrder);
  // Numbers by value first, then the keyless cells ordered among themselves by text.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"5", "10", "Aardvark", "N/A"}));

  tw->sortItems(0, Qt::DescendingOrder);
  // The exact reverse of the ascending order: keyless (reverse text) first, then numbers descending.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"N/A", "Aardvark", "10", "5"}));
}

// Wire fidelity: a NaN sort key does not survive dump() (it serializes as JSON null), so it behaves as a keyless cell,
// interleaving with other keyless cells by text, not as the comparator's dedicated NaN rank.
TEST(WidgetBindingTableSort, NanKeyArrivesAsNullAndSortsInTextRank) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  const nlohmann::json cols = {{"0", {std::numeric_limits<double>::quiet_NaN(), nullptr, 5.0}}};
  const std::string wire = tableJson("tbl", {{"zz-nan"}, {"aa"}, {"5"}}, cols);
  // Premise: the dumped wire carries null where the NaN was; no NaN reaches the host.
  ASSERT_TRUE(nlohmann::json::parse(wire)["tbl"]["column_values"]["0"][0].is_null());

  PJ::applyWidgetData(&root, PJ::WidgetDataView(wire));
  ASSERT_EQ(tw->rowCount(), 3);

  tw->sortItems(0, Qt::AscendingOrder);
  // An in-process NaN would hold its own rank before the keyless cells ("5", "zz-nan", "aa"); off the wire it is
  // keyless, so it orders by text among them.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"5", "aa", "zz-nan"}));
}

// A column mixing integer and float keys is rejected wholesale (no exact order exists across uint64 and double): the
// whole column falls back to text.
TEST(WidgetBindingTableSort, MixedIntAndFloatColumnFallsBackToTextOrder) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"2.5"}, {"10"}, {"3"}}, {{"0", {2.5, 10, 3}}})));
  ASSERT_EQ(tw->rowCount(), 3);

  tw->sortItems(0, Qt::AscendingOrder);
  // Text order, not the numeric 2.5, 3, 10: the mixed column's keys are ignored.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"10", "2.5", "3"}));
}

// A values array whose length disagrees with the row count is dropped (a partial key column would sort some rows by
// number and others by text).
TEST(WidgetBindingTableSort, CountMismatchDropsColumnKeys) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"720"}, {"7"}, {"65"}}, {{"0", {720, 7}}})));
  ASSERT_EQ(tw->rowCount(), 3);

  tw->sortItems(0, Qt::AscendingOrder);
  // Two keys for three rows: the column is ignored and orders lexicographically by text.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"65", "7", "720"}));
}

// A same-shape redelivery that adds keys stamps them onto the existing items in place (no rebuild), flips the column to
// numeric ordering, and keeps the per-row plugin-index role mapping index-keyed aspects through a sorted view.
TEST(WidgetBindingTableSort, SameShapeRedeliveryAddsKeysAndPreservesRowRoles) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  // The first delivery has no keys: sorting is lexicographic.
  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"720"}, {"7"}, {"65"}})));
  ASSERT_EQ(tw->rowCount(), 3);
  tw->sortItems(0, Qt::AscendingOrder);
  ASSERT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"65", "7", "720"}));
  QTableWidgetItem* top_item = tw->item(0, 0);
  ASSERT_NE(top_item, nullptr);

  // The same shape redelivered with keys: cells are rewritten in place (same item pointers), so keys land on the items
  // the user's selection and scroll live on.
  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"720"}, {"7"}, {"65"}}, {{"0", {720, 7, 65}}})));
  ASSERT_EQ(tw->rowCount(), 3);
  EXPECT_EQ(tw->item(0, 0), top_item) << "same-shape redelivery must reuse the existing items";
  // Sorting is off, so the rewrite leaves the table in plugin delivery order.
  ASSERT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"720", "7", "65"}));

  tw->sortItems(0, Qt::AscendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"7", "65", "720"})) << "keys must now drive the order";

  // Plugin row 0 ("720") sits at view row 2 after the sort; the index-keyed selection lands there through the
  // kPluginRowRole tags restamped above.
  nlohmann::json sel;
  sel["tbl"]["selected_rows"] = {0};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(sel.dump()));
  EXPECT_FALSE(tw->item(0, 0)->isSelected());
  EXPECT_FALSE(tw->item(1, 0)->isSelected());
  EXPECT_TRUE(tw->item(2, 0)->isSelected());
}

// A .ui-declared table starts with plain QTableWidgetItems; the first delivery upgrades them to typed cells without
// losing the roles and flags they carried, and the upgraded items sort by key and keep plugin-index translation.
TEST(WidgetBindingTableSort, PlainUiItemsUpgradeToTypedPreservingRolesAndFlags) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  tw->setRowCount(3);
  tw->setColumnCount(1);
  tw->setItem(0, 0, new QTableWidgetItem(u"b"_s));
  tw->setItem(1, 0, new QTableWidgetItem(u"c"_s));
  tw->setItem(2, 0, new QTableWidgetItem(u"a"_s));
  tw->item(0, 0)->setToolTip(u"keep"_s);
  tw->item(0, 0)->setFlags(tw->item(0, 0)->flags() & ~Qt::ItemIsDragEnabled);

  // The same shape as the pre-declared cells: the in-place upgrade path runs.
  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"b"}, {"c"}, {"a"}}, {{"0", {30, 10, 20}}})));
  ASSERT_EQ(tw->rowCount(), 3);
  EXPECT_EQ(tw->item(0, 0)->toolTip(), u"keep"_s) << "upgrade must copy the roles the plain item carried";
  EXPECT_FALSE(tw->item(0, 0)->flags().testFlag(Qt::ItemIsDragEnabled)) << "upgrade must copy the plain item's flags";

  tw->sortItems(0, Qt::AscendingOrder);
  // Keys 10, 20, 30 disagree with the text order a, b, c: the upgraded cells follow the keys.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"c", "a", "b"}));

  // Plugin row 0 ("b") is at view row 2 after the sort; visible_rows is keyed by plugin index, so only that view row
  // stays visible.
  nlohmann::json vis;
  vis["tbl"]["visible_rows"] = {0};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(vis.dump()));
  EXPECT_TRUE(tw->isRowHidden(0));
  EXPECT_TRUE(tw->isRowHidden(1));
  EXPECT_FALSE(tw->isRowHidden(2));
}

// sort_indicator is cosmetic: it draws the arrow for a plugin-sorted table (Qt paints one only when its own sorting is
// on) and does not reorder the delivered rows.
TEST(WidgetBindingTableSort, SortIndicatorAppliedCosmeticallyWithoutReordering) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  nlohmann::json d = nlohmann::json::parse(tableJson("tbl", {{"b", "2"}, {"a", "1"}, {"c", "3"}}));
  d["tbl"]["sort_indicator"] = {{"col", 1}, {"asc", false}};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));
  ASSERT_EQ(tw->rowCount(), 3);

  auto* header = tw->horizontalHeader();
  EXPECT_TRUE(header->isSortIndicatorShown());
  EXPECT_EQ(header->sortIndicatorSection(), 1);
  EXPECT_EQ(header->sortIndicatorOrder(), Qt::DescendingOrder);
  // The plugin's delivered order is the truth: a real descending sort of column 1 would show c, b, a, so an unchanged
  // b, a, c proves the arrow changed nothing.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"b", "a", "c"}));
}

// A real user click on a header section reaches the plugin as a headerClicked(section) event, which plugin-owned column
// sorting depends on, while a sorting-disabled table's rows stay untouched.
TEST(WidgetBindingTableSort, HeaderClickEmitsHeaderClickedEvent) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  layout->addWidget(tw);

  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"b", "2"}, {"a", "1"}})));
  ASSERT_EQ(tw->rowCount(), 2);
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  root.resize(500, 400);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  auto* header = tw->horizontalHeader();
  ASSERT_EQ(header->count(), 2);
  ASSERT_GT(header->sectionSize(1), 0);
  const QPoint pos(header->sectionViewportPosition(1) + header->sectionSize(1) / 2, header->height() / 2);
  ASSERT_TRUE(header->viewport()->rect().contains(pos)) << "click point must land inside section 1";
  QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier, pos);

  // The click also selects the column (Qt's default when sorting is off), so the recorder may hold a selection event
  // too: the header event is found among them.
  bool saw_header_event = false;
  for (const auto& ev : *recorder()) {
    if (ev.name == "tbl" && ev.json == PJ::WidgetEventBuilder::headerClicked(1)) {
      saw_header_event = true;
    }
  }
  EXPECT_TRUE(saw_header_event) << "sectionClicked must reach the plugin as WidgetEventBuilder::headerClicked(1)";
  // Sorting is not enabled, so the click does not reorder the plugin's rows.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"b", "a"}));
}

// Qt's real sorting path: setSortingEnabled(true) plus an actual header click both route through
// TypedTableItem::operator< and order numerically.
TEST(WidgetBindingTableSort, RealHeaderClickSortsTypedColumnThroughQt) {
  qapp();
  QWidget root;
  auto* layout = new QVBoxLayout(&root);
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  layout->addWidget(tw);

  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"720"}, {"7"}, {"65"}}, {{"0", {720, 7, 65}}})));
  ASSERT_EQ(tw->rowCount(), 3);

  auto* header = tw->horizontalHeader();
  // A deterministic starting indicator: nothing is connected yet (sorting still off), so this reorders nothing.
  header->setSortIndicator(0, Qt::DescendingOrder);
  ASSERT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"720", "7", "65"}));

  // Enabling sorting makes Qt sort immediately by the current indicator (documented QTableView behavior): numeric
  // descending, not text descending.
  tw->setSortingEnabled(true);
  ASSERT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"720", "65", "7"}));

  root.resize(500, 400);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));
  ASSERT_GT(header->sectionSize(0), 0);
  const QPoint pos(header->sectionViewportPosition(0) + header->sectionSize(0) / 2, header->height() / 2);
  ASSERT_TRUE(header->viewport()->rect().contains(pos)) << "click point must land inside section 0";

  // A click on the already-indicated section flips the order (Qt's flipSortIndicator): Descending becomes Ascending and
  // Qt re-sorts.
  QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier, pos);
  EXPECT_EQ(header->sortIndicatorOrder(), Qt::AscendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"7", "65", "720"}))
      << "the real click path must sort by the numeric keys, not the texts";
}

// A ragged typed delivery (a row shorter than the table) over .ui-declared plain cells does not leave the omitted cell
// as a plain item beside typed neighbours: plain/typed pairs compare by text while typed/typed pairs compare by value,
// and one column mixing both is not a strict weak ordering (undefined behaviour inside Qt's stable_sort). The omitted
// cell is blanked to a keyless typed cell, which sorts in the text rank.
TEST(WidgetBindingTableSort, RaggedRowsBlankOmittedCellsInsteadOfMixingComparators) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  tw->setRowCount(3);
  tw->setColumnCount(1);
  tw->setItem(0, 0, new QTableWidgetItem(u"5"_s));
  tw->setItem(1, 0, new QTableWidgetItem(u"3"_s));  // the cell the ragged delivery omits
  tw->setItem(2, 0, new QTableWidgetItem(u"20"_s));

  // Same shape (3 rows, first row 1 wide): the in-place path; row 1 is empty. The SDK emits null for a missing cell, so
  // the key column stays 3 long.
  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"5"}, {}, {"20"}}, {{"0", {5, nullptr, 20}}})));
  ASSERT_EQ(tw->rowCount(), 3);
  ASSERT_NE(tw->item(1, 0), nullptr);
  EXPECT_EQ(tw->item(1, 0)->text(), QString()) << "the omitted cell is blanked, not left with stale .ui text";

  tw->sortItems(0, Qt::AscendingOrder);
  // Keyed 5 < 20 numerically; the blanked keyless cell sorts in the text rank after them.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"5", "20", ""}));
}

// A delivery that changes the table's width with an unchanged row count takes the rebuild path, where setRowCount is a
// no-op: cells the new rows do not cover are dropped, or they keep stale text, stale sort keys and a stale plugin-row
// tag that corrupts the view-to-plugin mapping every index-keyed aspect (selection, visibility, radio) depends on.
TEST(WidgetBindingTableSort, WidthChangeRebuildDropsStaleCellsAndRowTags) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::applyWidgetData(&root, PJ::WidgetDataView(tableJson("tbl", {{"a", "1"}, {"b", "2"}})));
  ASSERT_EQ(tw->rowCount(), 2);
  ASSERT_EQ(tw->columnCount(), 2);

  // Rows only (no headers aspect): the same row count but narrower rows; row 0 delivers nothing, row 1 a single cell.
  nlohmann::json d2;
  d2["tbl"]["rows"] = nlohmann::json::array({nlohmann::json::array(), nlohmann::json::array({"new"})});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d2.dump()));

  EXPECT_EQ(tw->item(0, 0), nullptr) << "cells from the wider shape must not survive the rebuild";
  EXPECT_EQ(tw->item(0, 1), nullptr);
  ASSERT_NE(tw->item(1, 0), nullptr);
  EXPECT_EQ(tw->item(1, 0)->text(), u"new"_s);
  EXPECT_EQ(tw->item(1, 1), nullptr);

  // Index-keyed aspects follow the surviving tags: plugin row 1 is view row 1; the itemless row 0 falls back to its own
  // index and is hidden.
  nlohmann::json vis;
  vis["tbl"]["visible_rows"] = {1};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(vis.dump()));
  EXPECT_TRUE(tw->isRowHidden(0));
  EXPECT_FALSE(tw->isRowHidden(1));
}

// Programmatic selection restore does not read back as user input: applying selected_rows or selected_items emits no
// selectionChanged event to the plugin. applyToWidget's widget-wide QSignalBlocker guarantees it; without it
// clearSelection() would fire a transiently empty selection mid-apply, and a plugin that treats an empty selection as
// authoritative would destroy its own selection state while its delivery is still being applied. Pins the blocker.
TEST(WidgetBindingTableSort, ProgrammaticSelectionRestoreEmitsNoEvents) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  recorder()->clear();
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  nlohmann::json d = nlohmann::json::parse(tableJson("tbl", {{"a"}, {"b"}, {"c"}}));
  d["tbl"]["selected_rows"] = {1};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));
  ASSERT_EQ(tw->selectionModel()->selectedRows().size(), 1);
  EXPECT_TRUE(recorder()->empty()) << "index-keyed restore leaked selection events to the plugin";

  nlohmann::json d2 = nlohmann::json::parse(tableJson("tbl", {{"a"}, {"b"}, {"c"}}));
  d2["tbl"]["selected_items"] = {"c"};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d2.dump()));
  EXPECT_TRUE(recorder()->empty()) << "text-keyed restore leaked selection events to the plugin";
}

// Keys are sized by the widest row, not the first: a delivery whose first row is a short spanning row ("Totals") does
// not drop every later column's keys and revert those columns to text order.
TEST(WidgetBindingTableSort, KeysBeyondFirstRowWidthStillApply) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  nlohmann::json d;
  d["tbl"]["headers"] = {"H0", "H1"};
  d["tbl"]["rows"] = nlohmann::json::array(
      {nlohmann::json::array({"Totals"}), nlohmann::json::array({"a", "9"}), nlohmann::json::array({"b", "10"})});
  d["tbl"]["column_values"]["1"] = {nullptr, 9, 10};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));
  ASSERT_EQ(tw->columnCount(), 2);

  tw->sortItems(1, Qt::AscendingOrder);
  // 9 < 10 numerically (text order would put "10" first); the "Totals" row has no column-1 item, and Qt keeps itemless
  // rows at the end of the sort.
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"a", "b", "Totals"}));
  EXPECT_EQ(columnTexts(tw, 1), (std::vector<std::string>{"9", "10", ""}));
}

// QTableWidget::setItem does not range-check the column: an overflow cell of a row wider than the table would land in
// the next row through the flattened index (overwriting its first cell and plugin-row tag). Overflow cells are dropped.
TEST(WidgetBindingTableSort, RowsWiderThanTableAreClamped) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  nlohmann::json d;
  d["tbl"]["headers"] = {"H0", "H1"};
  d["tbl"]["rows"] =
      nlohmann::json::array({nlohmann::json::array({"a", "1", "x"}), nlohmann::json::array({"b", "2", "y"})});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));

  ASSERT_EQ(tw->columnCount(), 2);
  ASSERT_EQ(tw->rowCount(), 2);
  ASSERT_NE(tw->item(1, 0), nullptr);
  EXPECT_EQ(tw->item(1, 0)->text(), u"b"_s) << "an overflow write would have overwritten this with \"x\"";
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"a", "b"}));
}

// Qt's click handling flips the visible sort arrow before sectionClicked fires, even with sorting off. A click the
// plugin ignores does not leave the arrow on the clicked section: the binding re-asserts the plugin-delivered
// indicator.
TEST(WidgetBindingTableSort, IgnoredHeaderClickRestoresDeliveredIndicator) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });

  nlohmann::json d = nlohmann::json::parse(tableJson("tbl", {{"a", "1"}, {"b", "2"}}));
  d["tbl"]["sort_indicator"] = {{"col", 1}, {"asc", false}};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));

  auto* header = tw->horizontalHeader();
  ASSERT_EQ(header->sortIndicatorSection(), 1);
  ASSERT_EQ(header->sortIndicatorOrder(), Qt::DescendingOrder);

  root.resize(400, 300);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));
  ASSERT_GT(header->sectionSize(0), 0);
  const QPoint pos(header->sectionViewportPosition(0) + header->sectionSize(0) / 2, header->height() / 2);
  QTest::mouseClick(header->viewport(), Qt::LeftButton, Qt::NoModifier, pos);

  ASSERT_FALSE(recorder()->empty()) << "the click must still reach the plugin";
  EXPECT_EQ(header->sortIndicatorSection(), 1) << "an ignored click must not move the plugin-owned arrow";
  EXPECT_EQ(header->sortIndicatorOrder(), Qt::DescendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"a", "b"})) << "rows must not move";
}

}  // namespace

// --- Batch table deltas (SDK table_delta): seq-gated append, update, remove ---

TEST(WidgetBindingTableDelta, AppliesUpdateRemoveAppendOncePerSeq) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::WidgetData seed;
  seed.setTableHeaders("tbl", {"a", "b"});
  seed.setTableRows("tbl", std::vector<std::vector<std::string>>{{"r0a", "r0b"}, {"r1a", "r1b"}, {"r2a", "r2b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(seed.toJson()));
  ASSERT_EQ(tw->rowCount(), 3);

  PJ::WidgetData wd;
  wd.updateTableCells("tbl", 1, {{0, 1, "UPD"}});
  wd.removeTableRows("tbl", 1, {1});
  wd.appendTableRows("tbl", 1, std::vector<std::vector<std::string>>{{"r3a", "r3b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  ASSERT_EQ(tw->rowCount(), 3);  // 3 - 1 + 1
  EXPECT_EQ(tw->item(0, 1)->text(), u"UPD"_s);
  EXPECT_EQ(tw->item(1, 0)->text(), u"r2a"_s);  // row 1 removed, r2 shifted up
  EXPECT_EQ(tw->item(2, 0)->text(), u"r3a"_s);  // appended

  // Re-delivering the same seq (a full-state rebuild still carrying it) is a no-op.
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  EXPECT_EQ(tw->rowCount(), 3);
  EXPECT_EQ(tw->item(0, 1)->text(), u"UPD"_s);

  // A different seq applies again, and the plugin row space stayed consistent: selecting plugin row 2 lands on the
  // appended row.
  PJ::WidgetData wd2;
  wd2.appendTableRows("tbl", 2, std::vector<std::vector<std::string>>{{"r4a", "r4b"}});
  wd2.setSelectedRows("tbl", {2});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd2.toJson()));
  ASSERT_EQ(tw->rowCount(), 4);
  EXPECT_EQ(tw->item(3, 0)->text(), u"r4a"_s);
  ASSERT_NE(tw->item(2, 0), nullptr);
  EXPECT_TRUE(tw->item(2, 0)->isSelected());
}

TEST(WidgetBindingTableDelta, RowsInSameRefreshWinsAndConsumesSeq) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::WidgetData seed;
  seed.setTableHeaders("tbl", {"a", "b"});
  seed.setTableRows("tbl", std::vector<std::vector<std::string>>{{"r0a", "r0b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(seed.toJson()));

  PJ::WidgetData wd;
  wd.setTableRows("tbl", std::vector<std::vector<std::string>>{{"x", "y"}});
  wd.appendTableRows("tbl", 5, std::vector<std::vector<std::string>>{{"z", "w"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  EXPECT_EQ(tw->rowCount(), 1);  // full replace won; delta consumed

  // The consumed seq does not fire later without rows.
  PJ::WidgetData wd2;
  wd2.appendTableRows("tbl", 5, std::vector<std::vector<std::string>>{{"z", "w"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd2.toJson()));
  EXPECT_EQ(tw->rowCount(), 1);
}

TEST(WidgetBindingTableDelta, EmptyAppendedRowStillCreatesTaggedItems) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::WidgetData seed;
  seed.setTableHeaders("tbl", {"a", "b"});
  seed.setTableRows("tbl", std::vector<std::vector<std::string>>{{"r0a", "r0b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(seed.toJson()));

  PJ::WidgetData wd;
  wd.appendTableRows("tbl", 1, std::vector<std::vector<std::string>>{{}, {"r2a", "r2b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  ASSERT_EQ(tw->rowCount(), 3);
  // The empty row still carries items (empty text), so the plugin-row tag exists and sorting cannot desync the row
  // identity mapping.
  ASSERT_NE(tw->item(1, 0), nullptr);
  EXPECT_TRUE(tw->item(1, 0)->text().isEmpty());
  EXPECT_EQ(tw->item(2, 0)->text(), u"r2a"_s);
}

TEST(WidgetBindingTableDelta, MalformedDeltaDoesNotConsumeSeq) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::WidgetData seed;
  seed.setTableHeaders("tbl", {"a", "b"});
  seed.setTableRows("tbl", std::vector<std::vector<std::string>>{{"r0a", "r0b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(seed.toJson()));

  // A malformed op (negative index) with a fresh seq is rejected whole, and the seq is not recorded as consumed.
  PJ::applyWidgetData(&root, PJ::WidgetDataView(R"({"tbl": {"table_delta": {"seq": 9, "remove_rows": [-1]}}})"));
  EXPECT_EQ(tw->rowCount(), 1);

  // A corrected retransmission with the same seq applies.
  PJ::WidgetData retry;
  retry.appendTableRows("tbl", 9, std::vector<std::vector<std::string>>{{"r1a", "r1b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(retry.toJson()));
  EXPECT_EQ(tw->rowCount(), 2);
}

TEST(WidgetBindingTableDelta, UnresolvableOpRejectsWholeDeltaAndKeepsSeq) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::WidgetData seed;
  seed.setTableHeaders("tbl", {"a", "b"});
  seed.setTableRows("tbl", std::vector<std::vector<std::string>>{{"r0a", "r0b"}, {"r1a", "r1b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(seed.toJson()));

  // A decode-valid delta whose remove targets a row the table does not have is rejected whole: the valid update in the
  // same delta does not land either.
  PJ::WidgetData wd;
  wd.updateTableCells("tbl", 7, {{0, 0, "UPD"}});
  wd.removeTableRows("tbl", 7, {5});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  EXPECT_EQ(tw->rowCount(), 2);
  EXPECT_EQ(tw->item(0, 0)->text(), u"r0a"_s);

  // The rejected seq was not consumed: a corrected retransmission of the same seq applies.
  PJ::WidgetData retry;
  retry.updateTableCells("tbl", 7, {{0, 0, "UPD"}});
  retry.removeTableRows("tbl", 7, {1});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(retry.toJson()));
  EXPECT_EQ(tw->rowCount(), 1);
  EXPECT_EQ(tw->item(0, 0)->text(), u"UPD"_s);
}

TEST(WidgetBindingTableDelta, RowsResyncResetsSeqGate) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::WidgetData seed;
  seed.setTableHeaders("tbl", {"a", "b"});
  seed.setTableRows("tbl", std::vector<std::vector<std::string>>{{"r0a", "r0b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(seed.toJson()));

  PJ::WidgetData wd;
  wd.appendTableRows("tbl", 1, std::vector<std::vector<std::string>>{{"r1a", "r1b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  ASSERT_EQ(tw->rowCount(), 2);

  // A full-rows resync (producer restarted), then its first delta reuses an already seen seq value: the resync reset
  // the gate.
  PJ::WidgetData resync;
  resync.setTableRows("tbl", std::vector<std::vector<std::string>>{{"s0a", "s0b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(resync.toJson()));
  ASSERT_EQ(tw->rowCount(), 1);

  PJ::WidgetData restarted;
  restarted.appendTableRows("tbl", 1, std::vector<std::vector<std::string>>{{"n1a", "n1b"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(restarted.toJson()));
  EXPECT_EQ(tw->rowCount(), 2);
  EXPECT_EQ(tw->item(1, 0)->text(), u"n1a"_s);
}

// A row appended through the delta path into an already typed column carries its own sort key, not a plain (keyless)
// cell. The values (65 first, 7 appended) disagree with text order ("65" < "7" lexically), so a bug that drops the
// append's key and falls back to text sorts the rows the wrong way and the test fails.
TEST(WidgetBindingTableDelta, AppendedRowsCarryTypedSortKeys) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::WidgetData seed;
  seed.setTableHeaders("tbl", {"a", "b"});
  seed.setTableRows("tbl", std::vector<std::vector<PJ::TableItem>>{{"r0a", PJ::TableItem(65, "65")}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(seed.toJson()));

  PJ::WidgetData wd;
  wd.appendTableRows("tbl", 1, std::vector<std::vector<PJ::TableItem>>{{"r1a", PJ::TableItem(7, "7")}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  ASSERT_EQ(tw->rowCount(), 2);

  tw->sortItems(1, Qt::AscendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"r1a", "r0a"})) << "7 must sort before 65 numerically";
  EXPECT_EQ(columnTexts(tw, 1), (std::vector<std::string>{"7", "65"}));
}

// updateTableCells replaces the whole cell (SDK contract): the sort key moves with the text, not pinned to the key the
// cell had before.
TEST(WidgetBindingTableDelta, UpdateCellsRewritesSortKeyNotJustText) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");

  PJ::WidgetData seed;
  seed.setTableHeaders("tbl", {"a", "b"});
  seed.setTableRows(
      "tbl",
      std::vector<std::vector<PJ::TableItem>>{{"r0a", PJ::TableItem(5, "5")}, {"r1a", PJ::TableItem(100, "100")}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(seed.toJson()));

  // Row 0's key moves from 5 to 200, flipping its order against row 1 (100); a stale key left at 5 would keep row 0
  // first.
  PJ::WidgetData wd;
  wd.updateTableCells("tbl", 1, {{0, 1, PJ::TableItem(200, "200")}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));

  tw->sortItems(1, Qt::AscendingOrder);
  EXPECT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"r1a", "r0a"})) << "100 must now sort before 200";
  EXPECT_EQ(columnTexts(tw, 1), (std::vector<std::string>{"100", "200"}));
}

// A structured picker's initial_directory and suggested_name reach the file dialog; a legacy or invalid picker leaves
// both empty.
TEST(WidgetBindingFilePicker, StartComesFromStructuredOptions) {
  PJ::FilePickerOptions save;
  save.mode = PJ::FilePickerMode::SaveFile;
  save.initial_directory = "/data/test";
  save.suggested_name = "FT0017-AV.html";
  PJ::FilePickerOptions invalid = save;
  invalid.filters = {{"", "HTML", {"*.html"}}};  // an empty filter id fails validation

  PJ::WidgetData wd;
  wd.setFilePicker("save", "Save", save);
  wd.setFilePicker("invalid", "Save", invalid);
  wd.setFilePicker("legacy", "Open", "CSV (*.csv)", "Open");
  const PJ::WidgetDataView view(wd.toJson());

  const PJ::FilePickerStart start = PJ::filePickerStart(view, "save");
  EXPECT_EQ(start.dir, u"/data/test"_s);
  EXPECT_EQ(start.name, u"FT0017-AV.html"_s);
  for (const char* name : {"invalid", "legacy"}) {
    const PJ::FilePickerStart none = PJ::filePickerStart(view, name);
    EXPECT_TRUE(none.dir.isEmpty() && none.name.isEmpty()) << name;
  }
}

// --- Embedded scene view (scene_view on a QFrame) ---

namespace {

/// An EmbeddedViewHost that logs every call ("create:<kind>", "attach:<ds>/<topic>",
/// "detach:<ds>/<topic>") and refuses the topics in `refused`.
struct FakeEmbeddedViews {
  std::vector<std::string> calls;
  std::vector<QPointer<QWidget>> views;
  std::vector<std::string> refused;
  bool can_create = true;
  PJ::EmbeddedViewHost host() {
    PJ::EmbeddedViewHost host;
    host.create = [this](const QString& kind, QWidget* parent) -> QWidget* {
      calls.push_back("create:" + kind.toStdString());
      if (!can_create) {
        return nullptr;
      }
      auto* view = new QWidget(parent);
      views.emplace_back(view);
      return view;
    };
    host.attach = [this](QWidget*, const QString& topic, const QString& dataset, std::string* error) {
      calls.push_back("attach:" + dataset.toStdString() + "/" + topic.toStdString());
      if (std::find(refused.begin(), refused.end(), topic.toStdString()) != refused.end()) {
        *error = "no object topic '" + topic.toStdString() + "' is loaded";
        return false;
      }
      return true;
    };
    host.detach = [this](QWidget*, const QString& topic, const QString& dataset) {
      calls.push_back("detach:" + dataset.toStdString() + "/" + topic.toStdString());
    };
    return host;
  }
};

/// A frame named "view" under a root, as a plugin .ui would declare it.
struct SceneFrameFixture {
  QWidget root;
  QFrame* frame = new QFrame(&root);
  SceneFrameFixture() {
    qapp();
    frame->setObjectName("view");
  }
  [[nodiscard]] int embeddedViews() const {
    return static_cast<int>(frame->findChildren<QWidget*>("pjEmbeddedView", Qt::FindDirectChildrenOnly).size());
  }
};

std::vector<PJ::EmbeddedViewFailure> applyScene(
    QWidget* root, const PJ::WidgetData& data, const PJ::EmbeddedViewHost* host) {
  return PJ::applyWidgetData(root, PJ::WidgetDataView(data.toJson()), nullptr, nullptr, host);
}

PJ::WidgetData sceneData(const std::string& kind, const std::vector<PJ::SceneTopic>& topics) {
  PJ::WidgetData data;
  data.setSceneView("view", PJ::SceneView{kind, topics});
  return data;
}

/// "<frame>|<kind>|<topic>|<dataset>|<reason>", one per failure.
std::vector<std::string> describe(const std::vector<PJ::EmbeddedViewFailure>& failures) {
  std::vector<std::string> out;
  for (const auto& failure : failures) {
    out.push_back(
        failure.frame + "|" + failure.error.kind + "|" + failure.error.topic + "|" + failure.error.dataset + "|" +
        failure.error.reason);
  }
  return out;
}

}  // namespace

TEST(WidgetBindingEmbeddedView, CreatesOnceAndReconcilesTopics) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  const auto host = fake.host();

  const auto first = sceneData("3d", {{"/a", "ds"}, {"/b", ""}});
  EXPECT_TRUE(applyScene(&fixture.root, first, &host).empty());
  EXPECT_EQ(fake.calls, (std::vector<std::string>{"create:3d", "attach:ds//a", "attach://b"}));
  EXPECT_EQ(fixture.embeddedViews(), 1);
  ASSERT_EQ(fake.views.size(), 1U);
  EXPECT_EQ(fake.views[0]->parent(), fixture.frame);

  fake.calls.clear();
  applyScene(&fixture.root, first, &host);  // unchanged: no calls
  EXPECT_TRUE(fake.calls.empty());

  applyScene(&fixture.root, sceneData("3d", {{"/b", ""}, {"/c", "ds"}}), &host);
  EXPECT_EQ(fake.calls, (std::vector<std::string>{"detach:ds//a", "attach:ds//c"}));
  EXPECT_EQ(fixture.embeddedViews(), 1);

  fake.calls.clear();  // the same set in another order is no change
  applyScene(&fixture.root, sceneData("3d", {{"/c", "ds"}, {"/b", ""}}), &host);
  EXPECT_TRUE(fake.calls.empty());
}

TEST(WidgetBindingEmbeddedView, KindChangeRecreatesAndReattaches) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  const auto host = fake.host();

  applyScene(&fixture.root, sceneData("3d", {{"/a", "ds"}}), &host);
  fake.calls.clear();
  applyScene(&fixture.root, sceneData("2d", {{"/a", "ds"}}), &host);
  EXPECT_EQ(fake.calls, (std::vector<std::string>{"detach:ds//a", "create:2d", "attach:ds//a"}));
  EXPECT_EQ(fixture.embeddedViews(), 1);
  ASSERT_EQ(fake.views.size(), 2U);
  EXPECT_TRUE(fake.views[0].isNull());
}

TEST(WidgetBindingEmbeddedView, ClearDeletesTheView) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  const auto host = fake.host();

  applyScene(&fixture.root, sceneData("3d", {{"/a", "ds"}}), &host);
  fake.calls.clear();
  PJ::WidgetData clear;
  clear.clearSceneView("view");
  EXPECT_TRUE(applyScene(&fixture.root, clear, &host).empty());
  EXPECT_EQ(fake.calls, (std::vector<std::string>{"detach:ds//a"}));
  EXPECT_EQ(fixture.embeddedViews(), 0);
  EXPECT_TRUE(fake.views[0].isNull());

  fake.calls.clear();  // the same request after a clear builds the view again
  applyScene(&fixture.root, sceneData("3d", {{"/a", "ds"}}), &host);
  EXPECT_EQ(fake.calls, (std::vector<std::string>{"create:3d", "attach:ds//a"}));
}

TEST(WidgetBindingEmbeddedView, FailedAttachIsNotRetriedNorDetached) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  fake.refused = {"/bad"};
  const auto host = fake.host();

  const auto request = sceneData("3d", {{"/bad", "ds"}});
  applyScene(&fixture.root, request, &host);
  fake.calls.clear();
  EXPECT_TRUE(applyScene(&fixture.root, request, &host).empty());
  EXPECT_TRUE(fake.calls.empty());

  applyScene(&fixture.root, sceneData("3d", {}), &host);
  EXPECT_TRUE(fake.calls.empty()) << "a topic that never attached must not be detached";
  EXPECT_EQ(fixture.embeddedViews(), 1);
}

// Each refused topic is returned once, in request order, with the entry as sent; a changed set retries every topic that
// is not attached.
TEST(WidgetBindingEmbeddedView, FailedAttachIsReportedOnceUntilTheSetChanges) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  fake.refused = {"/bad", "/worse"};
  const auto host = fake.host();

  const auto request = sceneData("3d", {{"/bad", "ds"}, {"/good", ""}, {"/worse", ""}, {"/bad", "ds"}});
  EXPECT_EQ(
      describe(applyScene(&fixture.root, request, &host)),
      (std::vector<std::string>{
          "view|3d|/bad|ds|no object topic '/bad' is loaded", "view|3d|/worse||no object topic '/worse' is loaded"}));
  EXPECT_TRUE(applyScene(&fixture.root, request, &host).empty());
  EXPECT_TRUE(
      applyScene(&fixture.root, sceneData("3d", {{"/worse", ""}, {"/good", ""}, {"/bad", "ds"}}), &host).empty())
      << "the same set in another order is no change";

  fake.calls.clear();
  EXPECT_EQ(
      describe(applyScene(&fixture.root, sceneData("3d", {{"/good", ""}, {"/worse", ""}, {"/new", ""}}), &host)),
      (std::vector<std::string>{"view|3d|/worse||no object topic '/worse' is loaded"}));
  EXPECT_EQ(fake.calls, (std::vector<std::string>{"attach://worse", "attach://new"}));
}

TEST(WidgetBindingEmbeddedView, AttachFailureWithoutAReasonStillNamesOne) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  auto host = fake.host();
  host.attach = [](QWidget*, const QString&, const QString&, std::string*) { return false; };

  const auto failures = applyScene(&fixture.root, sceneData("3d", {{"/a", ""}}), &host);
  ASSERT_EQ(failures.size(), 1U);
  EXPECT_EQ(failures[0].error.reason, "could not attach topic '/a'");
}

TEST(WidgetBindingEmbeddedView, UnservableKindIsReportedWithoutATopic) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  fake.can_create = false;
  const auto host = fake.host();

  const auto request = sceneData("4d", {{"/a", "ds"}});
  EXPECT_EQ(
      describe(applyScene(&fixture.root, request, &host)),
      (std::vector<std::string>{"view|4d|||scene view kind '4d' is not available"}));
  EXPECT_EQ(fake.calls, (std::vector<std::string>{"create:4d"}));
  EXPECT_EQ(fixture.embeddedViews(), 0);

  fake.calls.clear();
  EXPECT_TRUE(applyScene(&fixture.root, request, &host).empty()) << "the same request is reported once";
  EXPECT_TRUE(fake.calls.empty());
}

TEST(WidgetBindingEmbeddedView, MalformedRequestIsReportedAndLeavesTheView) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  const auto host = fake.host();
  applyScene(&fixture.root, sceneData("3d", {{"/a", "ds"}}), &host);
  fake.calls.clear();

  nlohmann::json malformed;
  malformed["view"]["scene_view"] = {{"kind", "3d"}, {"topics", {{{"topic", ""}}}}};
  const auto failures =
      PJ::applyWidgetData(&fixture.root, PJ::WidgetDataView(malformed.dump()), nullptr, nullptr, &host);
  EXPECT_EQ(
      describe(failures), (std::vector<std::string>{"view||||scene_view topic entries need a non-empty string topic"}));
  EXPECT_TRUE(fake.calls.empty());
  EXPECT_EQ(fixture.embeddedViews(), 1);
}

// An unchanged malformed request is reported once, like an unchanged refused topic; another document, or the same one
// after a valid request, is reported again.
TEST(WidgetBindingEmbeddedView, MalformedRequestIsReportedOnceUntilItChanges) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  const auto host = fake.host();
  const auto apply_scene_view = [&fixture, &host](const nlohmann::json& scene_view) {
    nlohmann::json data;
    data["view"]["scene_view"] = scene_view;
    return describe(PJ::applyWidgetData(&fixture.root, PJ::WidgetDataView(data.dump()), nullptr, nullptr, &host));
  };
  const nlohmann::json no_kind = {{"topics", nlohmann::json::array()}};
  const nlohmann::json bad_topics = {{"kind", "3d"}, {"topics", 1}};
  const std::vector<std::string> no_kind_error{"view||||scene_view must be an object with a non-empty string kind"};

  const std::vector<std::string> bad_topics_error{"view||||scene_view topics must be an array"};

  EXPECT_EQ(apply_scene_view(no_kind), no_kind_error);
  EXPECT_TRUE(apply_scene_view(no_kind).empty()) << "an unchanged malformed request is not reported again";
  EXPECT_EQ(apply_scene_view(bad_topics), bad_topics_error);
  EXPECT_TRUE(apply_scene_view({{"kind", "3d"}}).empty());
  EXPECT_EQ(fixture.embeddedViews(), 1);
  EXPECT_EQ(apply_scene_view(bad_topics), bad_topics_error) << "a valid request in between re-arms the report";
  EXPECT_EQ(fixture.embeddedViews(), 1) << "a malformed request leaves the view";
}

// The embedded view's own controls (a 3D view's camera and fixed-frame combos) belong to the view: no plugin event is
// wired to them and no declarative rule governs them.
TEST(WidgetBindingEmbeddedView, ViewControlsAreNotPanelWidgets) {
  SceneFrameFixture fixture;
  FakeEmbeddedViews fake;
  const auto host = fake.host();
  applyScene(&fixture.root, sceneData("3d", {}), &host);
  ASSERT_EQ(fake.views.size(), 1U);
  auto* combo = new QComboBox(fake.views[0]);
  combo->setObjectName("cameraModelCombo");
  combo->addItems({"Orbit", "Free"});
  auto* field = new QWidget(fake.views[0]);
  field->setObjectName("orbitDistance");
  field->setProperty("pj_enable_when", "cameraModelCombo:1");

  PJ::installDeclarativeRules(&fixture.root);
  std::vector<std::string> events;
  PJ::connectWidgetSignals(
      &fixture.root, [&events](const std::string& name, const std::string&) { events.push_back(name); });
  EXPECT_TRUE(field->isEnabled()) << "a rule inside the view must not be installed";
  combo->setCurrentIndex(1);
  EXPECT_TRUE(events.empty()) << "the view's combo must not reach the plugin";
}

TEST(WidgetBindingEmbeddedView, WithoutHostFrameIsUntouched) {
  SceneFrameFixture fixture;
  const auto request = sceneData("3d", {{"/a", "ds"}});
  EXPECT_TRUE(applyScene(&fixture.root, request, nullptr).empty());
  const PJ::EmbeddedViewHost unset;
  EXPECT_TRUE(applyScene(&fixture.root, request, &unset).empty());
  EXPECT_TRUE(fixture.frame->children().isEmpty());
}

TEST(WidgetBindingEmbeddedView, ChartFrameUnaffected) {
  SceneFrameFixture fixture;
  auto* chart = new QFrame(&fixture.root);
  chart->setObjectName("chart");
  FakeEmbeddedViews fake;
  const auto host = fake.host();

  auto data = sceneData("3d", {});
  data.setChartSeries("chart", {{"s", {{0.0, 1.0}, {1.0, 2.0}}, "", false}});
  applyScene(&fixture.root, data, &host);
  EXPECT_EQ(fake.calls, (std::vector<std::string>{"create:3d"}));
  EXPECT_NE(chart->findChild<QWidget*>(), nullptr) << "the chart still builds its widget";
  EXPECT_TRUE(chart->findChildren<QWidget*>("pjEmbeddedView").isEmpty());
  EXPECT_EQ(fixture.embeddedViews(), 1);
}

namespace {

// The footer adaptDialogFooter installs, or nullptr when it left `root` alone.
QWidget* dialogFooter(QWidget& root) {
  auto* layout = root.layout();
  QWidget* last = layout->itemAt(layout->count() - 1)->widget();
  return last != nullptr && last->objectName() == u"pjDialogFooter"_s ? last : nullptr;
}

// The footer pads evenly on all sides. The exact value is the theme's space_comfortable token, which this binary
// resolves without the app's QSS resources, so the check is on the shape, not the number.
void expectEvenInset(const QWidget* footer) {
  const QMargins m = footer->layout()->contentsMargins();
  EXPECT_GT(m.left(), 0);
  EXPECT_EQ(m, QMargins(m.left(), m.left(), m.left(), m.left()));
}

// An edge-to-edge root: content reaches the dialog edges, so the buttons need the host's footer frame.
QVBoxLayout* edgeToEdgeRoot(QWidget& root) {
  auto* layout = new QVBoxLayout(&root);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  layout->addWidget(new QWidget(&root));
  return layout;
}

}  // namespace

// A bare button box is the root's last item.
TEST(DialogFooterAdapter, BareButtonBoxGetsTheHostFooter) {
  QWidget root;
  auto* box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &root);
  box->setObjectName(u"buttonBox"_s);
  edgeToEdgeRoot(root)->addWidget(box);

  PJ::adaptDialogFooter(&root);

  QWidget* footer = dialogFooter(root);
  ASSERT_NE(footer, nullptr);
  expectEvenInset(footer);
  EXPECT_NE(footer->findChild<QDialogButtonBox*>(u"buttonBox"_s), nullptr)
      << "the box must stay findable by name for the engine's accept/reject wiring";
  EXPECT_TRUE(footer->testAttribute(Qt::WA_StyledBackground)) << "the QSS hairline needs a styled background";

  PJ::adaptDialogFooter(&root);  // engines may re-run the adapters
  EXPECT_EQ(root.findChildren<QWidget*>(u"pjDialogFooter"_s).size(), 1);
}

// The footer does not take spare height from the content: a QSplitter or plain widget above it is Preferred too, so a
// Preferred footer would split a tall dialog's extra space with it.
TEST(DialogFooterAdapter, FooterKeepsItsNaturalHeightInATallDialog) {
  QWidget root;
  edgeToEdgeRoot(root)->addWidget(new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &root));
  PJ::adaptDialogFooter(&root);
  QWidget* footer = dialogFooter(root);
  ASSERT_NE(footer, nullptr);

  root.resize(600, 900);
  root.layout()->activate();

  EXPECT_EQ(footer->height(), footer->sizeHint().height());
}

// The plugin padded its own wrapper: the host footer replaces that padding, so every dialog's buttons sit at the same
// inset.
TEST(DialogFooterAdapter, PluginWrapperPaddingIsReplacedByTheStandardInset) {
  QWidget root;
  auto* layout = edgeToEdgeRoot(root);
  auto* wrap = new QWidget(&root);
  auto* wrap_layout = new QVBoxLayout(wrap);
  wrap_layout->setContentsMargins(9, 0, 9, 9);
  wrap_layout->addWidget(new QDialogButtonBox(QDialogButtonBox::Ok, wrap));
  layout->addWidget(wrap);

  PJ::adaptDialogFooter(&root);

  QWidget* footer = dialogFooter(root);
  ASSERT_NE(footer, nullptr);
  EXPECT_EQ(wrap->parentWidget(), footer);
  EXPECT_EQ(wrap_layout->contentsMargins(), QMargins());
  expectEvenInset(footer);
}

// A row of plugin buttons beside the box: the whole row moves into the footer, so the siblings stay aligned with the
// box.
TEST(DialogFooterAdapter, ButtonRowMovesIntoTheFooterAsAWhole) {
  QWidget root;
  auto* layout = edgeToEdgeRoot(root);
  auto* row = new QHBoxLayout;
  row->setContentsMargins(4, 4, 4, 4);
  auto* apply = new QPushButton(u"Apply"_s, &root);
  row->addWidget(apply);
  auto* box = new QDialogButtonBox(QDialogButtonBox::Close, &root);
  row->addWidget(box);
  layout->addLayout(row);

  PJ::adaptDialogFooter(&root);

  QWidget* footer = dialogFooter(root);
  ASSERT_NE(footer, nullptr);
  EXPECT_EQ(apply->parentWidget(), footer);
  EXPECT_EQ(box->parentWidget(), footer);
  EXPECT_EQ(row->contentsMargins(), QMargins());
}

// A padded dialog insets its buttons like everything else; adding a footer there would frame only half of it.
TEST(DialogFooterAdapter, PaddedDialogIsLeftAlone) {
  QWidget root;
  auto* layout = edgeToEdgeRoot(root);
  layout->setContentsMargins(11, 11, 11, 11);
  auto* box = new QDialogButtonBox(QDialogButtonBox::Ok, &root);
  layout->addWidget(box);

  PJ::adaptDialogFooter(&root);

  EXPECT_EQ(dialogFooter(root), nullptr);
  EXPECT_EQ(box->parentWidget(), &root);
}

// Content that merely contains a button box somewhere inside (a splitter pane, a stacked page) is not a footer: moving
// it would freeze its height.
TEST(DialogFooterAdapter, ContentContainingButtonsDeeperDownIsLeftAlone) {
  QWidget root;
  auto* splitter = new QSplitter(&root);
  auto* pane = new QWidget(splitter);
  (new QVBoxLayout(pane))->addWidget(new QDialogButtonBox(QDialogButtonBox::Ok, pane));
  edgeToEdgeRoot(root)->addWidget(splitter);

  PJ::adaptDialogFooter(&root);

  EXPECT_EQ(dialogFooter(root), nullptr);
}

// An aligned box would hand its alignment to the footer through replaceWidget, leaving a narrow footer with a partial
// hairline.
TEST(DialogFooterAdapter, FooterSpansTheWidthEvenForAnAlignedBox) {
  QWidget root;
  edgeToEdgeRoot(root)->addWidget(new QDialogButtonBox(QDialogButtonBox::Ok, &root), 0, Qt::AlignRight);

  PJ::adaptDialogFooter(&root);

  ASSERT_NE(dialogFooter(root), nullptr);
  EXPECT_EQ(root.layout()->itemAt(root.layout()->count() - 1)->alignment(), Qt::Alignment{});
}

TEST(DialogFooterAdapter, EdgeToEdgeDialogWithoutButtonsIsLeftAlone) {
  QWidget root;
  edgeToEdgeRoot(root);

  PJ::adaptDialogFooter(&root);

  EXPECT_EQ(dialogFooter(root), nullptr);
}

namespace {
// A locked row, as the streaming and MCAP dialogs mark an always-included topic: the plugin both selects it and
// disables it. Row "tf" is locked, "empty" is disabled and unselected (an MCAP channel with no messages), "a" and "b"
// are free.
std::string lockedTableJson(const std::vector<std::string>& selected) {
  PJ::WidgetData wd;
  wd.setTableHeaders("tbl", {"Topic", "Type"});
  wd.setTableRows("tbl", std::vector<std::vector<std::string>>{{"a", "x"}, {"tf", "x"}, {"empty", "x"}, {"b", "x"}});
  wd.setDisabledRows("tbl", {1, 2});
  wd.setCellTooltip("tbl", 1, 0, "Always loaded");
  wd.setSelectedItems("tbl", selected);
  return wd.toJson();
}

// A table wired like a plugin dialog's (connectWidgetSignals installs the host delegate), holding the plugin's
// selection {a, tf}.
QTableWidget* lockedTable(QWidget& root) {
  root.resize(400, 300);
  auto* layout = new QVBoxLayout(&root);
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  tw->setSelectionBehavior(QAbstractItemView::SelectRows);
  tw->setSelectionMode(QAbstractItemView::MultiSelection);
  layout->addWidget(tw);
  PJ::connectWidgetSignals(
      &root, [](const std::string& name, const std::string& json) { recorder()->push_back({name, json}); });
  PJ::applyWidgetData(&root, PJ::WidgetDataView(lockedTableJson({"a", "tf"})));
  recorder()->clear();
  return tw;
}

bool rowLocked(const QTableWidget* tw, int row) {
  bool any = false;
  for (int c = 0; c < tw->columnCount(); ++c) {
    if (const QTableWidgetItem* item = tw->item(row, c)) {
      if (!item->data(PJ::kLockedRowRole).toBool()) {
        return false;
      }
      any = true;
    }
  }
  return any;
}

bool rowEnabled(const QTableWidget* tw, int row) {
  return tw->item(row, 0)->flags().testFlag(Qt::ItemIsEnabled);
}

std::set<int> selectedViewRows(const QTableWidget* tw) {
  std::set<int> rows;
  for (const QModelIndex& idx : tw->selectionModel()->selectedRows()) {
    rows.insert(idx.row());
  }
  return rows;
}

// The topic sets of every selectionChanged event the plugin received, in order.
std::vector<std::set<std::string>> reportedSelections() {
  std::vector<std::set<std::string>> out;
  for (const auto& ev : *recorder()) {
    const auto j = nlohmann::json::parse(ev.json);
    if (ev.name == "tbl" && j.contains("selected_items")) {
      out.push_back(j["selected_items"].get<std::set<std::string>>());
    }
  }
  return out;
}

QColor cellBackground(QTableWidget* tw, int row, int col = 1) {
  const QImage shot = tw->grab().toImage();
  const QRect cell = tw->visualRect(tw->model()->index(row, col));
  return shot.pixelColor(tw->viewport()->mapTo(tw, QPoint(cell.right() - 3, cell.center().y())));
}

// The lightness of the darkest pixel in a row's first cell: its text ink on a light backdrop.
int darkestInk(QTableWidget* tw, int row) {
  const QImage shot = tw->grab().toImage();
  const QRect cell = tw->visualItemRect(tw->item(row, 0)).translated(tw->viewport()->mapTo(tw, QPoint(0, 0)));
  int darkest = 255;
  for (int y = cell.top() + 2; y < cell.bottom() - 1; ++y) {
    for (int x = cell.left() + 2; x < cell.right() - 1; ++x) {
      darkest = std::min(darkest, shot.pixelColor(x, y).lightness());
    }
  }
  return darkest;
}

// The app stylesheet for `theme` ("light" or "dark") with its palette tokens expanded, as PJ::Theme applies it, and
// the palette itself.
std::pair<QString, std::map<QString, QString>> themeStyleSheet(const QString& theme) {
  QFile file(u":/resources/stylesheet_%1.qss"_s.arg(theme));
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
    return {};
  }
  QString qss = QString::fromUtf8(file.readAll());
  std::map<QString, QString> palette;
  const qsizetype start = qss.indexOf(u"PALETTE START"_s);
  const qsizetype end = qss.indexOf(u"PALETTE END"_s);
  for (const QString& raw : qss.mid(start, end - start).split(u'\n')) {
    const QString line = raw.trimmed();
    const qsizetype colon = line.indexOf(u':');
    if (line.startsWith(u"//"_s) || colon <= 0) {
      continue;
    }
    QString value = line.mid(colon + 1).trimmed();
    if (value.endsWith(u';')) {
      value.chop(1);
    }
    palette.emplace(line.left(colon).trimmed(), value.trimmed());
  }
  QString body = qss.mid(qss.indexOf(u'\n', end));
  for (const auto& [key, value] : palette) {
    body.replace(u"${"_s + key + u"}"_s, value);
  }
  return {body, palette};
}
}  // namespace

// The one test showing a window: a locked row paints with the selection fill (Qt's default style and the app's light
// and dark stylesheets, whose ::item:selected accent applies), a disabled-only row keeps the disabled look, and a click
// or Ctrl+click on the locked row changes nothing.
TEST(WidgetBindingLockedRows, LockedRowPaintsSelectedAndClicksChangeNothing) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);
  root.show();
  ASSERT_TRUE(QTest::qWaitForWindowExposed(&root));

  EXPECT_EQ(cellBackground(tw, 1), cellBackground(tw, 0)) << "default style";
  EXPECT_NE(cellBackground(tw, 2), cellBackground(tw, 0)) << "default style";
  EXPECT_GT(darkestInk(tw, 2), darkestInk(tw, 3) + 40) << "default style: a disabled-only row's text is grey";
  for (const QString& theme : {u"light"_s, u"dark"_s}) {
    const auto [qss, palette] = themeStyleSheet(theme);
    ASSERT_FALSE(qss.isEmpty()) << theme.toStdString();
    root.setStyleSheet(qss);
    EXPECT_EQ(cellBackground(tw, 0), QColor(palette.at(u"accent_checked"_s))) << theme.toStdString();
    EXPECT_EQ(cellBackground(tw, 1), QColor(palette.at(u"accent_checked"_s))) << theme.toStdString();
    EXPECT_EQ(cellBackground(tw, 2), QColor(palette.at(u"data_backdrop"_s))) << theme.toStdString();
    EXPECT_EQ(cellBackground(tw, 3), QColor(palette.at(u"data_backdrop"_s))) << theme.toStdString();
  }
  root.setStyleSheet(QString());
  // A cell without an item (a radio column, a ragged row) paints with its row.
  delete tw->takeItem(1, 1);
  EXPECT_EQ(cellBackground(tw, 1, 1), cellBackground(tw, 0, 1)) << "itemless cell of a locked row";

  for (const Qt::KeyboardModifiers mods :
       {Qt::KeyboardModifiers(Qt::NoModifier), Qt::KeyboardModifiers(Qt::ControlModifier)}) {
    QTest::mouseClick(tw->viewport(), Qt::LeftButton, mods, tw->visualItemRect(tw->item(1, 0)).center());
  }
  QTest::mouseClick(tw->viewport(), Qt::LeftButton, Qt::NoModifier, tw->visualItemRect(tw->item(2, 0)).center());
  EXPECT_TRUE(rowLocked(tw, 1));
  EXPECT_EQ(selectedViewRows(tw), (std::set<int>{0}));
  EXPECT_TRUE(reportedSelections().empty());
}

TEST(WidgetBindingLockedRows, LockedRowIsTaggedAndStaysDisabled) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);

  EXPECT_TRUE(rowLocked(tw, 1));
  EXPECT_FALSE(rowEnabled(tw, 1)) << "Qt keeps every gesture off a disabled item";
  EXPECT_EQ(tw->item(1, 0)->toolTip(), u"Always loaded"_s);
  EXPECT_FALSE(tw->item(2, 0)->data(PJ::kLockedRowRole).toBool()) << "disabled but unselected: not locked";
  EXPECT_FALSE(rowEnabled(tw, 2));
  EXPECT_FALSE(tw->item(0, 0)->data(PJ::kLockedRowRole).isValid()) << "a free row carries no role";
  EXPECT_EQ(selectedViewRows(tw), (std::set<int>{0}));

  // A user sort carries the role with the items.
  tw->sortItems(0, Qt::DescendingOrder);
  ASSERT_EQ(tw->item(0, 0)->text(), u"tf"_s);
  EXPECT_TRUE(rowLocked(tw, 0));
}

// selectionChanged carries only rows the user can change, never a locked or disabled one, through select-all, clear and
// a Toggle range across the lock (the path of a drag).
TEST(WidgetBindingLockedRows, ReportedSelectionsCarryOnlyFreeRows) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);

  tw->selectAll();
  tw->clearSelection();
  tw->selectionModel()->select(
      QItemSelection(tw->model()->index(0, 0), tw->model()->index(3, 1)), QItemSelectionModel::Toggle);
  tw->selectionModel()->select(tw->model()->index(1, 0), QItemSelectionModel::Toggle | QItemSelectionModel::Rows);
  const auto reported = reportedSelections();
  ASSERT_GE(reported.size(), 3u);
  EXPECT_EQ(
      std::vector<std::set<std::string>>(reported.begin(), reported.begin() + 3),
      (std::vector<std::set<std::string>>{{"a", "b"}, {}, {"a", "b"}}));
  for (const auto& topics : reported) {
    EXPECT_EQ(topics.count("tf") + topics.count("empty"), 0u);
  }
  EXPECT_TRUE(rowLocked(tw, 1)) << "no gesture releases a lock";
}

TEST(WidgetBindingLockedRows, PluginReleasingALockLeavesTheRowDisabled) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);

  PJ::applyWidgetData(&root, PJ::WidgetDataView(lockedTableJson({"a"})));
  EXPECT_FALSE(tw->item(1, 0)->data(PJ::kLockedRowRole).toBool());
  EXPECT_FALSE(rowEnabled(tw, 1));
  PJ::applyWidgetData(&root, PJ::WidgetDataView(lockedTableJson({"a", "tf"})));
  EXPECT_TRUE(rowLocked(tw, 1));

  // A delivery carrying only the selection keeps the disabled rows and re-decides the lock.
  nlohmann::json sel;
  sel["tbl"]["selected_items"] = {"b"};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(sel.dump()));
  EXPECT_FALSE(tw->item(1, 0)->data(PJ::kLockedRowRole).toBool());
  EXPECT_FALSE(rowEnabled(tw, 1));
  EXPECT_EQ(selectedViewRows(tw), (std::set<int>{3}));
  sel["tbl"]["selected_items"] = {"tf", "empty"};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(sel.dump()));
  EXPECT_TRUE(rowLocked(tw, 1));
  EXPECT_TRUE(rowLocked(tw, 2));
  EXPECT_TRUE(selectedViewRows(tw).empty());
  EXPECT_TRUE(reportedSelections().empty()) << "plugin-driven changes emit nothing";
}

// A filter rewrites the rows in place (same count): an explicit empty disabled_rows re-enables the row disabled before,
// and a lock released with the row enabled leaves no selection behind.
TEST(WidgetBindingLockedRows, EmptyDisabledRowsReEnablesEveryRow) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  PJ::WidgetData first;
  first.setTableHeaders("tbl", {"Topic"});
  first.setTableRows("tbl", std::vector<std::vector<std::string>>{{"a"}, {"b"}});
  first.setDisabledRows("tbl", {1});
  first.setSelectedItems("tbl", {"b"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(first.toJson()));
  ASSERT_TRUE(tw->item(1, 0)->data(PJ::kLockedRowRole).toBool());
  QTableWidgetItem* const kept = tw->item(1, 0);

  PJ::WidgetData second;
  second.setTableHeaders("tbl", {"Topic"});
  second.setTableRows("tbl", std::vector<std::vector<std::string>>{{"a"}, {"c"}});
  second.setDisabledRows("tbl", {});
  second.setSelectedItems("tbl", {"a"});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(second.toJson()));
  ASSERT_EQ(tw->item(1, 0), kept) << "the in-place rewrite path";
  EXPECT_TRUE(rowEnabled(tw, 1));
  EXPECT_FALSE(tw->item(1, 0)->data(PJ::kLockedRowRole).toBool());
  EXPECT_EQ(selectedViewRows(tw), (std::set<int>{0}));

  // Out-of-range indices disable nothing either.
  nlohmann::json out_of_range;
  out_of_range["tbl"]["disabled_rows"] = {7};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(out_of_range.dump()));
  EXPECT_TRUE(rowEnabled(tw, 0));
  EXPECT_TRUE(rowEnabled(tw, 1));
}

// A lock comes only from the plugin's selection: disabled_rows without a selection keeps the locks as tagged and never
// turns a row the user selected into one.
TEST(WidgetBindingLockedRows, DisabledRowsAloneNeverLockTheUsersSelection) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);
  tw->selectRow(3);
  ASSERT_EQ(selectedViewRows(tw), (std::set<int>{0, 3}));

  nlohmann::json d;
  d["tbl"]["disabled_rows"] = {1, 2, 3};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));
  EXPECT_TRUE(rowLocked(tw, 1)) << "the plugin's lock stays";
  EXPECT_FALSE(rowEnabled(tw, 3));
  EXPECT_FALSE(tw->item(3, 0)->data(PJ::kLockedRowRole).toBool()) << "the user's selection is not the plugin's";
}

// Without disabled_rows the current disabled state is read from the first cell holding an item: column 0 can be
// itemless (a radio column).
TEST(WidgetBindingLockedRows, SelectionOnlyDeliveryReadsTheFirstCellWithAnItem) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);
  for (int r = 0; r < tw->rowCount(); ++r) {
    delete tw->takeItem(r, 0);
  }

  nlohmann::json sel;
  sel["tbl"]["selected_rows"] = {2};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(sel.dump()));
  EXPECT_TRUE(tw->item(2, 1)->data(PJ::kLockedRowRole).toBool());
  EXPECT_FALSE(tw->item(1, 1)->data(PJ::kLockedRowRole).toBool());
  EXPECT_FALSE(tw->item(2, 1)->flags().testFlag(Qt::ItemIsEnabled));
}

// Under Qt's own sorting the role follows its row, the plugin's selection is matched by key, and events still carry
// only free rows.
TEST(WidgetBindingLockedRows, SortedTableKeepsTheLockOnItsRow) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);
  tw->setSortingEnabled(true);
  tw->sortItems(0, Qt::DescendingOrder);
  ASSERT_EQ(columnTexts(tw, 0), (std::vector<std::string>{"tf", "empty", "b", "a"}));
  EXPECT_TRUE(rowLocked(tw, 0));
  EXPECT_FALSE(tw->item(1, 0)->data(PJ::kLockedRowRole).toBool());

  PJ::applyWidgetData(&root, PJ::WidgetDataView(lockedTableJson({"a", "tf"})));
  const std::vector<std::string> order = columnTexts(tw, 0);
  const auto tf_row = static_cast<int>(std::find(order.begin(), order.end(), "tf") - order.begin());
  ASSERT_LT(tf_row, tw->rowCount());
  EXPECT_TRUE(rowLocked(tw, tf_row));
  tw->selectAll();
  ASSERT_FALSE(reportedSelections().empty());
  EXPECT_EQ(reportedSelections().back(), (std::set<std::string>{"a", "b"}));
}

// A lock the plugin releases in a delivery without a selection keeps the plugin's selection: the row is enabled and
// selected.
TEST(WidgetBindingLockedRows, ReleasedLockWithoutSelectionKeepsTheRowSelected) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);

  nlohmann::json d;
  d["tbl"]["disabled_rows"] = {2};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));
  EXPECT_TRUE(rowEnabled(tw, 1));
  EXPECT_FALSE(tw->item(1, 0)->data(PJ::kLockedRowRole).toBool());
  EXPECT_EQ(selectedViewRows(tw), (std::set<int>{0, 1}));
  EXPECT_TRUE(reportedSelections().empty());
}

// Disabling a row without a selection keeps the user's stored selection: re-enabled, the row comes back selected and
// the next event carries it.
TEST(WidgetBindingLockedRows, DisablingAnUnlockedRowKeepsItsStoredSelection) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);
  tw->selectRow(3);
  ASSERT_EQ(selectedViewRows(tw), (std::set<int>{0, 3}));

  nlohmann::json d;
  d["tbl"]["disabled_rows"] = {1, 2, 3};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));
  EXPECT_EQ(selectedViewRows(tw), (std::set<int>{0}));
  d["tbl"]["disabled_rows"] = {1, 2};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));
  EXPECT_TRUE(rowEnabled(tw, 3));
  EXPECT_TRUE(tw->item(3, 0)->isSelected());
  recorder()->clear();
  tw->selectionModel()->select(tw->model()->index(0, 0), QItemSelectionModel::Deselect | QItemSelectionModel::Rows);
  ASSERT_FALSE(reportedSelections().empty());
  EXPECT_EQ(reportedSelections().back(), (std::set<std::string>{"b"}));
}

// A delivery echoing the user's selection while a drag or Shift range is in progress leaves that range open: the next
// step of the gesture replaces it instead of adding to a frozen copy.
TEST(WidgetBindingLockedRows, EchoedDeliveryKeepsTheInProgressRange) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);

  tw->selectionModel()->select(
      QItemSelection(tw->model()->index(0, 0), tw->model()->index(3, 1)),
      QItemSelectionModel::Select | QItemSelectionModel::Rows);
  ASSERT_EQ(selectedViewRows(tw), (std::set<int>{0, 3}));
  PJ::applyWidgetData(&root, PJ::WidgetDataView(lockedTableJson({"a", "tf", "b"})));
  tw->selectionModel()->select(
      tw->model()->index(0, 0), QItemSelectionModel::Select | QItemSelectionModel::Current | QItemSelectionModel::Rows);
  EXPECT_EQ(selectedViewRows(tw), (std::set<int>{0}));
}

// The lock belongs to the row's key text (the column tableRowKeyText reads): a streamed count or rate in another column
// keeps it.
TEST(WidgetBindingLockedRows, NonKeyCellUpdateKeepsTheLock) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);

  PJ::WidgetData tick;
  tick.setTableRows("tbl", std::vector<std::vector<std::string>>{{"a", "x"}, {"tf", "7"}, {"empty", "x"}, {"b", "x"}});
  tick.setDisabledRows("tbl", {1, 2});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(tick.toJson()));
  ASSERT_EQ(tw->item(1, 1)->text(), u"7"_s);
  EXPECT_TRUE(rowLocked(tw, 1));
}

// A row with no item at all has nothing to disable: selected by the plugin, it stays selected.
TEST(WidgetBindingLockedRows, ItemlessRowIsNeverLocked) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = new QTableWidget(&root);
  tw->setObjectName("tbl");
  PJ::WidgetData wd;
  wd.setTableHeaders("tbl", {"Topic"});
  wd.setTableRows("tbl", std::vector<std::vector<std::string>>{{"a"}, {}});
  wd.setDisabledRows("tbl", {1});
  wd.setSelectedRows("tbl", {1});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(wd.toJson()));
  ASSERT_EQ(tw->item(1, 0), nullptr);
  EXPECT_EQ(selectedViewRows(tw), (std::set<int>{1}));
}

// A delivery carrying only a selection leaves every item's enabled flag alone.
TEST(WidgetBindingLockedRows, SelectionOnlyDeliveryLeavesEnabledFlags) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);
  tw->item(0, 1)->setFlags(tw->item(0, 1)->flags() & ~Qt::ItemIsEnabled);

  nlohmann::json sel;
  sel["tbl"]["selected_items"] = {"a", "tf"};
  PJ::applyWidgetData(&root, PJ::WidgetDataView(sel.dump()));
  EXPECT_FALSE(tw->item(0, 1)->flags().testFlag(Qt::ItemIsEnabled));
  EXPECT_TRUE(rowLocked(tw, 1));
}

// Arrow keys step over a locked row and Space toggles only free rows: the keyboard never reaches the lock.
TEST(WidgetBindingLockedRows, KeyboardNeverReachesALockedRow) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);
  tw->setCurrentCell(0, 0, QItemSelectionModel::NoUpdate);

  QTest::keyClick(tw, Qt::Key_Down);
  EXPECT_EQ(tw->currentRow(), 3) << "the locked and disabled rows are skipped";
  QTest::keyClick(tw, Qt::Key_Space);
  QTest::keyClick(tw, Qt::Key_Up);
  EXPECT_EQ(tw->currentRow(), 0);
  QTest::keyClick(tw, Qt::Key_Space);
  tw->selectionModel()->setCurrentIndex(tw->model()->index(1, 0), QItemSelectionModel::NoUpdate);
  QTest::keyClick(tw, Qt::Key_Space);
  EXPECT_TRUE(rowLocked(tw, 1));
  EXPECT_FALSE(rowEnabled(tw, 1));
  for (const int row : selectedViewRows(tw)) {
    EXPECT_TRUE(row == 0 || row == 3) << row;
  }
  for (const auto& topics : reportedSelections()) {
    EXPECT_EQ(topics.count("tf") + topics.count("empty"), 0u);
  }
}

// A rows rewrite clears the tag of every row whose content changed: a lock belongs to the topic, not the position.
TEST(WidgetBindingLockedRows, RewrittenRowsDropTheirLock) {
  qapp();
  recorder()->clear();
  QWidget root;
  auto* tw = lockedTable(root);

  PJ::WidgetData moved;
  moved.setTableRows("tbl", std::vector<std::vector<std::string>>{{"tf", "x"}, {"a", "x"}, {"empty", "x"}, {"b", "x"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(moved.toJson()));
  ASSERT_EQ(tw->item(1, 0)->text(), u"a"_s);
  for (int r = 0; r < tw->rowCount(); ++r) {
    EXPECT_FALSE(tw->item(r, 0)->data(PJ::kLockedRowRole).toBool()) << r;
  }

  PJ::applyWidgetData(&root, PJ::WidgetDataView(lockedTableJson({"a", "tf"})));
  ASSERT_TRUE(rowLocked(tw, 1));
  PJ::WidgetData fewer;
  fewer.setTableRows("tbl", std::vector<std::vector<std::string>>{{"a", "x"}, {"tf", "x"}});
  PJ::applyWidgetData(&root, PJ::WidgetDataView(fewer.toJson()));
  ASSERT_EQ(tw->rowCount(), 2);
  for (int r = 0; r < tw->rowCount(); ++r) {
    EXPECT_FALSE(tw->item(r, 0)->data(PJ::kLockedRowRole).toBool()) << r;
  }
}

// An explicit disabled_rows, even empty, enables every row it does not name, a .ui-declared disabled item included.
TEST(WidgetBindingLockedRows, EmptyDisabledRowsEnablesAUiDisabledItem) {
  qapp();
  QWidget root;
  auto* tw = new QTableWidget(2, 1, &root);
  tw->setObjectName("tbl");
  tw->setItem(0, 0, new QTableWidgetItem(u"a"_s));
  auto* declared = new QTableWidgetItem(u"b"_s);
  declared->setFlags(declared->flags() & ~(Qt::ItemIsEnabled | Qt::ItemIsSelectable));
  tw->setItem(1, 0, declared);

  nlohmann::json d;
  d["tbl"]["disabled_rows"] = nlohmann::json::array();
  PJ::applyWidgetData(&root, PJ::WidgetDataView(d.dump()));
  EXPECT_TRUE(rowEnabled(tw, 1));
}

#include "widget_binding_test.moc"
