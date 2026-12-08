// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
#include "ui/Scene2DConfigPanel.h"

#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include "pj_scene2d_widgets/Scene2DDockWidget.h"
#include "pj_scene2d_widgets/media_viewer_widget.h"
#include "pj_scene_common/scene_dock_widget.h"
#include "pj_scene_common/scene_layer.h"
#include "pj_widgets/ConfigPanelHost.h"
#include "pj_widgets/DualOptionsWidget.h"
#include "pj_widgets/FrameworkTokens.h"
#include "pj_widgets/LayerListView.h"
#include "pj_widgets/SectionHeaderBand.h"

namespace PJ {

namespace {
// LayerListView's opaque qint64 row key is the layer's ObjectTopicId.
[[nodiscard]] ObjectTopicId toTopicId(qint64 id) {
  ObjectTopicId tid;
  tid.id = static_cast<uint32_t>(id);
  return tid;
}

/// The row of `layer`, its warning and the dock's status included.
[[nodiscard]] LayerRow rowOf(const SceneDockWidget& dock, const ISceneLayer& layer) {
  const auto info = layer.info();
  return LayerRow{
      .id = info.topic_id.id,
      .name = info.display_name,
      .visible = info.visible,
      .warn = !layer.warning().isEmpty(),
      .warning_reason = layer.warning(),
      .status = dock.layerStatus(info.topic_id)};
}
}  // namespace

Scene2DConfigPanel::Scene2DConfigPanel(QWidget* parent) : QWidget(parent) {
  // Zero outer margins so the section bands span edge to edge; each block under a band re-adds its own inset.
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(
      PJ::theme::space(theme::Space::None), PJ::theme::space(theme::Space::None), PJ::theme::space(theme::Space::None),
      PJ::theme::space(theme::Space::None));
  root->setSpacing(PJ::theme::space(theme::Space::None));

  root->addWidget(new SectionHeaderBand(tr("Layers"), this));
  auto* layers_host = new QWidget(this);
  auto* layers_layout = new QVBoxLayout(layers_host);
  layers_layout->setContentsMargins(
      PJ::theme::space(theme::Space::Comfortable), PJ::theme::space(theme::Space::Snug),
      PJ::theme::space(theme::Space::Comfortable), PJ::theme::space(theme::Space::Snug));
  list_ = new LayerListView(layers_host);
  layers_layout->addWidget(list_);
  root->addWidget(layers_host);

  rotation_section_ = new QWidget(this);
  auto* rotation_layout = new QVBoxLayout(rotation_section_);
  rotation_layout->setContentsMargins(
      PJ::theme::space(theme::Space::None), PJ::theme::space(theme::Space::None), PJ::theme::space(theme::Space::None),
      PJ::theme::space(theme::Space::None));
  rotation_layout->setSpacing(PJ::theme::space(theme::Space::None));
  rotation_layout->addWidget(new SectionHeaderBand(tr("Rotation"), rotation_section_));
  auto* rotation_host = new QWidget(rotation_section_);
  auto* rotation_host_layout = new QVBoxLayout(rotation_host);
  rotation_host_layout->setContentsMargins(
      PJ::theme::space(theme::Space::Comfortable), PJ::theme::space(theme::Space::Snug),
      PJ::theme::space(theme::Space::Comfortable), PJ::theme::space(theme::Space::Snug));
  rotation_ = new DualOptionsWidget(
      QStringList{QStringLiteral("0°"), QStringLiteral("90°"), QStringLiteral("-90°"), QStringLiteral("180°")},
      rotation_host);
  rotation_->setObjectName(QStringLiteral("scene2dRotation"));
  rotation_->setToolTip(tr("Rotate every layer clockwise"));
  rotation_host_layout->addWidget(rotation_);
  rotation_layout->addWidget(rotation_host);
  rotation_section_->setVisible(false);
  root->addWidget(rotation_section_);

  root->addWidget(new SectionHeaderBand(tr("Settings"), this));
  auto* settings_host = new QWidget(this);
  auto* settings_layout = new QVBoxLayout(settings_host);
  settings_layout->setContentsMargins(
      PJ::theme::space(theme::Space::Comfortable), PJ::theme::space(theme::Space::Snug),
      PJ::theme::space(theme::Space::Comfortable), PJ::theme::space(theme::Space::Snug));
  config_host_ = new ConfigPanelHost(settings_host);
  settings_layout->addWidget(config_host_);
  settings_layout->addStretch(1);
  root->addWidget(settings_host, /*stretch=*/1);

  connect(list_, &LayerListView::selectionChanged, this, &Scene2DConfigPanel::updateConfigPane);
  connect(rotation_, &DualOptionsWidget::selectionChanged, this, [this](int index) {
    if (auto* dock = qobject_cast<Scene2DDockWidget*>(dock_.data()); dock != nullptr && index >= 0) {
      dock->setViewRotation(kViewRotations.at(static_cast<size_t>(index)));
    }
  });
  connect(list_, &LayerListView::visibilityToggled, this, [this](qint64 id, bool visible) {
    if (dock_ != nullptr) {
      dock_->setLayerVisible(toTopicId(id), visible);
    }
  });
  connect(list_, &LayerListView::removeRequested, this, [this](qint64 id) {
    if (dock_ != nullptr) {
      dock_->removeTopic(toTopicId(id));
    }
  });
  connect(list_, &LayerListView::reordered, this, [this](const std::vector<qint64>& ordered_ids) {
    if (dock_ == nullptr) {
      return;
    }
    std::vector<ObjectTopicId> ordered;
    ordered.reserve(ordered_ids.size());
    for (const qint64 id : ordered_ids) {
      ordered.push_back(toTopicId(id));
    }
    dock_->reorderLayers(ordered);
  });
}

void Scene2DConfigPanel::bindDock(SceneDockWidget* dock) {
  if (dock_.data() == dock) {
    return;
  }
  disconnectDock();
  forgetDock();
  dock_ = dock;

  auto* dock_2d = qobject_cast<Scene2DDockWidget*>(dock);
  rotation_section_->setVisible(dock_2d != nullptr);
  if (dock == nullptr) {
    return;
  }

  reconcile();
  if (dock_2d != nullptr) {
    syncRotation(dock_2d->viewRotation());
    connect(dock_2d, &Scene2DDockWidget::viewRotationChanged, this, &Scene2DConfigPanel::syncRotation);
  }
  connect(dock, &SceneDockWidget::layerAdded, this, &Scene2DConfigPanel::scheduleReconcile);
  connect(dock, &SceneDockWidget::layerRemoved, this, &Scene2DConfigPanel::releaseSettingsOf);
  connect(dock, &SceneDockWidget::layerRemoved, this, &Scene2DConfigPanel::scheduleReconcile);
  connect(dock, &SceneDockWidget::layersReordered, this, &Scene2DConfigPanel::scheduleReconcile);
  connect(dock, &SceneDockWidget::layerVisibilityChanged, this, &Scene2DConfigPanel::scheduleReconcile);
  connect(dock, &SceneDockWidget::layerWarningChanged, this, &Scene2DConfigPanel::scheduleReconcile);
  connect(dock, &SceneDockWidget::layerStatusChanged, this, &Scene2DConfigPanel::scheduleReconcile);
  // ~SceneDockWidget destroys the layers without a layerRemoved each, before this runs: the shown Settings widget
  // outlives its layer until forgetDock, safe only because 2D layer config widgets connect with the layer as context.
  connect(dock, &QObject::destroyed, this, &Scene2DConfigPanel::forgetDock);
}

void Scene2DConfigPanel::disconnectDock() {
  if (dock_ != nullptr) {
    disconnect(dock_.data(), nullptr, this, nullptr);
  }
  dock_ = nullptr;
}

void Scene2DConfigPanel::forgetDock() {
  // From the dock's destroyed(), the QPointer still holds the half-destroyed dock: clearRows() below emits
  // selectionChanged, whose handler would call into it.
  dock_ = nullptr;
  config_host_->clear();
  settings_for_.reset();
  list_->clearRows();
  shown_rows_.clear();
}

std::vector<LayerRow> Scene2DConfigPanel::dockRows() const {
  std::vector<LayerRow> rows;
  if (dock_ != nullptr) {
    for (const auto& info : dock_->layers()) {
      if (const ISceneLayer* layer = dock_->layerFor(info.topic_id)) {
        rows.push_back(rowOf(*dock_, *layer));
      }
    }
  }
  return rows;
}

void Scene2DConfigPanel::scheduleReconcile() {
  if (reconcile_scheduled_) {
    return;
  }
  reconcile_scheduled_ = true;
  QTimer::singleShot(0, this, &Scene2DConfigPanel::reconcile);
}

void Scene2DConfigPanel::reconcile() {
  reconcile_scheduled_ = false;
  std::vector<LayerRow> rows = dockRows();
  if (rows != shown_rows_) {
    list_->syncRows(rows);
    shown_rows_ = std::move(rows);
  }
  updateConfigPane();
}

void Scene2DConfigPanel::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  reconcile();
}

