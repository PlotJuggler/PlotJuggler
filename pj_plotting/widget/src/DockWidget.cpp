// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_plotting/DockWidget.h"

#include <DockAreaWidget.h>
#include <DockManager.h>

#include <QAction>
#include <QApplication>
#include <QBoxLayout>
#include <QContextMenuEvent>
#include <QDomDocument>
#include <QDomElement>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMetaObject>
#include <QMimeData>
#include <QPushButton>
#include <QScopedValueRollback>
#include <algorithm>
#ifdef PJ_TARGET_WASM
#include <QPointer>
#include <QTimer>
#endif
#include <QUuid>
#include <QWidget>
#include <utility>

#include "WidgetClipboard.h"
#include "pj_plotting/DockToolbar.h"
#include "pj_plotting/PlotDocker.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_widgets/CurveTreeView.h"
#include "pj_widgets/FrameworkTokens.h"
#include "pj_widgets/OwnedMenu.h"
#include "pj_widgets/SvgUtil.h"
#include "pj_widgets/VisualizationPlaceholderWidget.h"
using namespace Qt::StringLiterals;

namespace PJ {
namespace {

QString newStateId() {
  return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

bool isContentWidgetOrChild(QObject* watched, QWidget* content_widget) {
  auto* widget = qobject_cast<QWidget*>(watched);
  return widget != nullptr && content_widget != nullptr &&
         (widget == content_widget || content_widget->isAncestorOf(widget));
}

void addActionCategorySeparator(QMenu& menu) {
  const QList<QAction*> actions = menu.actions();
  if (!actions.isEmpty() && !actions.constLast()->isSeparator()) {
    menu.addSeparator();
  }
}

QDomElement clipboardWidgetElement(QDomDocument& doc) {
  const QString payload = widget_clipboard::xml();
  if (payload.isEmpty() || !doc.setContent(payload)) {
    return {};
  }
  return doc.documentElement();
}

bool objectElementSeedsWidget(const QDomElement& element) {
  return !element.firstChildElement(u"layer"_s).isNull() || !element.firstChildElement(u"config_topic"_s).isNull();
}

/// The object type of a stored or advertised object topic, kNone for anything else.
sdk::BuiltinObjectType objectTypeOfItem(const CatalogItem& item) {
  if (const auto* object = asObjectTopic(item)) {
    return object->object_type;
  }
  if (const auto* advertised = asAdvertisedTopic(item)) {
    return advertised->classification;
  }
  return sdk::BuiltinObjectType::kNone;
}

}  // namespace

DockWidget::DockWidget(SessionManager* session, CatalogModel* catalog, ads::CDockManager* manager, QWidget* parent)
    : DockWidget(nullptr, session, catalog, manager, parent, false) {}

DockWidget::DockWidget(
    PlotWidget* plot, SessionManager* session, CatalogModel* catalog, ads::CDockManager* manager, QWidget* parent,
    bool create_plot_when_null)
    : ads::CDockWidget(manager, "Plot", parent != nullptr ? parent : manager),
      session_(session),
      catalog_(catalog),
      state_id_(newStateId()) {
  setFrameShape(QFrame::NoFrame);

  setFeature(ads::CDockWidget::DockWidgetFloatable, false);
  setFeature(ads::CDockWidget::DockWidgetDeleteOnClose, true);

  toolbar_ = new DockToolbar(this);
  toolbar_->label()->setText("...");
  qobject_cast<QBoxLayout*>(layout())->insertWidget(0, toolbar_);

  connect(toolbar_, &DockToolbar::titleChanged, this, &DockWidget::pushNameToPlot);
  connect(toolbar_, &DockToolbar::titleChanged, this, &DockWidget::undoableChange);
  connect(toolbar_->buttonSplitHorizontal(), &QPushButton::clicked, this, [this]() { splitHorizontal(); });
  connect(toolbar_->buttonSplitVertical(), &QPushButton::clicked, this, [this]() { splitVertical(); });

  auto fullscreen_action = [this]() {
    auto* parent_docker = qobject_cast<PlotDocker*>(dockManager());
    if (!parent_docker) {
      return;
    }
    parent_docker->toggleFullscreen(this);
  };
  connect(toolbar_->buttonFullscreen(), &QPushButton::clicked, this, fullscreen_action);

  connect(toolbar_->buttonClose(), &QPushButton::pressed, this, [this]() {
    dockAreaWidget()->closeArea();
    clearCurrentContent(true);
    emit undoableChange();
  });

  layout()->setContentsMargins(
      PJ::theme::space(theme::Space::None), PJ::theme::space(theme::Space::None), PJ::theme::space(theme::Space::None),
      PJ::theme::space(theme::Space::None));
  if (plot != nullptr || create_plot_when_null) {
    setPlotWidget(plot != nullptr ? plot : new PlotWidget(session_, catalog_, this));
  } else {
    setPlaceholderWidget();
  }
}

DockWidget::~DockWidget() {
  // A widget or a whole tab going away is layout activity for the idle easter egg.
  noteLayoutActivity();
}

void DockWidget::setDataServices(SessionManager* session, CatalogModel* catalog) {
  session_ = session;
  catalog_ = catalog;
  if (plot_widget_ != nullptr) {
    plot_widget_->setDataServices(session_, catalog_);
  }
}

void DockWidget::setObjectWidgetFactory(ObjectWidgetFactory factory) {
  object_widget_factory_ = std::move(factory);
  updatePlaceholderPasteAction();
}

PlotWidget* DockWidget::plotWidget() {
  return plot_widget_;
}

IDataWidget* DockWidget::objectWidget() {
  return object_widget_;
}

PlotWidget* DockWidget::releasePlotWidget() {
  if (plot_widget_ == nullptr) {
    return nullptr;
  }
  disconnect(plot_widget_, nullptr, this, nullptr);
  auto* plot = plot_widget_;
  takeWidget();
  content_widget_ = nullptr;
  plot_widget_ = nullptr;
  return plot;
}

void DockWidget::setPlotWidget(PlotWidget* plot) {
  if (plot_widget_ == plot) {
    return;
  }
  clearCurrentContent(true);
  plot_widget_ = plot;
  content_widget_ = plot_widget_;
  if (plot_widget_ == nullptr) {
    return;
  }
  plot_widget_->setDataServices(session_, catalog_);
  pushNameToPlot();
  setWidget(plot_widget_);
  connect(plot_widget_, &PlotWidget::splitHorizontal, this, [this]() { splitHorizontal(); });
  connect(plot_widget_, &PlotWidget::splitVertical, this, [this]() { splitVertical(); });
  connect(plot_widget_, &PlotWidget::undoableChange, this, &DockWidget::undoableChange);
  emit plotWidgetCreated(plot_widget_);
}

void DockWidget::setObjectWidget(IDataWidget* widget) {
  if (object_widget_ == widget) {
    return;
  }
  clearCurrentContent(true);
  object_widget_ = widget;
  content_widget_ = object_widget_ != nullptr ? object_widget_->widget() : nullptr;
  if (content_widget_ == nullptr) {
    return;
  }
  installObjectContextMenuFilter(content_widget_);
  // ForceNoScrollArea: object widgets manage their own viewport, and ADS' QScrollArea would add a visible frame (as the
  // drop path).
  setWidget(content_widget_, ads::CDockWidget::ForceNoScrollArea);
}

IDataWidget* DockWidget::releaseObjectWidget() {
  if (object_widget_ == nullptr) {
    return nullptr;
  }
  if (content_widget_ != nullptr) {
    removeObjectContextMenuFilter(content_widget_);
  }
  auto* obj = object_widget_;
  takeWidget();
  content_widget_ = nullptr;
  object_widget_ = nullptr;
  return obj;
}

void DockWidget::setPlaceholderWidget() {
  clearCurrentContent(true);
  placeholder_widget_ = new VisualizationPlaceholderWidget(this);
  content_widget_ = placeholder_widget_;
  setWidget(placeholder_widget_);
  setName(u"..."_s);
  connect(
      placeholder_widget_, &VisualizationPlaceholderWidget::catalogItemsDropped, this,
      &DockWidget::onCatalogItemsDropped);
  connect(
      placeholder_widget_, &VisualizationPlaceholderWidget::catalogItemsXyRequested, this,
      &DockWidget::onCatalogItemsXyRequested);
  connect(placeholder_widget_, &VisualizationPlaceholderWidget::splitHorizontalRequested, this, [this]() {
    splitHorizontal();
  });
  connect(placeholder_widget_, &VisualizationPlaceholderWidget::splitVerticalRequested, this, [this]() {
    splitVertical();
  });
  connect(
      placeholder_widget_, &VisualizationPlaceholderWidget::visualizationRequested, this,
      &DockWidget::onVisualizationRequested);
  connect(
      placeholder_widget_, &VisualizationPlaceholderWidget::pasteRequested, this,
      &DockWidget::pastePlaceholderWidgetFromClipboard);
  connect(
      placeholder_widget_, &VisualizationPlaceholderWidget::contextMenuAboutToShow, this,
      &DockWidget::updatePlaceholderPasteAction);
  updatePlaceholderPasteAction();
  placeholder_widget_->setCustomWidgetsAvailable(custom_widget_support_.available);
}

void DockWidget::setCustomWidgetSupport(CustomWidgetSupport support) {
  custom_widget_support_ = std::move(support);
  if (placeholder_widget_ != nullptr) {
    placeholder_widget_->setCustomWidgetsAvailable(custom_widget_support_.available);
  }
}

void DockWidget::onVisualizationRequested(VisualizationKind kind) {
  if (kind == VisualizationKind::kPlot) {
    // This dock owns plot widgets, so it builds the empty plot itself.
    ensurePlotWidget();
    emit undoableChange();
    focusSelf();
    return;
  }
  // Scene families: the shell owns the family -> kind mapping and dock construction; it builds the empty widget and
  // hands it back through adoptObjectWidget().
  emit objectFamilyRequested(this, kind);
}

void DockWidget::adoptObjectWidget(IDataWidget* widget) {
  if (widget == nullptr) {
    // Build failed (unknown kind, factory refusal): keep a usable placeholder.
    setPlaceholderWidget();
    return;
  }
  setObjectWidget(widget);
  // setObjectWidget cleared the gate through clearCurrentContent: arm it so the first topic dropped into this empty
  // widget seeds streaming playback.
  object_widget_awaiting_first_topic_ = true;
  setName(u"..."_s);
  emit undoableChange();
  focusSelf();
}

DockToolbar* DockWidget::toolBar() {
  return toolbar_;
}

QString DockWidget::name() const {
  return toolbar_->label()->text();
}

void DockWidget::setName(const QString& name) {
  toolbar_->label()->setText(name);
  pushNameToPlot();
}

void DockWidget::pushNameToPlot() {
  if (plot_widget_ != nullptr) {
    const QString label = name();
    // "..." is the label of a dock the user never named.
    plot_widget_->setHostName(label == "..."_L1 ? QString() : label);
  }
}

QString DockWidget::stateId() const {
  return state_id_;
}

void DockWidget::setStateId(QString id) {
  if (!id.isEmpty()) {
    state_id_ = std::move(id);
  }
}

void DockWidget::onTrackerTime(double time) {
  if (plot_widget_ != nullptr) {
    plot_widget_->setTrackerPosition(time);
  }
  if (object_widget_ != nullptr) {
    object_widget_->onTrackerTime(time);
  }
}

void DockWidget::onStylesheetChanged(QString theme) {
  if (toolbar_ != nullptr) {
    toolbar_->onStylesheetChanged(theme);
  }
  if (placeholder_widget_ != nullptr) {
    placeholder_widget_->onStylesheetChanged(theme);
  }
}

bool DockWidget::eventFilter(QObject* watched, QEvent* event) {
  if (object_widget_ != nullptr && content_widget_ != nullptr && isContentWidgetOrChild(watched, content_widget_) &&
      event != nullptr) {
    switch (event->type()) {
      case QEvent::ContextMenu: {
        if (forwarding_context_menu_) {
          break;  // pass-through: the re-sent event must reach the widget's own handler
        }
        auto* context_event = static_cast<QContextMenuEvent*>(event);
        // The first shot goes to the content widget's own contextMenuEvent (the 3D view's frame-gizmo menu); only an
        // ignored event falls back to the dock's standard menu, the fall-through contract of plain Qt parent-chain
        // propagation, which this filter would otherwise defeat.
        {
          QScopedValueRollback<bool> guard(forwarding_context_menu_, true);
          QContextMenuEvent forwarded(
              context_event->reason(), context_event->pos(), context_event->globalPos(), context_event->modifiers());
          forwarded.ignore();
          QApplication::sendEvent(watched, &forwarded);
          if (forwarded.isAccepted()) {
            event->accept();
            return true;  // the widget showed its own menu; swallow the original
          }
        }
        showObjectContextMenu(context_event->globalPos());
        event->accept();
        return true;
      }
      // Catalog drops on the live content widget: once the placeholder is gone this filter is the only thing that hears
      // the drop. Multi-topic widgets (Scene3D) use it to absorb more topics; a topic the committed widget cannot host
      // is rejected by onCatalogItemsDropped (no family-switching replacement: that happens only from the placeholder).
      case QEvent::DragEnter:
      case QEvent::DragMove: {
        auto* drag = static_cast<QDropEvent*>(event);
        if (drag->mimeData() != nullptr && drag->mimeData()->hasFormat(CurveTreeView::catalogItemsMimeType())) {
          if (object_widget_ != nullptr && catalog_ != nullptr) {
            const QStringList keys = CurveTreeView::decodeCatalogKeys(drag->mimeData());
            const bool compatible = std::any_of(keys.begin(), keys.end(), [this](const QString& key) {
              const auto item = catalog_->itemDescriptor(key);
              if (!item) {
                return false;
              }
              if (const auto* object = asObjectTopic(*item)) {
                return object_widget_->canAcceptObjectTopic(object->object_topic_id, object->object_type);
              }
              if (const auto* advertised = asAdvertisedTopic(*item);
                  advertised != nullptr && advertised->classification != sdk::BuiltinObjectType::kNone) {
                return object_widget_->canAcceptObjectTopic({}, advertised->classification);
              }
              return true;
            });
            if (!compatible) {
              drag->ignore();
              return true;
            }
          }
          drag->acceptProposedAction();
          return true;
        }
        return false;
      }
      case QEvent::Drop: {
        auto* drop = static_cast<QDropEvent*>(event);
        const QStringList keys = CurveTreeView::decodeCatalogKeys(drop->mimeData());
        if (keys.isEmpty()) {
          return false;
        }
        drop->acceptProposedAction();
        onCatalogItemsDropped(keys);
        return true;
      }
      default:
        break;
    }
  }
  return ads::CDockWidget::eventFilter(watched, event);
}

DockWidget* DockWidget::splitHorizontal() {
  return splitHorizontal(nullptr);
}

DockWidget* DockWidget::splitVertical() {
  return splitVertical(nullptr);
}

DockWidget* DockWidget::splitHorizontal(PlotWidget* plot) {
  return splitInto(ads::RightDockWidgetArea, plot);
}

DockWidget* DockWidget::splitVertical(PlotWidget* plot) {
  return splitInto(ads::BottomDockWidgetArea, plot);
}

DockWidget* DockWidget::splitInto(ads::DockWidgetArea dock_area, PlotWidget* plot) {
  auto* parent_docker = qobject_cast<PlotDocker*>(dockManager());
  if (!parent_docker) {
    return nullptr;
  }
  // The context-menu splits stay reachable on the maximized dock (the toolbar's are hidden); inserting into the folded
  // tree would defeat the fullscreen snapshot, so leave fullscreen first.
  parent_docker->exitFullscreen();
  auto* new_widget = new DockWidget(plot, session_, catalog_, parent_docker, nullptr, false);
  new_widget->setObjectWidgetFactory(object_widget_factory_);
  new_widget->setConfigurationPanelVisibilityQuery(configuration_panel_visible_);
  new_widget->setCustomWidgetSupport(custom_widget_support_);
  auto* area = parent_docker->addDockWidget(dock_area, new_widget, dockAreaWidget());
  area->setAllowedAreas(ads::OuterDockAreas);

  connect(new_widget, &DockWidget::undoableChange, parent_docker, &PlotDocker::undoableChange);
  connect(
      new_widget, &DockWidget::settingsPanelToggleRequested, parent_docker, &PlotDocker::settingsPanelToggleRequested);
  connect(new_widget, &DockWidget::plotWidgetCreated, parent_docker, &PlotDocker::plotWidgetAdded);
  connect(new_widget, &DockWidget::objectFamilyRequested, parent_docker, &PlotDocker::objectFamilyRequested);
  connect(new_widget, &DockWidget::firstObjectTopicAdded, parent_docker, [parent_docker, new_widget] {
    emit parent_docker->firstObjectTopicAdded(new_widget);
  });
  connect(new_widget, &DockWidget::placeholderTopicDropped, parent_docker, &PlotDocker::placeholderTopicDropped);
  connect(new_widget, &DockWidget::topicRefused, parent_docker, &PlotDocker::topicRefused);
  emit undoableChange();
  emit parent_docker->dockAdded(new_widget);
  if (new_widget->plotWidget() != nullptr) {
    emit parent_docker->plotWidgetAdded(new_widget->plotWidget());
  }
  return new_widget;
}

PlotWidget* DockWidget::ensurePlotWidget() {
  if (plot_widget_ == nullptr) {
    setPlotWidget(new PlotWidget(session_, catalog_, this));
    setName(u"..."_s);
  }
  return plot_widget_;
}

void DockWidget::onCatalogItemsDropped(const QStringList& dropped_keys) {
  if (catalog_ == nullptr) {
    return;
  }

  // Before anything else: the first key picks the branch below, and an object row sorts ahead of scalars.
  // A Custom-Widget-only type is kept only for a mounted widget, which may be a Custom Widget that reads it.
  const auto& shows_only = custom_widget_support_.shows_only;
  QStringList keys;
  QStringList left_out;
  QStringList custom_only;
  for (const QString& key : dropped_keys) {
    const auto item = catalog_->itemDescriptor(key);
    const sdk::BuiltinObjectType type = item.has_value() ? objectTypeOfItem(*item) : sdk::BuiltinObjectType::kNone;
    if (isPanelOnlyObjectType(type)) {
      left_out.append(item->topic_name);
    } else if (object_widget_ == nullptr && shows_only && shows_only(type)) {
      custom_only.append(item->topic_name);
    } else {
      keys.append(key);
    }
  }
  if (left_out.size() == 1) {
    emit topicRefused(tr("\"%1\" cannot be displayed on its own, but a plugin panel can read it.")
                          .arg(left_out.front().toHtmlEscaped()));
  } else if (!left_out.isEmpty()) {
    emit topicRefused(
        tr("%1 topics cannot be displayed on their own, but a plugin panel can read them.").arg(left_out.size()));
  }
  if (custom_only.size() == 1) {
    emit topicRefused(tr("This topic is shown by a Custom Widget. Create one in this panel first."));
  } else if (!custom_only.isEmpty()) {
    emit topicRefused(
        tr("%1 topics are shown by a Custom Widget. Create one in this panel first.").arg(custom_only.size()));
  }
  if (keys.empty()) {
    return;
  }

  const auto first_item = catalog_->itemDescriptor(keys.front());
  if (!first_item.has_value()) {
    return;
  }

  if (const auto* advertised = asAdvertisedTopic(*first_item); advertised != nullptr) {
    // Multi-select drop: the first placeholder decides the branch (scalar or object); every other advertised key of the
    // same shape rides along, so a two-cloud drop pends both. Keys of the other shape are dropped silently, as
    // non-plottables in a mixed real-topic drop.
    const auto for_each_advertised = [&](sdk::BuiltinObjectType wanted, auto&& emit_drop) {
      for (const QString& key : keys) {
        const auto item = catalog_->itemDescriptor(key);
        if (!item.has_value()) {
          continue;
        }
        const auto* adv = asAdvertisedTopic(*item);
        if (adv == nullptr) {
          continue;
        }
        const bool is_scalar_shaped = adv->classification == sdk::BuiltinObjectType::kNone;
        if (is_scalar_shaped == (wanted == sdk::BuiltinObjectType::kNone)) {
          emit_drop(*item, adv->classification);
        }
      }
    };

    if (advertised->classification == sdk::BuiltinObjectType::kNone) {
      // Scalar-shaped placeholder: materialize the plot lazily (as the real scalar branch below) so the pending bind
      // has somewhere to land, but let the shell register demand instead of fabricating a curve.
      if (object_widget_ != nullptr) {
        return;  // an object dock hosts no scalar curves
      }
      PlotWidget* plot = ensurePlotWidget();
      if (plot == nullptr) {
        return;
      }
      for_each_advertised(sdk::BuiltinObjectType::kNone, [&](const auto& item, sdk::BuiltinObjectType type) {
        emit placeholderTopicDropped(this, item.dataset_id, item.topic_name, type);
      });
      focusSelf();
      return;
    }
    // Object-shaped placeholder: a committed plot dock hosts no object topics; reject rather than replace the plot
    // (and its curves) with an object view.
    if (plot_widget_ != nullptr) {
      return;
    }
    if (object_widget_ == nullptr) {
      // Empty tile: materialize a dock of the family the shell resolves from the classification. The seed carries a
      // null storage id (the topic has no data, so no ObjectTopicId, until the demand registered below starts the
      // subscription); the pending drop then completes against the real id
      // (TopicDemandController::handleSceneDockPlaceholderDrop).
      if (!object_widget_factory_) {
        return;
      }
      const ObjectDropSeed seed{ObjectTopicId{}, advertised->classification, first_item->topic_name};
      IDataWidget* widget = object_widget_factory_(QString(), &seed, this);
      if (widget == nullptr) {
        return;  // no dock family hosts this classification: keep the placeholder
      }
      setObjectWidget(widget);
      // Arm the gate so the first real topic (a later drop into this widget) seeds streaming playback, as the
      // click-create path.
      object_widget_awaiting_first_topic_ = true;
      setName(u"..."_s);
      emit undoableChange();
      focusSelf();
    }
    for_each_advertised(advertised->classification, [&](const auto& item, sdk::BuiltinObjectType type) {
      emit placeholderTopicDropped(this, item.dataset_id, item.topic_name, type);
    });
    return;
  }

  if (isScalarField(*first_item)) {
    // A committed object dock hosts no plot curves, but a widget that consumes scalar series itself (the
    // state-transitions strip) may absorb the keys in place; if refused, reject the drop rather than replace the view.
    if (object_widget_ != nullptr) {
      if (object_widget_->tryAcceptSeriesKeys(keys)) {
        emit undoableChange();
        focusSelf();
      }
      return;
    }
    // Materialize the plot lazily, only once a dropped key is a plottable curve. String fields are catalog scalars
    // (isScalarField) with no curveDescriptor, so a drop of only string fields must not turn a placeholder into a
    // blank, curveless plot.
    PlotWidget* plot = nullptr;
    const bool was_empty = plotWidget() == nullptr || plotWidget()->isEmpty();
    bool changed = false;
    for (const QString& key : keys) {
      if (!catalog_->curveDescriptor(key).has_value()) {
        continue;
      }
      if (plot == nullptr) {
        plot = ensurePlotWidget();
      }
      changed = plot->addCurve(key) != nullptr || changed;
    }
    if (plot == nullptr) {
      // Nothing plottable, but a discrete-only drop on an empty tile materializes the state-transitions strip.
      // (Plottable wins the tie: an integer or bool key creates a plot above; only strings are discrete and not
      // plottable.)
      maybeCreateStateTransitionsFromDrop(keys);
      return;
    }
    if (changed) {
      plot->zoomOut(false);
      emit plot->curvesDropped(was_empty);
      emit undoableChange();
    }
    focusSelf();
    return;
  }

  const auto* object_payload = asObjectTopic(*first_item);
  if (object_payload == nullptr || !object_widget_factory_) {
    return;
  }

  // The title string the factory expects for a catalog item: just the topic with a single dataset loaded (the dataset
  // name is noise), "dataset/topic" with several.
  const bool single_dataset = (catalog_ != nullptr) && catalog_->datasets().size() <= 1;
  const auto title_for = [single_dataset](const auto& descriptor) {
    return (single_dataset || descriptor.dataset_name.isEmpty())
               ? descriptor.topic_name
               : u"%1/%2"_s.arg(descriptor.dataset_name, descriptor.topic_name);
  };
  // Offers each key to the widget through IDataWidget::tryAcceptObjectTopic; returns the count accepted.
  const auto offer_keys_to = [&](IDataWidget* target, int start_index) {
    int accepted = 0;
    for (int i = start_index; i < keys.size(); ++i) {
      const auto desc = catalog_->itemDescriptor(keys[i]);
      if (!desc.has_value()) {
        continue;
      }
      const auto* payload = asObjectTopic(*desc);
      if (payload == nullptr) {
        continue;
      }
      if (target->tryAcceptObjectTopic(payload->object_topic_id, payload->object_type, title_for(*desc))) {
        ++accepted;
      }
    }
    return accepted;
  };

  // If a widget is already mounted, try to add the dropped topics into it (Scene3DDockWidget consumes pointcloud and
  // TF this way); on success the widget is kept and only its topic list grows.
  if (object_widget_ != nullptr) {
    const bool objects_taken = offer_keys_to(object_widget_, /*start_index=*/0) > 0;
    // The scalar fields of the same drop go to the widget too (a Custom Widget with number inputs takes them), as a
    // drop led by a scalar offers them all.
    QStringList scalar_keys;
    for (const QString& key : keys) {
      if (const auto item = catalog_->itemDescriptor(key); item.has_value() && isScalarField(*item)) {
        scalar_keys.append(key);
      }
    }
    const bool scalars_taken = !scalar_keys.empty() && object_widget_->tryAcceptSeriesKeys(scalar_keys);
    if (objects_taken || scalars_taken) {
      if (objects_taken && object_widget_awaiting_first_topic_) {
        // First topic into an empty click-created dock: seed streaming playback (the placeholder-to-drop path does it
        // at creation); fires once per dock. The dock keeps its "..." name: a drop does not rename it, the user does
        // through the title.
        object_widget_awaiting_first_topic_ = false;
        emit firstObjectTopicAdded();
      }
      emit undoableChange();
      focusSelf();
      return;
    }
    // A committed object dock refused the dropped topic(s), a different family (an image on a 3D view, a pointcloud on
    // a 2D view): reject rather than silently replace the dock; the user switches families through Clear or the
    // placeholder icons, not by drop.
    return;
  }

  // A committed plot dock hosts no object topics: reject rather than replace the plot (and its curves) with an object
  // view.
  if (plot_widget_ != nullptr) {
    return;
  }

  // Placeholder state only: the factory classifies the object type and builds the matching dock; a null return ("can't
  // render this") reverts to the placeholder, an explicit "not supported" affordance.
  const QString title = title_for(*first_item);
  clearCurrentContent(true);
  // Drop path: empty kind and a seed for the first topic; the factory classifies the type, constructs the dock and
  // populates the seed.
  const ObjectDropSeed seed{object_payload->object_topic_id, object_payload->object_type, title};
  object_widget_ = object_widget_factory_(QString(), &seed, this);
  content_widget_ = object_widget_ != nullptr ? object_widget_->widget() : nullptr;
  if (content_widget_ == nullptr) {
    setPlaceholderWidget();
    // The first topic got no view (the factory said why: no dock family shows its type, or this topic cannot be
    // shown). The rest of the drop still lands: a log row selected with scalar fields must not lose them. Only that
    // topic is left out, since another topic of its type may well be shown.
    if (keys.size() > 1) {
      onCatalogItemsDropped(keys.mid(1));
    }
    return;
  }
  installObjectContextMenuFilter(content_widget_);
  // ForceNoScrollArea: object widgets (Scene3DDockWidget, Scene2DDockWidget, ...) manage their own viewport, and ADS'
  // QScrollArea would add a visible frame; the widget handles its own sizing and scrolling.
  setWidget(content_widget_, ads::CDockWidget::ForceNoScrollArea);
  // The dock keeps its default "..." name: a drop does not rename it. Multi-select drop: hand the remaining keys to the
  // new widget so it can absorb the rest (Scene3D and other multi-topic viewers do; single-topic widgets refuse and the
  // keys are dropped silently, the first topic being shown).
  if (object_widget_ != nullptr && keys.size() > 1) {
    offer_keys_to(object_widget_, /*start_index=*/1);
  }
  emit undoableChange();
  focusSelf();
}

void DockWidget::maybeCreateStateTransitionsFromDrop(const QStringList& keys) {
  // Only from an empty tile, and only when the drop carries a discrete series; the factory owns construction and wiring
  // (the shell's one construct site), seeded through the tryAcceptSeriesKeys hook a mounted strip uses.
  if (plot_widget_ != nullptr || object_widget_ != nullptr || !object_widget_factory_ || catalog_ == nullptr) {
    return;
  }
  const bool any_discrete =
      std::ranges::any_of(keys, [this](const QString& key) { return catalog_->isDiscreteKey(key); });
  if (!any_discrete) {
    return;
  }
  IDataWidget* widget = object_widget_factory_(u"state_transitions"_s, nullptr, this);
  if (widget == nullptr || widget->widget() == nullptr) {
    return;  // family not hostable — keep the placeholder affordance
  }
  setObjectWidget(widget);
  setName(u"..."_s);
  widget->tryAcceptSeriesKeys(keys);
  emit undoableChange();
  focusSelf();
}

void DockWidget::onCatalogItemsXyRequested(const QStringList& keys) {
  // A right-drag of two curves onto an empty placeholder: build a plot and an XY (scatter) curve from the pair, the
  // gesture the live plot canvas handles, routed through the placeholder.
  if (catalog_ == nullptr || keys.size() != 2 || object_widget_ != nullptr) {
    return;
  }
  if (!catalog_->curveDescriptor(keys.front()).has_value() || !catalog_->curveDescriptor(keys.back()).has_value()) {
    return;
  }
#ifdef PJ_TARGET_WASM
  const bool created_plot = plot_widget_ == nullptr;
#endif
  PlotWidget* plot = ensurePlotWidget();
  if (plot == nullptr) {
    return;
  }
  plot->setModeXY(true);
#ifdef PJ_TARGET_WASM
  const QPointer<DockWidget> guard(this);
  const QPointer<PlotWidget> pending_plot(plot);
  plot->createCurveXYInteractiveAsync(
      keys.front(), keys.back(), [guard, pending_plot, created_plot](PlotWidget::CurveInfo* created) {
        if (guard.isNull() || pending_plot.isNull() || guard->plot_widget_ != pending_plot.data()) {
          return;
        }
        if (created != nullptr) {
          pending_plot->zoomOut(true);
          emit guard->undoableChange();
          guard->focusSelf();
          return;
        }
        // Do not schedule the just-cancelled plot for deletion while its dialog's finished handler is still on that
        // plot's stack.
        QTimer::singleShot(0, guard, [guard, pending_plot, created_plot]() {
          if (created_plot && !guard.isNull() && !pending_plot.isNull() && guard->plot_widget_ == pending_plot.data() &&
              pending_plot->curveList().empty()) {
            guard->setPlaceholderWidget();
          }
        });
      });
#else
  if (plot->createCurveXYInteractive(keys.front(), keys.back()) != nullptr) {
    plot->zoomOut(true);
    emit undoableChange();
    focusSelf();
  } else {
    // Cancelled in the dialog: drop the just-created empty plot back to a placeholder.
    setPlaceholderWidget();
  }
#endif
}

void DockWidget::clearToPlaceholder() {
  setPlaceholderWidget();
  emit undoableChange();
}

void DockWidget::focusSelf() {
  if (auto* docker = qobject_cast<PlotDocker*>(dockManager()); docker != nullptr) {
    docker->focusDock(this);
  }
}

QString DockWidget::objectWidgetClipboardTag() const {
  if (object_widget_ == nullptr) {
    return {};
  }
  QDomDocument doc(u"plotjuggler_widget"_s);
  const QDomElement element = object_widget_->xmlSaveState(doc);
  return element.isNull() ? QString() : element.tagName();
}

void DockWidget::copyObjectWidgetToClipboard() {
  if (object_widget_ == nullptr) {
    return;
  }
  QDomDocument doc(u"plotjuggler_widget"_s);
  QDomElement element = object_widget_->xmlSaveState(doc);
  if (element.isNull()) {
    return;
  }
  doc.appendChild(element);
  widget_clipboard::setXml(doc.toString(2));
}

void DockWidget::pasteObjectWidgetFromClipboard() {
  if (object_widget_ == nullptr) {
    return;
  }
  QDomDocument doc;
  if (!widget_clipboard::parse(doc, objectWidgetClipboardTag())) {
    return;
  }
  if (applyState(doc.documentElement())) {
    emit undoableChange();
    focusSelf();
  }
}

bool DockWidget::applyState(const QDomElement& element) {
  const bool seeds_empty_click_created_widget =
      object_widget_ != nullptr && object_widget_awaiting_first_topic_ && objectElementSeedsWidget(element);
  if (!xmlLoadState(element)) {
    return false;
  }
  finishRestore();
  if (seeds_empty_click_created_widget) {
    object_widget_awaiting_first_topic_ = false;
    emit firstObjectTopicAdded();
  }
  return true;
}

QDomElement DockWidget::xmlSaveState(QDomDocument& doc) const {
  if (plot_widget_ != nullptr) {
    return plot_widget_->xmlSaveState(doc);
  }
  return object_widget_ != nullptr ? object_widget_->xmlSaveState(doc) : QDomElement();
}

bool DockWidget::xmlValidateState(const QDomElement& element) const {
  if (plot_widget_ != nullptr) {
    return plot_widget_->xmlValidateState(element);
  }
  return object_widget_ != nullptr && object_widget_->xmlValidateState(element);
}

bool DockWidget::xmlLoadState(const QDomElement& element) {
  if (plot_widget_ != nullptr) {
    return plot_widget_->xmlLoadState(element);
  }
  return object_widget_ != nullptr && object_widget_->xmlLoadState(element);
}

void DockWidget::finishRestore() {
  if (object_widget_ != nullptr) {
    object_widget_->finishRestore();
  }
}

QStringList DockWidget::unresolvedRestores() const {
  return object_widget_ != nullptr ? object_widget_->unresolvedRestores() : QStringList();
}

void DockWidget::discardAllDataReferences() {
  if (plot_widget_ != nullptr) {
    plot_widget_->discardAllDataReferences();
  }
  if (object_widget_ != nullptr) {
    object_widget_->discardAllDataReferences();
  }
}

QString DockWidget::takeRefusalReason() {
  return object_widget_ != nullptr ? object_widget_->takeRefusalReason() : QString();
}

bool DockWidget::canPasteObjectWidgetFromClipboard() const {
  QDomDocument doc;
  return widget_clipboard::parse(doc, objectWidgetClipboardTag());
}

void DockWidget::pastePlaceholderWidgetFromClipboard() {
  if (placeholder_widget_ == nullptr) {
    return;
  }
  QDomDocument doc;
  const QDomElement element = clipboardWidgetElement(doc);
  if (element.isNull()) {
    return;
  }

  if (element.tagName() == "plot"_L1) {
    PlotWidget* plot = ensurePlotWidget();
    if (plot == nullptr) {
      return;
    }
    QMetaObject::invokeMethod(plot, "pasteWidgetFromClipboard", Qt::DirectConnection);
    focusSelf();
    return;
  }

  if (!object_widget_factory_) {
    return;
  }
  IDataWidget* widget = object_widget_factory_(element.tagName(), nullptr, this);
  if (widget == nullptr) {
    return;
  }
  setObjectWidget(widget);
  setName(u"..."_s);
  const bool seeded = objectElementSeedsWidget(element);
  if (!object_widget_->xmlLoadState(element)) {
    setPlaceholderWidget();
    return;
  }
  object_widget_->finishRestore();
  object_widget_awaiting_first_topic_ = !seeded;
  if (seeded) {
    emit firstObjectTopicAdded();
  }
  emit undoableChange();
  focusSelf();
}

void DockWidget::updatePlaceholderPasteAction() {
  if (placeholder_widget_ != nullptr) {
    placeholder_widget_->setPasteActionEnabled(canPastePlaceholderWidgetFromClipboard());
  }
}

bool DockWidget::canPastePlaceholderWidgetFromClipboard() const {
  QDomDocument doc;
  const QDomElement element = clipboardWidgetElement(doc);
  if (element.isNull()) {
    return false;
  }
  if (element.tagName() == "plot"_L1) {
    return true;
  }
  return widget_clipboard::hasWidgetXml() && object_widget_factory_;
}

void DockWidget::clearCurrentContent(bool delete_content) {
  if (plot_widget_ != nullptr) {
    disconnect(plot_widget_, nullptr, this, nullptr);
  }
  if (placeholder_widget_ != nullptr) {
    disconnect(placeholder_widget_, nullptr, this, nullptr);
  }
  if (content_widget_ != nullptr) {
    removeObjectContextMenuFilter(content_widget_);
    takeWidget();
    if (delete_content) {
      if (object_widget_ != nullptr) {
        object_widget_->aboutToBeDiscarded();
      }
      content_widget_->deleteLater();
    }
  }
  content_widget_ = nullptr;
  placeholder_widget_ = nullptr;
  plot_widget_ = nullptr;
  object_widget_ = nullptr;
  object_widget_awaiting_first_topic_ = false;
}

void DockWidget::installObjectContextMenuFilter(QWidget* root) {
  if (root == nullptr) {
    return;
  }
  root->installEventFilter(this);
  // Enable drop-target status on the root content widget so later catalog drags surface DragEnter and Drop here
  // (eventFilter routes them to onCatalogItemsDropped). Children typically refuse drops and Qt walks up the parent
  // chain to this accepting root, so only the root needs it.
  root->setAcceptDrops(true);
  const auto children = root->findChildren<QWidget*>();
  for (auto* child : children) {
    child->installEventFilter(this);
  }
}

void DockWidget::removeObjectContextMenuFilter(QWidget* root) {
  if (root == nullptr) {
    return;
  }
  root->removeEventFilter(this);
  const auto children = root->findChildren<QWidget*>();
  for (auto* child : children) {
    child->removeEventFilter(this);
  }
}

void DockWidget::setConfigurationPanelVisibilityQuery(std::function<bool()> query) {
  configuration_panel_visible_ = std::move(query);
}

void DockWidget::showObjectContextMenu(const QPoint& global_pos) {
  const QString theme = currentTheme();
  auto* menu = new QMenu(this);
  menu->setObjectName(u"PJMenu"_s);
  menu->setProperty("categorySeparators", true);
  const bool settings_open = configuration_panel_visible_ && configuration_panel_visible_();
  menu->addAction(settings_open ? tr("Close Settings") : tr("Open Settings"), this, [this]() {
    focusSelf();
    emit settingsPanelToggleRequested(this);
  });
  addActionCategorySeparator(*menu);
  QAction* copy_action = menu->addAction(
      QIcon(loadSvg(":/resources/svg/copy.svg", theme)), tr("Copy"), this, [this]() { copyObjectWidgetToClipboard(); });
  copy_action->setEnabled(!objectWidgetClipboardTag().isEmpty());
  QAction* paste_action = menu->addAction(
      QIcon(loadSvg(":/resources/svg/paste.svg", theme)), tr("Paste"), this,
      [this]() { pasteObjectWidgetFromClipboard(); });
  paste_action->setEnabled(canPasteObjectWidgetFromClipboard());
  addActionCategorySeparator(*menu);

  menu->addAction(QIcon(loadSvg(":/resources/svg/add_column.svg", theme)), tr("Split Horizontally"), this, [this]() {
    splitHorizontal();
  });
  menu->addAction(QIcon(loadSvg(":/resources/svg/add_row.svg", theme)), tr("Split Vertically"), this, [this]() {
    splitVertical();
  });
  addActionCategorySeparator(*menu);
  menu->addAction(
      QIcon(loadSvg(":/resources/svg/clear.svg", theme)), tr("Clear"), this, [this]() { clearToPlaceholder(); });
  showOwnedMenu(menu, global_pos);
}

}  // namespace PJ
