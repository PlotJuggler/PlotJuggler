// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "ui/LoaderChoiceDialog.h"

#include <QDialogButtonBox>
#include <QLayout>
#include <QListWidgetItem>
#include <QPushButton>

#include "ui_LoaderChoiceDialog.h"

namespace PJ {

LoaderChoiceDialog::LoaderChoiceDialog(
    const QString& file_name, const std::vector<FileLoader::LoaderChoice>& choices, QWidget* parent)
    : Dialog(parent), ui_(new Ui::LoaderChoiceDialog) {
  setDialogTitle(tr("Load Data"));
  auto* body = new QWidget;
  ui_->setupUi(body);
  contentLayout()->addWidget(body);

  ui_->labelPrompt->setText(tr("Several plugins can open %1. Which one should load it?").arg(file_name));
  for (const FileLoader::LoaderChoice& choice : choices) {
    auto* item = new QListWidgetItem(choice.name, ui_->listLoaders);
    item->setData(Qt::UserRole, choice.manifest_id);
  }
  ui_->listLoaders->setCurrentRow(0);
  // As tall as its rows: a handful of loaders at most.
  ui_->listLoaders->setFixedHeight(
      ui_->listLoaders->sizeHintForRow(0) * ui_->listLoaders->count() + 2 * ui_->listLoaders->frameWidth());
  connect(ui_->listLoaders, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
  connect(ui_->buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(ui_->buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
  ui_->listLoaders->setFocus();

  // The frameless Dialog chrome otherwise opens at its base minimum and clips the content.
  layout()->activate();
  resize(sizeHint());
}

LoaderChoiceDialog::~LoaderChoiceDialog() {
  delete ui_;
}

QString LoaderChoiceDialog::chosenManifestId() const {
  const QListWidgetItem* item = ui_->listLoaders->currentItem();
  return item != nullptr ? item->data(Qt::UserRole).toString() : QString();
}

void LoaderChoiceDialog::ask(
    QWidget* parent, const QString& file_name, const std::vector<FileLoader::LoaderChoice>& choices,
    std::function<void(std::optional<QString>)> on_done) {
  auto* dialog = new LoaderChoiceDialog(file_name, choices, parent);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  connect(dialog, &QDialog::finished, dialog, [dialog, on_done = std::move(on_done)](int result) {
    const QString chosen = dialog->chosenManifestId();
    on_done(result == QDialog::Accepted && !chosen.isEmpty() ? std::optional<QString>(chosen) : std::nullopt);
  });
#ifdef PJ_TARGET_WASM
  dialog->open();
#else
  dialog->exec();
#endif
}

}  // namespace PJ
