// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "ui/BatchLoadDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileInfo>
#include <QLabel>
#include <QLayout>
#include <QListWidgetItem>
#include <QPushButton>
#include <QSettings>
#include <QVBoxLayout>

#include "pj_widgets/DualOptionsWidget.h"
#include "ui/LoaderChoiceDialog.h"
#include "ui_BatchLoadDialog.h"

using namespace Qt::StringLiterals;

namespace PJ {
namespace {

// Persisted name: the mode the last accepted batch used.
constexpr auto kModeKey = "BatchLoad/dialog_mode";

}  // namespace

BatchLoadDialog::BatchLoadDialog(
    const QStringList& paths, const std::vector<ExtensionLoaders>& extensions, bool list_files, QWidget* parent)
    : Dialog(parent), ui_(new Ui::BatchLoadDialog), extensions_(extensions) {
  setDialogTitle(tr("Load Data"));
  auto* body = new QWidget;
  ui_->setupUi(body);
  contentLayout()->addWidget(body);

  ui_->labelPrompt->setText(tr("Loading %1 files.").arg(paths.size()));
  // One row per file type several loaders claim: genuinely dynamic, from the installed plugins.
  for (const ExtensionLoaders& loaders : extensions_) {
    if (loaders.choices.size() < 2) {
      continue;
    }
    auto* list = new QListWidget;
    list->setObjectName(u"loaderList"_s + loaders.extension);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideRight);
    for (const LoaderChoice& choice : loaders.choices) {
      auto* item = new QListWidgetItem(LoaderChoiceDialog::choiceLabel(loaders, choice), list);
      item->setData(Qt::UserRole, choice.manifest_id);
      if (choice.manifest_id == loaders.preselected) {
        list->setCurrentItem(item);
      }
    }
    if (list->currentItem() == nullptr) {
      list->setCurrentRow(0);
    }
    // As tall as its rows: a handful of loaders at most.
    list->setFixedHeight(list->sizeHintForRow(0) * list->count() + 2 * list->frameWidth());
    connect(list, &QListWidget::currentRowChanged, this, &BatchLoadDialog::updateModeVisibility);
    ui_->layoutLoaders->addWidget(new QLabel(tr("%1 files (%2):").arg(loaders.extension).arg(loaders.file_count)));
    ui_->layoutLoaders->addWidget(list);
    loader_lists_.insert(loaders.extension, list);
  }
  const bool choose_loaders = !loader_lists_.isEmpty();
  ui_->labelLoaders->setVisible(choose_loaders);
  ui_->checkLoadersThisSession->setVisible(choose_loaders);
  // Segment order is BatchDialogMode's order.
  ui_->dialogMode->setOptions({tr("Show all"), tr("Show first"), tr("Skip")});
  const auto show_hint = [this](int index) {
    static const char* const kHints[] = {
        QT_TR_NOOP("Every file shows its loader's dialog."),
        QT_TR_NOOP("The first file of each format shows its dialog; the others reuse its settings."),
        QT_TR_NOOP("Every file uses its format's last settings; a format never configured still asks."),
    };
    ui_->labelDialogModeHint->setText(tr(kHints[index]));
  };
  connect(ui_->dialogMode, &DualOptionsWidget::selectionChanged, this, show_hint);
  const int saved = QSettings().value(kModeKey, static_cast<int>(BatchDialogMode::kShowFirst)).toInt();
  const bool known = saved >= 0 && saved <= static_cast<int>(BatchDialogMode::kSkip);
  ui_->dialogMode->setSelectedIndex(known ? saved : static_cast<int>(BatchDialogMode::kShowFirst));
  show_hint(ui_->dialogMode->selectedIndex());
  updateModeVisibility();

