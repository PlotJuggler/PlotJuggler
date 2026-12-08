#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QStringList>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "FileLoader.h"
#include "pj_widgets/Dialog.h"

class QListWidget;

namespace Ui {
class BatchLoadDialog;
}

namespace PJ {

// Asked once, before the files of a batch (several files picked or listed together) start loading: which loader reads
// each file type several installed loaders claim, how the loaders' configuration dialogs behave for the batch
// (remembered across sessions), when one would repeat with the loaders chosen, and, when a layout comes with the
// files, which files get their own copy of its tabs (all checked by default).
class BatchLoadDialog : public Dialog {
  Q_OBJECT
 public:
  struct Answer {
    std::shared_ptr<LoadBatch> batch;   // for every file's LoadHints
    QStringList compared;               // the checked files' paths, in list order; empty without a layout
    bool loaders_this_session = false;  // batch->loaders hold for the rest of the run (LoaderAnswer::this_session)
  };

  // `extensions` (FileLoader::loadersFor) offers a loader choice for each type with several loaders, and decides
  // whether the dialog-mode choice shows; without it the batch shows every dialog. `list_files` lists `paths` to
  // choose which files get the layout's tabs.
  BatchLoadDialog(
      const QStringList& paths, const std::vector<ExtensionLoaders>& extensions, bool list_files,
      QWidget* parent = nullptr);
  ~BatchLoadDialog() override;

  // `on_done` receives the answer, or nullopt on Cancel; the same desktop-modal / browser-async contract as
  // LayoutDatasetDialog::ask. An accepted answer that showed the dialog-mode choice stores the mode for the next
  // batch.
  static void ask(
      QWidget* parent, const QStringList& paths, const std::vector<ExtensionLoaders>& extensions, bool list_files,
      std::function<void(std::optional<Answer>)> on_done);

 private:
  [[nodiscard]] bool asksMode() const;
  [[nodiscard]] BatchDialogMode mode() const;
  [[nodiscard]] QStringList checkedPaths() const;
  [[nodiscard]] QHash<QString, QString> chosenLoaders() const;
  void updateModeVisibility();

  Ui::BatchLoadDialog* ui_;
  std::vector<ExtensionLoaders> extensions_;
  QHash<QString, QListWidget*> loader_lists_;  // extension -> its loader list, for the types with a choice
};

}  // namespace PJ
