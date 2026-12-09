#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QDialog>
#include <QList>
#include <QString>

#include "pj_widgets/ChromeMetrics.h"

class QButtonGroup;
class QHBoxLayout;
class QPushButton;
class QVBoxLayout;

namespace PJ {

class SectionHeaderBand;

/// Popup with a "Width" and a "Style" section and a reset button, laid out like the plot-config page's own Curve Width
/// / Curve Style sections (same order): a section header band over a flat strip of exclusive icon buttons, sized by the
/// chrome metrics. It knows no plot: the host supplies each strip's options as plain ids, and an id is whatever the
/// host maps back (a style enum value, a width index). Qt::Popup like ColorPickerPopup, so a click outside or Escape
/// closes it; the buttons never open a menu or a drop-down, which would close it.
///
/// The popup holds no state of its own beyond the buttons: the host answers every signal and then calls setState, which
/// is also how a choice the host normalizes (a choice equal to the shared setting) comes back as the shared one.
class CurveStylePickerPopup : public QDialog {
  Q_OBJECT
 public:
  struct Option {
    int id = 0;
    QString tooltip;
    QString icon_path;  // ":/resources/svg/..." (a themed SVG, re-tinted on a theme switch)
  };

  explicit CurveStylePickerPopup(QWidget* parent = nullptr);

  /// Replaces the buttons of the style / width strip. Call before setState.
  void setStyleOptions(const QList<Option>& options);
  void setWidthOptions(const QList<Option>& options);

  /// The reset button's text and tooltip ("Reset Style": the host names what the choice goes back to).
  void setResetText(const QString& text, const QString& tooltip);

  /// Sizes the buttons and headers like the plot-config page's. The host forwards its chromeMetricsChanged broadcast;
  /// a popup never told keeps the first-launch defaults.
  void setChromeMetrics(const ChromeMetrics& metrics);

  /// Checks the button of `style_id` / `width_id` (a row with no such id keeps its check) and enables the reset button
  /// while `overridden`, i.e. while the host holds a choice of its own. Silent: emits nothing.
  void setState(int style_id, int width_id, bool overridden);

 signals:
  void styleChosen(int id);
  void widthChosen(int id);
  /// The reset button: the host drops its own choices.
  void resetRequested();

 private:
  // One section: its header band, the strip's layout and the exclusive group of the strip's buttons.
  struct Section {
    SectionHeaderBand* header = nullptr;
    QHBoxLayout* strip = nullptr;
    QButtonGroup* group = nullptr;
  };

  Section makeSection(QVBoxLayout* outer, const QString& title);
  void setOptions(Section& section, const QList<Option>& options);
  void applyButtonMetrics(const Section& section) const;

  Section style_;
  Section width_;
  QPushButton* reset_button_ = nullptr;
  ChromeMetrics metrics_;
};

}  // namespace PJ
