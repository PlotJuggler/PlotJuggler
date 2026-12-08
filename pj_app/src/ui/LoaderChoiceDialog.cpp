// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "ui/LoaderChoiceDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QLayout>
#include <QListWidgetItem>
#include <QPointer>
#include <algorithm>

#include "ui_LoaderChoiceDialog.h"

namespace PJ {

LoaderChoiceDialog::LoaderChoiceDialog(const QString& file_name, const ExtensionLoaders& loaders, QWidget* parent)
    : Dialog(parent), ui_(new Ui::LoaderChoiceDialog) {
  setDialogTitle(tr("Load Data"));
  auto* body = new QWidget;
  ui_->setupUi(body);
  contentLayout()->addWidget(body);

  ui_->labelPrompt->setText(tr("Several plugins can open %1. Which one should load it?").arg(file_name));
  ui_->checkThisSession->setText(tr("Don't ask again for %1 files in this session").arg(loaders.extension));
  for (const LoaderChoice& choice : loaders.choices) {
    auto* item = new QListWidgetItem(choiceLabel(loaders, choice), ui_->listLoaders);
    item->setData(Qt::UserRole, choice.manifest_id);
    if (choice.manifest_id == loaders.preselected) {
      ui_->listLoaders->setCurrentItem(item);
    }
  }
  if (ui_->listLoaders->currentItem() == nullptr) {
    ui_->listLoaders->setCurrentRow(0);
  }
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

std::optional<LoaderAnswer> LoaderChoiceDialog::answer() const {
  const QListWidgetItem* item = ui_->listLoaders->currentItem();
  if (item == nullptr) {
    return std::nullopt;
  }
  return LoaderAnswer{
      .manifest_id = item->data(Qt::UserRole).toString(),
      .this_session = ui_->checkThisSession->isChecked(),
  };
}

QString LoaderChoiceDialog::choiceLabel(const ExtensionLoaders& loaders, const LoaderChoice& choice) {
  const bool shared_name = std::ranges::count_if(loaders.choices, [&choice](const LoaderChoice& other) {
                             return other.name == choice.name;
                           }) > 1;
  return shared_name ? QStringLiteral("%1 (%2)").arg(choice.name, choice.manifest_id) : choice.name;
}

std::function<void()> LoaderChoiceDialog::ask(
    QWidget* parent, const QString& file_name, const ExtensionLoaders& loaders,
    std::function<void(std::optional<LoaderAnswer>)> on_done) {
  auto* dialog = new LoaderChoiceDialog(file_name, loaders, parent);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  auto done = std::make_shared<std::function<void(std::optional<LoaderAnswer>)>>(std::move(on_done));
  connect(dialog, &QDialog::finished, dialog, [dialog, done](int result) {
    if (*done) {
      auto call = std::exchange(*done, nullptr);
      call(result == QDialog::Accepted ? dialog->answer() : std::nullopt);
    }
  });
  // show(), not open() or exec(): open() downgrades ApplicationModal to WindowModal (floating docks stay usable), and
  // exec() would spin a nested event loop inside the load coroutine.
  dialog->setWindowModality(Qt::ApplicationModal);
  dialog->show();
  return [guard = QPointer<LoaderChoiceDialog>(dialog), done]() {
    *done = nullptr;
    if (guard) {
      guard->reject();
    }
  };
}

}  // namespace PJ