  ui_->labelCompare->setVisible(list_files);
  ui_->listFiles->setVisible(list_files);
  if (list_files) {
    QStringList names;
    for (const QString& path : paths) {
      names.push_back(QFileInfo(path).fileName());
    }
    for (qsizetype index = 0; index < paths.size(); ++index) {
      // Same-named files (one run per folder) are told apart by their folder.
      const QString label =
          names.count(names[index]) > 1 ? QFileInfo(paths[index]).dir().dirName() + u'/' + names[index] : names[index];
      auto* item = new QListWidgetItem(label, ui_->listFiles);
      item->setData(Qt::UserRole, paths[index]);
      item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
      item->setCheckState(Qt::Checked);
    }
  }
  QPushButton* ok = ui_->buttonBox->button(QDialogButtonBox::Ok);
  connect(ui_->listFiles, &QListWidget::itemChanged, this, [this, ok]() { ok->setEnabled(!checkedPaths().isEmpty()); });
  connect(ui_->buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(ui_->buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
  ok->setFocus();

  // The frameless Dialog chrome otherwise opens at its base minimum and clips the content.
  layout()->activate();
  resize(sizeHint());
}

BatchLoadDialog::~BatchLoadDialog() {
  delete ui_;
}

bool BatchLoadDialog::asksMode() const {
  return FileLoader::batchRepeatsADialog(extensions_, chosenLoaders());
}

void BatchLoadDialog::updateModeVisibility() {
  const bool ask_mode = asksMode();
  ui_->labelDialogMode->setVisible(ask_mode);
  ui_->dialogMode->setVisible(ask_mode);
  ui_->labelDialogModeHint->setVisible(ask_mode);
  // Separates the two questions only when both are asked.
  ui_->lineLoaders->setVisible(ask_mode && !loader_lists_.isEmpty());
  if (isVisible()) {
    layout()->activate();
    resize(width(), sizeHint().height());
  }
}

QHash<QString, QString> BatchLoadDialog::chosenLoaders() const {
  QHash<QString, QString> chosen;
  for (auto it = loader_lists_.cbegin(); it != loader_lists_.cend(); ++it) {
    if (const QListWidgetItem* item = it.value()->currentItem(); item != nullptr) {
      chosen.insert(it.key(), item->data(Qt::UserRole).toString());
    }
  }
  return chosen;
}

BatchDialogMode BatchLoadDialog::mode() const {
  // Without the choice, every file shows its dialog.
  return asksMode() ? static_cast<BatchDialogMode>(ui_->dialogMode->selectedIndex()) : BatchDialogMode::kShowAll;
}

QStringList BatchLoadDialog::checkedPaths() const {
  QStringList paths;
  for (int row = 0; row < ui_->listFiles->count(); ++row) {
    if (ui_->listFiles->item(row)->checkState() == Qt::Checked) {
      paths.push_back(ui_->listFiles->item(row)->data(Qt::UserRole).toString());
    }
  }
  return paths;
}

void BatchLoadDialog::ask(
    QWidget* parent, const QStringList& paths, const std::vector<ExtensionLoaders>& extensions, bool list_files,
    std::function<void(std::optional<Answer>)> on_done) {
  auto* dialog = new BatchLoadDialog(paths, extensions, list_files, parent);
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  connect(dialog, &QDialog::finished, dialog, [dialog, on_done = std::move(on_done)](int result) {
    if (result != QDialog::Accepted) {
      on_done(std::nullopt);
      return;
    }
    const BatchDialogMode mode = dialog->mode();
    if (dialog->asksMode()) {
      QSettings().setValue(kModeKey, static_cast<int>(mode));
    }
    on_done(
        Answer{
            .batch = std::make_shared<LoadBatch>(LoadBatch{
                .mode = mode, .prompted = {}, .cancelled = {}, .loaders = dialog->chosenLoaders(), .declined = {}}),
            .compared = dialog->checkedPaths(),
            .loaders_this_session = dialog->ui_->checkLoadersThisSession->isChecked(),
        });
  });
#ifdef PJ_TARGET_WASM
  dialog->open();
#else
  dialog->exec();
#endif
}

}  // namespace PJ