void Scene2DConfigPanel::updateConfigPane() {
  const std::optional<qint64> selected = dock_ != nullptr ? list_->currentId() : std::nullopt;
  if (selected == settings_for_) {
    return;
  }
  config_host_->clear();
  settings_for_ = selected;
  if (!selected.has_value()) {
    return;
  }
  ISceneLayer* layer = dock_->layerFor(toTopicId(*selected));
  if (layer == nullptr) {
    settings_for_.reset();
    return;
  }
  if (QWidget* config = layer->createConfigWidget(config_host_)) {
    config_host_->setConfigWidget(config);
  }
}

void Scene2DConfigPanel::releaseSettingsOf(ObjectTopicId topic_id) {
  if (settings_for_ == static_cast<qint64>(topic_id.id)) {
    config_host_->clear();
    settings_for_.reset();
  }
}

void Scene2DConfigPanel::syncRotation(int degrees) {
  // setSelectedIndex echoes selectionChanged back into setViewRotation, which is
  // a no-op for the dock's current value.
  const auto match = std::find(kViewRotations.begin(), kViewRotations.end(), degrees);
  if (match != kViewRotations.end()) {
    rotation_->setSelectedIndex(static_cast<int>(match - kViewRotations.begin()));
  }
}

void Scene2DConfigPanel::onStylesheetChanged(QString theme) {
  theme_ = std::move(theme);
  if (list_ != nullptr) {
    list_->setTheme(theme_);
  }
}

}  // namespace PJ
