#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QString>
#include <functional>
#include <optional>

#include "FileLoader.h"
#include "pj_widgets/Dialog.h"

namespace Ui {
class LoaderChoiceDialog;
}

namespace PJ {

// Asked when several installed loaders open the same file type and nothing names one: which loader reads the file,
// and whether that holds for the rest of this run.
class LoaderChoiceDialog : public Dialog {
  Q_OBJECT
 public:
  LoaderChoiceDialog(const QString& file_name, const ExtensionLoaders& loaders, QWidget* parent);
  ~LoaderChoiceDialog() override;

  // Shows the dialog application-modal without a nested event loop (it is awaited inside the load coroutine) and
  // returns at once: `on_done` receives the answer, or nullopt on Cancel. The returned function closes a still-open
  // dialog without calling `on_done`. The FileLoader::LoaderChooser contract.
  static std::function<void()> ask(
      QWidget* parent, const QString& file_name, const ExtensionLoaders& loaders,
      std::function<void(std::optional<LoaderAnswer>)> on_done);

  // A choice's list label; two loaders with one display name (a fork beside the official plugin) are told apart by
  // their manifest id. Also used by BatchLoadDialog.
  static QString choiceLabel(const ExtensionLoaders& loaders, const LoaderChoice& choice);

 private:
  [[nodiscard]] std::optional<LoaderAnswer> answer() const;

  Ui::LoaderChoiceDialog* ui_;
};

}  // namespace PJ
