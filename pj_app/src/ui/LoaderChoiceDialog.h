#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QString>
#include <functional>
#include <optional>
#include <vector>

#include "FileLoader.h"
#include "pj_widgets/Dialog.h"

namespace Ui {
class LoaderChoiceDialog;
}

namespace PJ {

// Asked when several installed loaders open the same file type and nothing names one: which loader reads the file.
class LoaderChoiceDialog : public Dialog {
  Q_OBJECT
 public:
  // `choices` in catalog order; the first is preselected.
  LoaderChoiceDialog(const QString& file_name, const std::vector<FileLoader::LoaderChoice>& choices, QWidget* parent);
  ~LoaderChoiceDialog() override;

  // `on_done` receives the chosen manifest id, or nullopt on Cancel; the same desktop-modal / browser-async contract
  // as BatchLoadDialog::ask.
  static void ask(
      QWidget* parent, const QString& file_name, const std::vector<FileLoader::LoaderChoice>& choices,
      std::function<void(std::optional<QString>)> on_done);

 private:
  [[nodiscard]] QString chosenManifestId() const;

  Ui::LoaderChoiceDialog* ui_;
};

}  // namespace PJ
