// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <pj_plotting/PlotWidget.h>
#include <pj_runtime/AppSession.h>
#include <pj_runtime/CatalogModel.h>
#include <pj_widgets/DateRangePicker.h>
#include <pj_widgets/FileDialog.h>
#include <pj_widgets/HeaderDividerHighlight.h>
#include <pj_widgets/HeaderResizePolicy.h>
#include <pj_widgets/MarkerTimeline.h>
#include <pj_widgets/OwnedMenu.h>
#include <pj_widgets/RangeSlider.h>
#include <pj_widgets/SvgUtil.h>
#include <pj_widgets/ToggleSwitch.h>
#include <qwt_plot_curve.h>
#include <qwt_point_data.h>

#include <QAbstractItemView>
#include <QApplication>
#include <QBoxLayout>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDateTime>
#include <QDateTimeEdit>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHelpEvent>
#include <QItemSelection>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QList>
#include <QListWidget>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPair>
#include <QPersistentModelIndex>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTimeZone>
#include <QTimer>
#include <QToolTip>
#include <QVBoxLayout>
#include <QVariant>
#include <QWidgetAction>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <pj_base/types.hpp>
#include <pj_plugins/host/widget_event_builder.hpp>
#include <pj_plugins/host_qt/chart_preview_widget.hpp>
#include <pj_plugins/host_qt/widget_adapters.hpp>
#include <pj_plugins/host_qt/widget_binding.hpp>
#include <set>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include "chart_placeholder_overlay.hpp"
#include "locked_row_delegate.hpp"
#include "lua_syntax_highlighter.hpp"
#include "pj_widgets/FrameworkTokens.h"
#include "pj_widgets/TailFollowOverlay.h"
#include "python_syntax_highlighter.hpp"
using namespace Qt::StringLiterals;

namespace PJ {

// Widgets the host moved out of the panel tree into its own chrome (kHoistedWidgetsProperty). Every by-name lookup on a
// panel root also searches them, so a hoisted widget keeps its data and rules as if it still sat under the root.
template <class TPtr>
TPtr findNamedIn(QWidget* root, const QString& name) {
  if (TPtr found = root->findChild<TPtr>(name); found != nullptr) {
    return found;
  }
  for (const QVariant& entry : root->property(kHoistedWidgetsProperty).toList()) {
    auto* hoisted = qobject_cast<QWidget*>(entry.value<QObject*>());
    if (hoisted == nullptr) {
      continue;
    }
    if (hoisted->objectName() == name) {
      if (TPtr typed = qobject_cast<TPtr>(hoisted); typed != nullptr) {
        return typed;
      }
    }
    if (TPtr found = hoisted->findChild<TPtr>(name); found != nullptr) {
      return found;
    }
  }
  return nullptr;
}

template <class TPtr>
QList<TPtr> findAllIn(QWidget* root) {
  QList<TPtr> all = root->findChildren<TPtr>();
  for (const QVariant& entry : root->property(kHoistedWidgetsProperty).toList()) {
    auto* hoisted = qobject_cast<QWidget*>(entry.value<QObject*>());
    if (hoisted == nullptr) {
      continue;
    }
    if (TPtr typed = qobject_cast<TPtr>(hoisted); typed != nullptr) {
      all.push_back(typed);
    }
    all.append(hoisted->findChildren<TPtr>());
  }
  return all;
}

QString resolveNamedIconPath(std::string_view icon_name) {
  if (icon_name == "link") {
    return u":/resources/svg/link.svg"_s;
  }
  if (icon_name == "contract") {
    return u":/resources/svg/contract.svg"_s;
  }
  if (icon_name == "file") {
    // The same glyph the app's file data-source tab uses.
    return QStringLiteral(":/resources/svg/draft.svg");
  }
  if (icon_name == "plug_connect") {
    return u":/resources/svg/plug_connect.svg"_s;
  }
  if (icon_name == "refresh") {
    return u":/resources/svg/refresh.svg"_s;
  }
  if (icon_name == "trash") {
    return QStringLiteral(":/resources/svg/trash.svg");
  }
  if (icon_name == "search") {
    return u":/resources/svg/search_light.svg"_s;
  }
  if (icon_name == "menu") {
    // Hamburger: a panel's own drawer/side-list toggle.
    return u":/resources/svg/menu.svg"_s;
  }
  if (icon_name == "add") {
    return u":/resources/svg/add.svg"_s;
  }
  return {};
}

FilePickerStart filePickerStart(const WidgetDataView& view, std::string_view name) {
  std::string error;
  const auto options = view.filePickerOptions(name, &error);
  if (!options) {
    if (!error.empty()) {
      qWarning("WidgetBinding: ignoring the file picker options of '%s': %s", std::string(name).c_str(), error.c_str());
    }
    return {};
  }
  return {QString::fromStdString(options->initial_directory), QString::fromStdString(options->suggested_name)};
}

namespace {

// Human-readable nanosecond duration: "42s", "12m 30s", "3h 45m", "2d 5h 30m".
std::string formatDuration(std::int64_t duration_ns) {
  const std::int64_t total_secs = duration_ns / 1'000'000'000LL;
  if (total_secs < 60) {
    return std::to_string(total_secs) + "s";
  }
  const std::int64_t days = total_secs / 86400;
  const std::int64_t hours = (total_secs % 86400) / 3600;
  const std::int64_t minutes = (total_secs % 3600) / 60;
  const std::int64_t secs = total_secs % 60;
  if (days > 0) {
    return std::to_string(days) + "d " + std::to_string(hours) + "h " + std::to_string(minutes) + "m";
  }
  if (hours > 0) {
    return std::to_string(hours) + "h " + std::to_string(minutes) + "m";
  }
  return std::to_string(minutes) + "m " + std::to_string(secs) + "s";
}

// Maps a slider position in [slider_min, slider_max] onto absolute nanoseconds within [min_ns, max_ns].
std::int64_t sliderToNs(int pos, int slider_min, int slider_max, std::int64_t min_ns, std::int64_t max_ns) {
  if (slider_max <= slider_min) {
    return min_ns;
  }
  const double fraction = (static_cast<double>(pos) - slider_min) / (static_cast<double>(slider_max) - slider_min);
  return min_ns + static_cast<std::int64_t>(fraction * static_cast<double>(max_ns - min_ns));
}

}  // namespace

// Item-data role tagging a QTableWidgetItem / QListWidgetItem with the plugin row or list index it was written for. Qt
// relocates item pointers, not their data, when it re-sorts, so the row translation below recovers the originating
// index from the tag: no text matching, and no ambiguity between rows with identical text.
constexpr int kPluginRowRole = Qt::UserRole + 1;

namespace {

// True for the variant's float/double alternatives.
bool isFloatingValue(const NumericValue& v) {
  return std::holds_alternative<float>(v) || std::holds_alternative<double>(v);
}

bool isNanValue(const NumericValue& v) {
  if (const auto* f = std::get_if<float>(&v)) {
    return std::isnan(*f);
  }
  if (const auto* d = std::get_if<double>(&v)) {
    return std::isnan(*d);
  }
  return false;
}

// The column that absorbs leftover width: by convention column 0 carries the topic, channel or curve name.
constexpr int kNameColumn = 0;
// Starting width of the short data columns (type, encoding, count); draggable from there.
constexpr int kDataColumnWidth = 96;
// A radio-button column only ever holds the indicator, so it is pinned narrow.
constexpr int kRadioColumnWidth = 36;

// Orders two values of the same comparison class (both integral or both floating); columnValuesComparable() guarantees
// a column never mixes the two. Integers compare exactly across signedness: coercing to double would tie distinct
// values above 2^53, where int64 nanosecond timestamps live.
bool numericLess(const NumericValue& a, const NumericValue& b) {
  return std::visit(
      [](auto lhs, auto rhs) -> bool {
        if constexpr (std::is_floating_point_v<decltype(lhs)> || std::is_floating_point_v<decltype(rhs)>) {
          return static_cast<double>(lhs) < static_cast<double>(rhs);
        } else {
          return std::cmp_less(lhs, rhs);
        }
      },
      a, b);
}

}  // namespace

// A table cell carrying the plugin's numeric value beside its display text, so a column orders by value ("720" must not
// land before "65").
//
// The order must be a strict weak ordering: QTableModel::sort feeds it to std::stable_sort, where an inconsistent
// comparator is undefined behaviour (a crash), not a wrong order. It is therefore derived from a per-item rank, a
// property of one item and never of a pair, so no comparison cycle can form:
//
//   0. a real number: ordered by value
//   1. NaN: compares false against every number in both directions, so it gets its own rank at one end
//   2. no value: ordered by text, after every valued cell
//
// Deciding rank 2 per pair would cycle: with values 5 and 100 and a key-less cell showing "20", text says 100 < "20" <
// 5 while numbers say 5 < 100. Grouping them at one end also keeps a column's placeholder cells (such as "N/A",
// sent without a key) together.
class TypedTableItem : public QTableWidgetItem {
 public:
  // Reported by type(); lets applyTableRows spot a plain cell without a dynamic_cast.
  static constexpr int kType = QTableWidgetItem::UserType + 1;

  explicit TypedTableItem(const QString& text) : QTableWidgetItem(text, kType) {}

  [[nodiscard]] const std::optional<NumericValue>& sortValue() const {
    return value_;
  }
  void setSortValue(std::optional<NumericValue> value) {
    value_ = std::move(value);
  }

  [[nodiscard]] QTableWidgetItem* clone() const override {
    auto* copy = new TypedTableItem(QString{});
    // QTableWidgetItem's copy constructor resets the item type; operator= copies every role and the flags.
    *static_cast<QTableWidgetItem*>(copy) = *this;
    copy->value_ = value_;
    return copy;
  }

  bool operator<(const QTableWidgetItem& other) const override {
    // Qt picks the comparator from the left operand's dynamic type, so a column mixing plain and typed cells would
    // answer `plain < typed` by text and `typed < plain` by rank: asymmetric, hence undefined behaviour. applyTableRows
    // keeps every column it writes homogeneous; comparing text here is the matching answer if another path leaves a
    // plain cell beside a typed one.
    if (other.type() != kType) {
      return QTableWidgetItem::operator<(other);
    }
    const auto& rhs = static_cast<const TypedTableItem&>(other).value_;
    const int lhs_rank = rank(value_);
    const int rhs_rank = rank(rhs);
    if (lhs_rank != rhs_rank) {
      return lhs_rank < rhs_rank;
    }
    switch (lhs_rank) {
      case kRankNumber:
        return numericLess(*value_, *rhs);
      case kRankNan:
        return false;  // every NaN is equivalent to every other
      default:
        return QTableWidgetItem::operator<(other);
    }
  }

 private:
  static constexpr int kRankNumber = 0;
  static constexpr int kRankNan = 1;
  static constexpr int kRankText = 2;

  static int rank(const std::optional<NumericValue>& v) {
    if (!v.has_value()) {
      return kRankText;
    }
    return isNanValue(*v) ? kRankNan : kRankNumber;
  }

  std::optional<NumericValue> value_;
};

namespace {

// Whether a column's values can all be ordered against each other exactly.
//
// A column that mixes integers and floats is rejected wholesale and orders by text: no exact order exists across uint64
// and double (uint64 exceeds int64, and uint64 to double loses precision above 2^53), and ordering only some pairs
// numerically breaks the strict weak ordering std::stable_sort needs. JSON keeps integers and floats distinct, so no
// real column trips this. Mixed-sign integers (int64 and uint64 off the wire) are not mixed here: numericLess compares
// them exactly.
bool columnValuesComparable(const std::vector<std::optional<NumericValue>>& values) {
  std::optional<bool> floating;
  for (const auto& v : values) {
    if (!v.has_value()) {
      continue;
    }
    const bool is_float = isFloatingValue(*v);
    if (!floating.has_value()) {
      floating = is_float;
    } else if (*floating != is_float) {
      return false;
    }
  }
  return true;
}

}  // namespace

// Suspends QTableWidget sorting lazily for a batch of row and cell writes. Rows are written by model-row index, and
// with sorting enabled every setItem / setText re-sorts the model, which remaps the indices mid-loop (blank cells,
// scrambled pairs, duplicated rows). Call beforeWrite() ahead of every mutating call: sorting is suspended on the first
// and restored once on destruction, so Qt sorts once, and a batch that writes nothing never toggles sorting.
class ScopedSortSuspender {
 public:
  explicit ScopedSortSuspender(QTableWidget* tw) : tw_(tw), was_sorting_(tw->isSortingEnabled()) {}
  ~ScopedSortSuspender() {
    if (suspended_) {
      tw_->setSortingEnabled(true);
    }
  }
  ScopedSortSuspender(const ScopedSortSuspender&) = delete;
  ScopedSortSuspender& operator=(const ScopedSortSuspender&) = delete;

  void beforeWrite() {
    if (was_sorting_ && !suspended_) {
      tw_->setSortingEnabled(false);
      suspended_ = true;
    }
  }

 private:
  QTableWidget* tw_;
  bool was_sorting_;
  bool suspended_ = false;
};

static std::optional<std::string> tableRowKeyText(const QTableWidget* tw, int row);

// Pushes `rows` into the table with minimal churn. Every table aspect (rows, selection, visibility) shares one
// widget-data key, so each selection change and streamed per-row update re-delivers the whole rows array. When the
// shape (row and column count) is unchanged, only cells whose text differs are updated in place: the items survive
// (selection and scroll stay), a ResizeToContents re-measure is avoided, and streamed details fill in cell by cell.
// Only a count change rebuilds. Text-keyed selection restore (selected_items) runs later, once the sort settled.
// `column_values` holds the sparse per-column sort keys (column to one entry per row); a column absent from it, or a
// nullopt entry, orders by cell text.
static void applyTableRows(
    QTableWidget* tw, const std::vector<std::vector<std::string>>& rows,
    const std::map<int, std::vector<std::optional<NumericValue>>>& column_values) {
  ScopedSortSuspender sort_guard(tw);

  // Resolves the usable sort-key columns once: a column is keyed only if it indexes a real column, states a value for
  // every row and is exactly ordered (columnValuesComparable); the rest order by text. The width is the widest row's,
  // not the first's: the SDK keys columns up to the maximum row width, and a ragged delivery whose first row is short
  // (a spanning "Totals" row) must not drop the keys of every later column.
  std::size_t col_count = 0;
  for (const auto& row : rows) {
    col_count = std::max(col_count, row.size());
  }
  std::vector<const std::vector<std::optional<NumericValue>>*> col_keys(col_count, nullptr);
  for (const auto& [col, values] : column_values) {
    if (col >= 0 && static_cast<std::size_t>(col) < col_count && values.size() == rows.size() &&
        columnValuesComparable(values)) {
      col_keys[static_cast<std::size_t>(col)] = &values;
    }
  }
  auto key_at = [&col_keys](std::size_t r, std::size_t c) -> std::optional<NumericValue> {
    if (c >= col_keys.size() || col_keys[c] == nullptr) {
      return std::nullopt;
    }
    return (*col_keys[c])[r];
  };

  const bool same_shape = static_cast<std::size_t>(tw->rowCount()) == rows.size() &&
                          (rows.empty() || static_cast<std::size_t>(tw->columnCount()) == rows.front().size());
  if (same_shape) {
    for (std::size_t r = 0; r < rows.size(); ++r) {
      const auto& row = rows[r];
      const std::optional<std::string> old_key = tableRowKeyText(tw, static_cast<int>(r));
      // Iterates the table's columns, not just the delivered row's: a ragged row must still blank or upgrade the cells
      // it omits, or a .ui-declared plain item survives next to typed neighbours, and a column mixing plain and typed
      // items orders some pairs by text and others by value (not a strict weak ordering). A coordinate with no item and
      // no delivered cell stays itemless.
      for (std::size_t c = 0; c < static_cast<std::size_t>(tw->columnCount()); ++c) {
        const bool delivered = c < row.size();
        const QString text = delivered ? QString::fromStdString(row[c]) : QString();
        std::optional<NumericValue> value = delivered ? key_at(r, c) : std::nullopt;
        QTableWidgetItem* item = tw->item(static_cast<int>(r), static_cast<int>(c));
        if (item == nullptr && !delivered) {
          continue;  // no item to sanitize and nothing to show — don't materialize one
        }
        auto* typed =
            (item != nullptr && item->type() == TypedTableItem::kType) ? static_cast<TypedTableItem*>(item) : nullptr;
        if (item == nullptr) {
          sort_guard.beforeWrite();
          typed = new TypedTableItem(text);
          typed->setSortValue(std::move(value));
          tw->setItem(static_cast<int>(r), static_cast<int>(c), typed);
        } else if (typed == nullptr) {
          // A cell the .ui declared: upgraded unconditionally, even with no key to stamp, because
          // TypedTableItem::operator< is sound only on a column of typed cells; a key-less typed cell orders by text as
          // the plain one did.
          sort_guard.beforeWrite();
          typed = new TypedTableItem(text);
          *static_cast<QTableWidgetItem*>(typed) = *item;  // keep the roles/flags it already carried
          typed->setText(text);
          typed->setSortValue(std::move(value));
          tw->setItem(static_cast<int>(r), static_cast<int>(c), typed);  // deletes the plain item
        } else if (typed->text() != text || typed->sortValue() != value) {
          // A key that moved with unchanged text still re-orders the column: same suspend and restore as a text edit.
          sort_guard.beforeWrite();
          typed->setText(text);
          typed->setSortValue(std::move(value));
        }
        typed->setData(kPluginRowRole, static_cast<int>(r));
      }
      // A lock belongs to the row's key (tableRowKeyText): a row rewritten in place with another key (a filter moved
      // another topic here) loses it until the plugin's disabled_rows and selection lock it again, while a streamed
      // count or rate in another column keeps it. New items start without one.
      if (tableRowKeyText(tw, static_cast<int>(r)) != old_key) {
        for (int c = 0; c < tw->columnCount(); ++c) {
          QTableWidgetItem* item = tw->item(static_cast<int>(r), c);
          if (item != nullptr && item->data(kLockedRowRole).isValid()) {
            item->setData(kLockedRowRole, QVariant());
          }
        }
      }
    }
  } else {
    sort_guard.beforeWrite();
    const bool updates = tw->updatesEnabled();
    tw->setUpdatesEnabled(false);
    tw->setRowCount(static_cast<int>(rows.size()));
    const std::size_t table_cols = static_cast<std::size_t>(tw->columnCount());
    for (std::size_t r = 0; r < rows.size(); ++r) {
      const auto& row = rows[r];
      // Clamped to the table's width: QTableWidget::setItem does not range-check the column. An out-of-range write
      // lands in the next row through the flattened index (overwriting its first cell and plugin-row tag), and a
      // past-the-end write leaks the item. A row wider than the headers is a plugin bug; its overflow cells are
      // dropped.
      for (std::size_t c = 0; c < row.size() && c < table_cols; ++c) {
        auto* item = new TypedTableItem(QString::fromStdString(row[c]));
        item->setSortValue(key_at(r, c));
        item->setData(kPluginRowRole, static_cast<int>(r));
        tw->setItem(static_cast<int>(r), static_cast<int>(c), item);
      }
      // setRowCount is a no-op when only the width changed, so cells this delivery does not cover can keep items from
      // the previous shape: stale text, stale sort keys, and a stale kPluginRowRole that can duplicate another row's
      // tag and corrupt the view-to-plugin row mapping (selection, visibility, radio, double-click). They are dropped;
      // cell widgets (lazily wired radios) are left to their own aspect.
      for (int c = static_cast<int>(row.size()); c < tw->columnCount(); ++c) {
        delete tw->takeItem(static_cast<int>(r), c);
      }
    }
    tw->setUpdatesEnabled(updates);
  }
}

namespace {
// Marks (in the plugin .ui) the sibling QListWidget that drives a table's column selection. The host names no widget.
constexpr const char* kColumnSelectorListProperty = "pjColumnSelectorList";
// A QPlainTextEdit that is a transcript or log: opens on its newest lines, follows them while the reader is at the end,
// and shows a "jump to the latest" overlay while not (pj_widgets/TailFollowOverlay.h).
constexpr const char* kFollowTailProperty = "pjFollowTail";
// A QListWidget's row context menu, value "id=Label[;id2=Label 2...]" (';' separates clauses, as in the combo rules).
// Not part of the dialog protocol: the host renders the menu and only reports the id that fired
// (WidgetEventBuilder::itemContextAction).
constexpr const char* kContextActionsProperty = "pj_context_actions";

// One context-menu entry: the id reported back on choice, and the label shown.
struct ContextMenuAction {
  QString id;
  QString label;
};

// Parses kContextActionsProperty. Unlike the combo rules, a malformed clause (no '=', empty id or label) is skipped,
// not fatal to the property: one broken entry costs one menu item instead of silently dropping a rule.
std::vector<ContextMenuAction> parseContextActions(const QString& value) {
  std::vector<ContextMenuAction> actions;
  for (const QString& raw_clause : value.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
    const QString clause = raw_clause.trimmed();
    const qsizetype eq = clause.indexOf(QLatin1Char('='));
    if (eq <= 0 || eq == clause.size() - 1) {
      continue;
    }
    QString id = clause.left(eq).trimmed();
    QString label = clause.mid(eq + 1).trimmed();
    if (id.isEmpty() || label.isEmpty()) {
      continue;
    }
    actions.push_back({std::move(id), std::move(label)});
  }
  return actions;
}

// Greys out an item but keeps it visible: neither enabled nor selectable. Shared by the list and table paths.
template <typename ItemT>
void setItemEnabled(ItemT* item, bool enabled) {
  Qt::ItemFlags flags = item->flags();
  flags.setFlag(Qt::ItemIsEnabled, enabled);
  flags.setFlag(Qt::ItemIsSelectable, enabled);
  // setFlags signals a change even when nothing changed, and every delivery carrying disabled rows comes here.
  if (flags != item->flags()) {
    item->setFlags(flags);
  }
}

// Swallows user selection gestures (mouse press, release, double-click) on the view it filters, so only code can drive
// its selection. Used by the column-selector wiring; keyboard selection is blocked by NoFocus on the host widget. No
// moc needed: eventFilter is a QObject virtual.
class SelectionGestureBlocker : public QObject {
 public:
  using QObject::QObject;

 protected:
  bool eventFilter(QObject* /*obj*/, QEvent* event) override {
    switch (event->type()) {
      case QEvent::MouseButtonPress:
      case QEvent::MouseButtonRelease:
      case QEvent::MouseButtonDblClick:
        return true;
      default:
        return false;
    }
  }
};

// Mirrors a list's selection onto its column-selector table: selects every column whose header text matches a selected
// list row and clears the rest. Programmatic, with no signal dependency: applyToWidget sets list selection under a
// signal blocker, so itemSelectionChanged never fires for plugin-driven changes.
static void syncColumnSelectorTable(QTableWidget* tw, QListWidget* list) {
  const QList<QListWidgetItem*> chosen = list->selectedItems();
  if (chosen.isEmpty() || tw->columnCount() == 0 || tw->rowCount() == 0) {
    tw->clearSelection();
    return;
  }
  std::set<QString> wanted;
  for (const QListWidgetItem* item : chosen) {
    wanted.insert(item->text());
  }
  QItemSelection selection;
  for (int c = 0; c < tw->columnCount(); ++c) {
    const QTableWidgetItem* header = tw->horizontalHeaderItem(c);
    if (header != nullptr && wanted.count(header->text()) > 0) {
      selection.select(tw->model()->index(0, c), tw->model()->index(tw->rowCount() - 1, c));
    }
  }
  tw->selectionModel()->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Columns);
}

// Re-syncs every column-selector table whose list, or the table itself, carries data in this payload. Without this pass
// a plugin-driven change (clearing the selection on a mode switch) leaves a stale column highlight, because
// itemSelectionChanged never fires for it. Only payload-touched widgets are synced: applyWidgetData runs on every tick
// that carries any change.
void syncColumnSelectorTables(QWidget* root, const std::vector<std::string>& payload_names) {
  const auto in_payload = [&payload_names](const QString& widget_name) {
    return std::find(payload_names.begin(), payload_names.end(), widget_name.toStdString()) != payload_names.end();
  };
  for (auto* tw : findAllIn<QTableWidget*>(root)) {
    const QString list_name = tw->property(kColumnSelectorListProperty).toString();
    if (list_name.isEmpty() || (!in_payload(list_name) && !in_payload(tw->objectName()))) {
      continue;
    }
    if (auto* list = findNamedIn<QListWidget*>(root, list_name)) {
      syncColumnSelectorTable(tw, list);
    }
  }
}

// Bridges radio-cell clicks back to the dialog event stream. connectWidgetSignals owns the event callback but the radio
// cells do not exist yet (rows arrive later through applyWidgetData), so it stashes this holder on the table and
// applyTableRadioColumn wires each radio to it as rows materialise. Found by a fixed objectName and static_cast.
class RadioEmitHolder : public QObject {
 public:
  RadioEmitHolder(QObject* parent, std::function<void(int)> fn) : QObject(parent), emit_row(std::move(fn)) {
    setObjectName(u"pj_radio_emit_holder"_s);
  }
  std::function<void(int)> emit_row;
};

// The Material trash icon (:/resources/svg/trash.svg), tinted to `ink` and rasterised from the vector at device
// resolution (extent * dpr): rendering at logical size and letting the view upscale looks fuzzy on HiDPI. Cached by
// (ink, extent, dpr).
QPixmap rowTrashPixmap(const QColor& ink, int extent, qreal dpr) {
  static std::map<std::tuple<QRgb, int, qint64>, QPixmap> cache;
  const auto key = std::make_tuple(ink.rgba(), extent, qRound64(dpr * 100));
  auto it = cache.find(key);
  if (it != cache.end()) {
    return it->second;
  }
  QString svg;
  QFile file(QStringLiteral(":/resources/svg/trash.svg"));
  if (file.open(QIODevice::ReadOnly)) {
    svg = QString::fromUtf8(file.readAll());
  }
  // trash.svg paints one fill="#3D3D3D": recolour it to the row ink.
  svg.replace(QStringLiteral("#3D3D3D"), ink.name(QColor::HexRgb), Qt::CaseInsensitive);
  const int px = qMax(1, qRound(extent * dpr));
  QPixmap pix(px, px);
  pix.fill(Qt::transparent);
  QSvgRenderer renderer(svg.toUtf8());
  if (renderer.isValid()) {
    QPainter painter(&pix);
    renderer.render(&painter);
  }
  pix.setDevicePixelRatio(dpr);
  cache.emplace(key, pix);
  return pix;
}

// Paints a trash icon on the last column of each delegated row and turns a click on it into an itemDeleteRequested(row)
// event. Active only when the view carries a true "pj_deletable" dynamic property (set from WidgetData), so it is
// harmless on other views; clicks off the icon fall through to selection and double-click.
class ListRowDeleteDelegate : public LockedRowDelegate {
 public:
  static constexpr int kIconExtent = 16;
  static constexpr int kIconMargin = 6;
  static constexpr int kRowVPadding = 6;  // matches QPushButton's QSS padding

  ListRowDeleteDelegate(QObject* parent, std::function<void(int)> on_delete)
      : LockedRowDelegate(parent), on_delete_(std::move(on_delete)) {}

  void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    if (!deletable() || !isLastColumn(index)) {
      QStyledItemDelegate::paint(painter, option, index);
      return;
    }
    // A row wider than the viewport would put the icon past the visible edge: anchor it to the visible edge and elide
    // the text short of it.
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    opt.rect = rowRectInView(option);
    opt.text = opt.fontMetrics.elidedText(opt.text, Qt::ElideRight, textBudget(option, index));
    const QWidget* widget = option.widget;
    QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, widget);
    const qreal dpr = painter->device() != nullptr ? painter->device()->devicePixelRatioF() : 1.0;
    painter->drawPixmap(iconRect(opt.rect), rowTrashPixmap(opt.palette.color(QPalette::Text), kIconExtent, dpr));
  }

  QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override {
    QSize s = QStyledItemDelegate::sizeHint(option, index);
    if (deletable() && isLastColumn(index)) {
      s.setWidth(s.width() + kIconExtent + (2 * kIconMargin));
      // Same height as the Save button: text plus the 6px vertical padding a QPushButton uses.
      s.setHeight(qMax(s.height(), option.fontMetrics.height() + (2 * kRowVPadding)));
    }
    return s;
  }

  bool editorEvent(
      QEvent* event, QAbstractItemModel* model, const QStyleOptionViewItem& option, const QModelIndex& index) override {
    const QEvent::Type type = event->type();
    const bool mouse_button =
        type == QEvent::MouseButtonPress || type == QEvent::MouseButtonRelease || type == QEvent::MouseButtonDblClick;
    if (deletable() && isLastColumn(index) && mouse_button) {
      const auto* me = static_cast<QMouseEvent*>(event);
      if (me->button() == Qt::LeftButton && iconRect(rowRectInView(option)).contains(me->pos())) {
        // The press is consumed too: the view selects a row on press, and a plugin reacting to selection (switching the
        // panel, hiding the list) can remove the widget before the release meant to delete arrives.
        if (type == QEvent::MouseButtonRelease) {
          // Reports the plugin's delivered-order index, not the view row: on a sorted list index.row() names a
          // different underlying item and the trash button would delete the wrong one (see listItemPluginIndex).
          const QVariant tag = index.data(kPluginRowRole);
          on_delete_(tag.isValid() ? tag.toInt() : index.row());
        }
        return true;
      }
    }
    return QStyledItemDelegate::editorEvent(event, model, option, index);
  }

  // Elided rows lose their tail to paint()'s budget: the full text is shown as a tooltip when it does not fit that same
  // budget. A row that fits shows none (no Qt::ToolTipRole is ever set on these items). An invalid index (the view's
  // empty area) goes to the base: initStyleOption would ask its null model, and Qt fills it from the last cell styled.
  bool helpEvent(
      QHelpEvent* event, QAbstractItemView* view, const QStyleOptionViewItem& option,
      const QModelIndex& index) override {
    if (event == nullptr || event->type() != QEvent::ToolTip || !index.isValid()) {
      return QStyledItemDelegate::helpEvent(event, view, option, index);
    }
    QStyleOptionViewItem opt = option;
    initStyleOption(&opt, index);
    if (opt.fontMetrics.horizontalAdvance(opt.text) > textBudget(option, index)) {
      QToolTip::showText(event->globalPos(), opt.text, view);
      return true;
    }
    return QStyledItemDelegate::helpEvent(event, view, option, index);
  }

 private:
  // The width paint() elides text into: the visible row minus the icon reservation when the trash icon is drawn on this
  // (deletable, last) column, else the full visible row. Shared with helpEvent so paint and tooltip agree on "does it
  // fit".
  [[nodiscard]] int textBudget(const QStyleOptionViewItem& option, const QModelIndex& index) const {
    const int row_width = rowRectInView(option).width();
    if (!deletable() || !isLastColumn(index)) {
      return row_width;
    }
    return qMax(0, row_width - kIconExtent - (3 * kIconMargin));
  }

  [[nodiscard]] bool deletable() const {
    const auto* view = qobject_cast<const QWidget*>(parent());
    return view != nullptr && view->property("pj_deletable").toBool();
  }
  [[nodiscard]] static bool isLastColumn(const QModelIndex& index) {
    return index.model() != nullptr && index.column() == index.model()->columnCount() - 1;
  }
  // The row's rect clipped to what the viewport shows; both are in viewport coordinates, so it holds under horizontal
  // scrolling.
  [[nodiscard]] static QRect rowRectInView(const QStyleOptionViewItem& option) {
    QRect row = option.rect;
    if (const auto* view = qobject_cast<const QAbstractItemView*>(option.widget);
        view != nullptr && view->viewport() != nullptr) {
      row.setRight(qMin(row.right(), view->viewport()->rect().right()));
    }
    return row;
  }
  [[nodiscard]] static QRect iconRect(const QRect& row) {
    return {
        row.right() - kIconExtent - kIconMargin, row.top() + ((row.height() - kIconExtent) / 2), kIconExtent,
        kIconExtent};
  }
  std::function<void(int)> on_delete_;
};
}  // namespace

// Renders `col` of `tw` as an exclusive radio group (one QRadioButton per row), checks `checked_row`, and wires each
// radio's click to emit_row(its current row). Idempotent: reuses existing radios and only syncs the checked state, so
// it runs on every data apply without flicker. Rows that shrink away have their cell widgets destroyed by
// QTableWidget::setRowCount, which removes them from the QButtonGroup. `clicked` fires on user interaction only, not on
// setChecked, so the sync never feeds back as an event.
static void applyTableRadioColumn(
    QTableWidget* tw, int col, int checked_row, const std::function<void(int)>& emit_row) {
  if (col < 0 || col >= tw->columnCount()) {
    return;
  }
  auto* group = tw->findChild<QButtonGroup*>(u"pj_radio_group"_s, Qt::FindDirectChildrenOnly);
  if (group == nullptr) {
    group = new QButtonGroup(tw);
    group->setObjectName(u"pj_radio_group"_s);
    group->setExclusive(true);
  }
  for (int r = 0; r < tw->rowCount(); ++r) {
    auto* radio = qobject_cast<QRadioButton*>(tw->cellWidget(r, col));
    if (radio == nullptr) {
      radio = new QRadioButton(tw);
      radio->setStyleSheet(u"QRadioButton { margin-left: %1px; }"_s.arg(theme::space(theme::Space::Comfortable)));
      tw->setCellWidget(r, col, radio);
      group->addButton(radio);
      // Resolved at click time: rows renumber as the user adds or removes series.
      QObject::connect(radio, &QRadioButton::clicked, radio, [emit_row, tw, col, radio]() {
        for (int rr = 0; rr < tw->rowCount(); ++rr) {
          if (tw->cellWidget(rr, col) == radio) {
            emit_row(rr);
            return;
          }
        }
      });
    }
    radio->setChecked(r == checked_row);
  }

  // The radio column stays just wide enough for the button, and the first non-radio column absorbs leftover width
  // (installTreeLikeHeader nominates column 0, which would over-widen the radio when it comes first). The radio column
  // is Interactive, not Fixed: a Fixed section refuses to be dragged, which left these tables with no resizable
  // divider. Its width is seeded narrow and the shared policy keeps the row spanning the viewport.
  auto* header = tw->horizontalHeader();
  int fill_column = kNameColumn;
  for (int c = 0; c < tw->columnCount(); ++c) {
    if (c != col) {
      fill_column = c;
      break;
    }
  }
  auto* policy = PJ::HeaderResizePolicy::install(header, fill_column, 20);
  policy->setFillSection(fill_column);
  policy->setSectionWidth(col, kRadioColumnWidth);
}

// Key text identifying a table row for text-keyed selection (selected_items apply and selection-changed emit).
// Plugin-fed tables read the key column recorded at delivery (_pj_plugin_key_col, recordPluginKeyColumn), which is
// authoritative even before radio cell widgets exist. Tables never fed by a delivery (declared in a .ui) scan for the
// first column that hosts no cell widget; columns with one (an exclusive radio column) carry no selectable text. The
// scan stops at that column even without an item (nullopt) and does not fall through to a later column.
static std::optional<std::string> tableRowKeyText(const QTableWidget* tw, int row) {
  const QVariant recorded_col = tw->property("_pj_plugin_key_col");
  if (recorded_col.isValid()) {
    if (auto* item = tw->item(row, recorded_col.toInt())) {
      return item->text().toStdString();
    }
    return std::nullopt;
  }
  for (int c = 0; c < tw->columnCount(); ++c) {
    if (tw->cellWidget(row, c) == nullptr) {
      if (auto* item = tw->item(row, c)) {
        return item->text().toStdString();
      }
      return std::nullopt;
    }
  }
  return std::nullopt;
}

// ---------------------------------------------------------------------------
// Plugin-order and view-order row translation.
//
// Plugins deliver `rows` in their own order and key every index-based aspect (selected_rows, visible_rows,
// disabled_rows, radio_checked_row), and interpret every emitted index (table_radio_row, item_double_clicked_index),
// against it. With sortingEnabled the user can re-order the view, so the host translates in both directions through the
// kPluginRowRole tag applyTableRows() stamps on every item, not through text: two rows with identical key text still
// resolve to their own plugin index. Tables whose rows never came from a delivery (declared in a .ui) have no tags and
// keep raw indices through the identity fallback.
// ---------------------------------------------------------------------------

// View rows whose key text (tableRowKeyText) is one of `keys`.
static std::set<int> rowsKeyedBy(const QTableWidget* tw, const std::vector<std::string>& keys) {
  const std::set<std::string> wanted(keys.begin(), keys.end());
  std::set<int> rows;
  for (int r = 0; r < tw->rowCount(); ++r) {
    if (auto key = tableRowKeyText(tw, r); key && wanted.count(*key) > 0) {
      rows.insert(r);
    }
  }
  return rows;
}

static std::set<int> toViewRows(const std::vector<int>& plugin_rows, const std::vector<int>& plugin_to_view) {
  std::set<int> rows;
  for (int r : plugin_rows) {
    if (r >= 0 && static_cast<std::size_t>(r) < plugin_to_view.size()) {
      rows.insert(plugin_to_view[static_cast<std::size_t>(r)]);
    }
  }
  return rows;
}

// Set on a table once a delivery disabled one of its rows; selection-only deliveries to a table without it skip the
// per-row lock pass.
constexpr const char* kHasDisabledRowsProperty = "_pj_has_disabled_rows";

// Greys out the rows the plugin disables and tags with kLockedRowRole those it also selects (`want`, view rows); a row
// without any item has nothing to disable and is never locked. An aspect the delivery leaves out keeps the table's
// current state: without disabled_rows the enabled flags stay as they are and the disabled rows are the ones already
// disabled; without a selection a lock stays as tagged, and a lock released by disabled_rows alone leaves its row
// selected. A selection stored for a disabled row stays (Qt hides it), so the row comes back selected when enabled.
// Issues no select() unless a lock is released: a select() without Current would finalize the user's in-progress drag
// or Shift range, and deliveries run inside selectionChanged. Returns the locked view rows.
static std::set<int> applyRowLocks(
    QTableWidget* tw, const std::optional<std::vector<int>>& disabled_rows, const std::optional<std::set<int>>& want,
    const std::vector<int>& view_to_plugin) {
  if (disabled_rows && !disabled_rows->empty()) {
    tw->setProperty(kHasDisabledRowsProperty, true);
  }
  if (!disabled_rows && (!want || !tw->property(kHasDisabledRowsProperty).toBool())) {
    return {};
  }
  const std::set<int> disabled =
      disabled_rows ? std::set<int>(disabled_rows->begin(), disabled_rows->end()) : std::set<int>{};
  std::set<int> locked;
  QItemSelection to_select;
  const int last_col = tw->columnCount() - 1;
  for (int r = 0; r < tw->rowCount(); ++r) {
    const QTableWidgetItem* first = nullptr;
    for (int c = 0; c < tw->columnCount() && first == nullptr; ++c) {
      first = tw->item(r, c);
    }
    if (first == nullptr) {
      continue;
    }
    const bool row_disabled = disabled_rows ? disabled.count(view_to_plugin[static_cast<std::size_t>(r)]) > 0
                                            : !first->flags().testFlag(Qt::ItemIsEnabled);
    const bool was_locked = first->data(kLockedRowRole).toBool();
    const bool row_locked = row_disabled && (want ? want->count(r) > 0 : was_locked);
    if (row_locked) {
      locked.insert(r);
    }
    for (int c = 0; c < tw->columnCount(); ++c) {
      if (auto* item = tw->item(r, c)) {
        if (disabled_rows) {
          setItemEnabled(item, !row_disabled);
        }
        // setData signals a change even for an equal value on a fresh item, so an unset role stays unset.
        if (item->data(kLockedRowRole).toBool() != row_locked) {
          item->setData(kLockedRowRole, row_locked);
        }
      }
    }
    if (was_locked && !row_disabled && !want && !tw->selectionModel()->isRowSelected(r)) {
      to_select.select(tw->model()->index(r, 0), tw->model()->index(r, last_col));
    }
  }
  if (!to_select.isEmpty()) {
    tw->selectionModel()->select(to_select, QItemSelectionModel::Select | QItemSelectionModel::Rows);
  }
  return locked;
}

// Records the key column of this delivery. `radio_col` is the column rendered as radio widgets (or -1): it carries no
// item text, so the key column is the first other one. Consumed by tableRowKeyText, which needs it before the radio
// widgets exist; row translation does not (viewToPluginRowMap).
static void recordPluginKeyColumn(QTableWidget* tw, int radio_col) {
  tw->setProperty("_pj_plugin_key_col", radio_col == 0 ? 1 : 0);
}

// View row to plugin row for every current row, read off each row's kPluginRowRole tag; identity (the raw row) for a
// row never tagged, as in a .ui-declared table never fed by a delivery.
static std::vector<int> viewToPluginRowMap(const QTableWidget* tw) {
  std::vector<int> map(static_cast<std::size_t>(tw->rowCount()));
  for (int r = 0; r < tw->rowCount(); ++r) {
    int plugin_row = r;
    for (int c = 0; c < tw->columnCount(); ++c) {
      if (const QTableWidgetItem* item = tw->item(r, c)) {
        const QVariant tag = item->data(kPluginRowRole);
        if (tag.isValid()) {
          plugin_row = tag.toInt();
        }
        break;
      }
    }
    map[static_cast<std::size_t>(r)] = plugin_row;
  }
  return map;
}

// Plugin row to current view row: the inverse of a viewToPluginRowMap result.
static std::vector<int> invertRowMap(const std::vector<int>& view_to_plugin) {
  std::vector<int> inverse(view_to_plugin.size());
  for (std::size_t r = 0; r < view_to_plugin.size(); ++r) {
    inverse[static_cast<std::size_t>(view_to_plugin[r])] = static_cast<int>(r);
  }
  return inverse;
}

// Emit-direction translation of one row (radio click, double-click).
static int viewRowToPluginRow(const QTableWidget* tw, int view_row) {
  const std::vector<int> map = viewToPluginRowMap(tw);
  if (view_row < 0 || static_cast<std::size_t>(view_row) >= map.size()) {
    return view_row;
  }
  return map[static_cast<std::size_t>(view_row)];
}

// Plugin index of a list item: the kPluginRowRole tag stamped when listItems was applied. Anchored to the item, so it
// survives list sorting and duplicate text; the raw view row for lists never fed by a delivery.
static int listItemPluginIndex(const QListWidget* lw, const QListWidgetItem* item) {
  const QVariant tag = item->data(kPluginRowRole);
  return tag.isValid() ? tag.toInt() : lw->row(item);
}

// True when `tw`'s header labels already equal `headers`.
static bool tableMatchesHeaders(const QTableWidget* tw, const QStringList& headers) {
  if (tw->columnCount() != headers.size()) {
    return false;
  }
  for (int i = 0; i < headers.size(); ++i) {
    const QTableWidgetItem* h = tw->horizontalHeaderItem(i);
    if (h == nullptr || h->text() != headers[i]) {
      return false;
    }
  }
  return true;
}

// Sizes a topic or curve table: the first (name) column is the widest and absorbs leftover width, data columns start at
// a readable default and can be dragged. Header weight comes from the app stylesheet (the global `QHeaderView::section
// { font-weight: normal }` rule), consistent with CurveTreeView; a widget-side setFont would be ignored while a
// stylesheet is active.
//
// Sizing goes through the shared HeaderResizePolicy, so these tables drag like CurveTreeView: every divider is live,
// the next column gives or takes the width, and the name column is the policy's fill section, which keeps dead grey
// space off the right edge.
//
// The initial data-column widths are applied once and kept, guarded by a dynamic property and a column-count check, so
// it is safe to call on every widget_data delivery: it configures the first time the table has columns. It is not gated
// on the header labels changing: a .ui that predefines its column headers matches the plugin's setTableHeaders()
// verbatim, so a label-change gate would skip it and leave the .ui's default sizing.
#ifdef PJ_TARGET_WASM
// Re-clamps a horizontal QHeaderView to its sizeHint height whenever Qt-wasm's QTableView resizes it (see
// installTreeLikeHeader). Owned by the header it watches; no Q_OBJECT, only the virtual eventFilter.
class WasmHeaderHeightClamp : public QObject {
 public:
  explicit WasmHeaderHeightClamp(QHeaderView* header) : QObject(header), header_(header) {}

  bool eventFilter(QObject* watched, QEvent* event) override {
    if (event->type() == QEvent::Resize && watched == header_) {
      const int want = header_->sizeHint().height();
      // Acts only when the height is wrong, so the resize that setFixedHeight triggers is a no-op (no loop).
      if (want > 0 && header_->height() != want) {
        header_->setFixedHeight(want);
      }
    }
    return QObject::eventFilter(watched, event);
  }

 private:
  QHeaderView* header_;
};
#endif

static void installTreeLikeHeader(QTableWidget* tw, int stretch_col = -1) {
  auto* header = tw->horizontalHeader();
  if (header->count() == 0) {
    return;
  }

  // A nominated content column (typically the series name, just after a leading radio marker) is sized on every call:
  // setSectionResizeMode is idempotent, and the stretch must still land if the first delivery had not yet carried the
  // radio column key, so it is not behind the one-time guard below. The view drives these built-in modes on its own
  // resize, so the column fills whether or not the header is shown; the narrow marker columns hug content.
  if (stretch_col >= 0 && stretch_col < header->count()) {
    for (int i = 0; i < header->count(); ++i) {
      header->setSectionResizeMode(i, i == stretch_col ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    }
    tw->setProperty("pjContentStretch", true);
    return;
  }

  // Once the content-column stretch is established, a later delivery without the radio-column key (a stable value drops
  // out of the diff) must not fall through and overwrite it with the uniform sizing below.
  if (tw->property("pjContentStretch").toBool()) {
    return;
  }
  // The policy install below runs once, not per delivery.
  if (tw->property("pjTreeLikeHeader").toBool()) {
    return;
  }
  tw->setProperty("pjTreeLikeHeader", true);

  // A .ui can hide the horizontal header (a list-like table has no column labels worth showing). Nothing can be dragged
  // then, and the policy would freeze the columns at Qt's default section width: it rebalances off the header's own
  // resize event, which a hidden header never receives, so rows end up a fraction of the table wide with the row-delete
  // trash parked mid-row. Qt's Stretch mode is driven by the view and keeps every section spanning the viewport at any
  // column count.
  if (header->isHidden()) {
    header->setSectionResizeMode(QHeaderView::Stretch);
    return;
  }

  auto* policy = PJ::HeaderResizePolicy::install(header, kNameColumn, 20);
  PJ::HeaderDividerHighlight::install(header);
  for (int i = kNameColumn + 1; i < header->count(); ++i) {
    policy->setSectionWidth(i, kDataColumnWidth);
  }

#ifdef PJ_TARGET_WASM
  // Workaround for Qt for WebAssembly (the Qt version it was found on is not recorded; re-test on a Qt upgrade):
  // QTableView lays the horizontal header out at the full table height instead of its sizeHint (desktop clamps
  // correctly), collapsing the row viewport to zero: the rows exist but cannot paint. The layout positions the header
  // with a direct setGeometry that bypasses maximumHeight and re-runs on every relayout, so a one-shot setFixedHeight
  // at build time is overwritten. The header is re-clamped to its sizeHint on every resize; it converges once the
  // layout settles and self-heals on later relayouts.
  header->installEventFilter(new WasmHeaderHeightClamp(header));
#endif
}

// Writes a delta-provided cell's text and value into (row, col): in place if already typed, upgrading a plain
// .ui-declared item (keeping its roles and flags), else a new typed cell. Always leaves a typed cell, never a plain
// item, so a delta-only flow cannot leave a column mixing both (unsound to sort; see TypedTableItem).
static void upsertDeltaCell(
    QTableWidget* tw, int row, int col, const QString& text, std::optional<NumericValue> value, int plugin_row) {
  QTableWidgetItem* item = tw->item(row, col);
  if (item == nullptr) {
    auto* created = new TypedTableItem(text);
    created->setSortValue(std::move(value));
    created->setData(kPluginRowRole, plugin_row);
    tw->setItem(row, col, created);
  } else if (item->type() == TypedTableItem::kType) {
    auto* typed = static_cast<TypedTableItem*>(item);
    typed->setText(text);
    typed->setSortValue(std::move(value));
  } else {
    auto* typed = new TypedTableItem(text);
    *static_cast<QTableWidgetItem*>(typed) = *item;  // keep the roles/flags it already carried
    typed->setText(text);
    typed->setSortValue(std::move(value));
    tw->setItem(row, col, typed);  // deletes the plain item
  }
}

// Applies one batch table delta (already seq-gated by the caller). Protocol order: update_cells, then remove_rows, then
// append; all indexes are in the pre-delta plugin row space. Under user sorting it translates plugin rows through
// kPluginRowRole; sorting is suspended so mid-loop re-sorts cannot remap indexes, and the roles are renumbered
// afterwards (removals shift the plugin space down, appends take the next indexes). Returns false, applying nothing,
// when any update or remove op fails to resolve against the table: the protocol's whole-delta rejection, so the caller
// leaves the seq unconsumed and a corrected retransmission of the same seq still applies.
static bool applyTableDelta(QTableWidget* tw, const PJ::WidgetDataView::TableDeltaView& delta) {
  if (delta.update_cells.empty() && delta.remove_rows.empty() && delta.append.empty()) {
    return true;
  }
  ScopedSortSuspender sort_guard(tw);

  // A table seeded by a .ui (never through applyTableRows) has no plugin-row tags: the identity mapping is stamped
  // first, so the code below can rely on tags. Items created afterwards are born tagged, so one pass suffices; the
  // property keeps the O(rows x cols) rescan off the per-tick delta path.
  if (!tw->property("_pj_row_tags_seeded").toBool()) {
    for (int r = 0; r < tw->rowCount(); ++r) {
      for (int c = 0; c < tw->columnCount(); ++c) {
        if (QTableWidgetItem* item = tw->item(r, c); item != nullptr && !item->data(kPluginRowRole).isValid()) {
          sort_guard.beforeWrite();
          item->setData(kPluginRowRole, r);
        }
      }
    }
    tw->setProperty("_pj_row_tags_seeded", true);
  }

  // Row translation is read only by update_cells and remove_rows: append-only deltas (the common streaming shape) skip
  // the O(rows) map build.
  std::vector<int> plugin_to_view;
  if (!delta.update_cells.empty() || !delta.remove_rows.empty()) {
    plugin_to_view = invertRowMap(viewToPluginRowMap(tw));
  }
  const auto model_row_of = [&plugin_to_view](int plugin_row) -> int {
    return plugin_row >= 0 && static_cast<std::size_t>(plugin_row) < plugin_to_view.size()
               ? plugin_to_view[static_cast<std::size_t>(plugin_row)]
               : -1;
  };

  // Every targeted op is validated before the first content write: one unresolvable target rejects the delta whole, as
  // the decoder does, since a partially applied delta would leave the table diverged from the plugin's model with no
  // way to repair it.
  for (const auto& cell : delta.update_cells) {
    if (model_row_of(cell.row) < 0 || cell.col >= tw->columnCount()) {
      return false;
    }
  }
  for (int plugin_row : delta.remove_rows) {
    if (model_row_of(plugin_row) < 0) {
      return false;
    }
  }

  // An update replaces the whole cell (TableDeltaView::CellUpdate::value): text and sort key move together, or a typed
  // column's displayed order desyncs from what is on screen.
  for (const auto& cell : delta.update_cells) {
    const int row = model_row_of(cell.row);
    sort_guard.beforeWrite();
    upsertDeltaCell(tw, row, cell.col, QString::fromStdString(cell.text), cell.value, cell.row);
  }

  // Every plugin index is translated up front, since removing re-indexes the model; then rows are deleted in descending
  // model order.
  std::vector<int> doomed_model_rows;
  doomed_model_rows.reserve(delta.remove_rows.size());
  for (int plugin_row : delta.remove_rows) {
    doomed_model_rows.push_back(model_row_of(plugin_row));
  }
  std::sort(doomed_model_rows.begin(), doomed_model_rows.end(), std::greater<>());
  for (int row : doomed_model_rows) {
    sort_guard.beforeWrite();
    tw->removeRow(row);
  }

  // Closes the gaps in the plugin space: each surviving index drops by the number of removed indexes below it.
  // remove_rows arrives descending, so an ascending copy makes that count one binary search per row (all cells of a row
  // share a plugin index).
  if (!delta.remove_rows.empty()) {
    sort_guard.beforeWrite();
    const std::vector<int> removed_asc(delta.remove_rows.rbegin(), delta.remove_rows.rend());
    for (int r = 0; r < tw->rowCount(); ++r) {
      int new_plugin = -1;
      for (int c = 0; c < tw->columnCount(); ++c) {
        if (QTableWidgetItem* item = tw->item(r, c)) {
          if (new_plugin < 0) {
            const int old_plugin = item->data(kPluginRowRole).toInt();
            const auto shift =
                std::lower_bound(removed_asc.begin(), removed_asc.end(), old_plugin) - removed_asc.begin();
            new_plugin = old_plugin - static_cast<int>(shift);
          }
          item->setData(kPluginRowRole, new_plugin);
        }
      }
    }
  }

  // append_values resolved by column once, as applyTableRows does with col_keys, instead of a map lookup per cell.
  std::vector<const std::vector<std::optional<NumericValue>>*> append_col_keys(
      static_cast<std::size_t>(tw->columnCount()), nullptr);
  for (const auto& [col, values] : delta.append_values) {
    if (col >= 0 && static_cast<std::size_t>(col) < append_col_keys.size()) {
      append_col_keys[static_cast<std::size_t>(col)] = &values;
    }
  }

  // Appends take the next plugin indexes; after the renumbering above the roles are contiguous 0..rowCount-1.
  int next_plugin_row = tw->rowCount();
  std::size_t append_row_idx = 0;
  for (const auto& row_cells : delta.append) {
    sort_guard.beforeWrite();
    const int row = tw->rowCount();
    tw->insertRow(row);
    // An item for every column (empty text for missing cells): a row without items has no plugin-row tag, and a later
    // re-sort would desync the row identity mapping.
    for (std::size_t c = 0; c < append_col_keys.size(); ++c) {
      const bool has_cell = c < row_cells.size();
      const QString text = has_cell ? QString::fromStdString(row_cells[c]) : QString();
      std::optional<NumericValue> value = append_col_keys[c] != nullptr && append_row_idx < append_col_keys[c]->size()
                                              ? (*append_col_keys[c])[append_row_idx]
                                              : std::nullopt;
      upsertDeltaCell(tw, row, static_cast<int>(c), text, std::move(value), next_plugin_row);
    }
    ++next_plugin_row;
    ++append_row_idx;
  }
  return true;
}

// The text last pushed into a pjFollowTail edit: the next push is told apart as growth (a prefix match, O(n) memcmp) or
// a replacement without re-serializing the document.
constexpr const char* kFollowTailLastTextProperty = "_pj_follow_tail_text";
constexpr const char* kMarkdownLastTextProperty = "_pj_markdown_text";
constexpr const char* kMarkdownConfiguredProperty = "_pj_markdown_configured";

// Attaches a TailFollowOverlay to `view`'s viewport unless one is there (both text paths call this on every apply).
static void ensureTailFollowOverlay(QAbstractScrollArea* view) {
  if (view->viewport()->findChild<QWidget*>(QStringLiteral("tailFollowOverlay"), Qt::FindDirectChildrenOnly) ==
      nullptr) {
    new TailFollowOverlay(view);
  }
}

// pjFollowTail semantics for a QPlainTextEdit. A transcript grows at its end, so growth is inserted there instead of
// re-set wholesale: the blocks already laid out keep their layout and the viewport's top line does not move, which
// keeps a scrolled-up reader in place. (setPlainText re-lays the whole document lazily: its scroll range reads low
// until the wrapped blocks are measured, so a "was at the bottom?" check against it lies.) A reader at the end follows
// the new lines; a first population or a wholesale replacement (another conversation swapped in) opens on the newest
// lines.
static void applyFollowTailText(QPlainTextEdit* pte, const QString& new_text) {
  const QString last = pte->property(kFollowTailLastTextProperty).toString();
  QScrollBar* sb = pte->verticalScrollBar();
  const bool grew = !last.isEmpty() && new_text.size() >= last.size() && new_text.startsWith(last);
  if (grew) {
    const bool at_end = sb->value() >= sb->maximum();
    if (new_text.size() > last.size()) {
      QTextCursor tail(pte->document());
      tail.movePosition(QTextCursor::End);
      tail.insertText(new_text.mid(last.size()));
    }
    if (at_end) {
      // The cursor round trip only forces the true end to be laid out (so `maximum` is real);
      // the cursor and any selection belong to the reader, and the scrollbar follows the tail.
      const QTextCursor reader_cursor = pte->textCursor();
      pte->moveCursor(QTextCursor::End);
      pte->setTextCursor(reader_cursor);
      sb->setValue(sb->maximum());
    }
  } else {
    pte->setPlainText(new_text);
    pte->moveCursor(QTextCursor::End);
    sb->setValue(sb->maximum());
  }
  pte->setProperty(kFollowTailLastTextProperty, new_text);
  ensureTailFollowOverlay(pte);
}

static bool isFenceLine(QStringView line) {
  const QStringView trimmed = line.trimmed();
  if (trimmed.size() < 3 || (trimmed.front() != u'`' && trimmed.front() != u'~')) {
    return false;
  }
  for (const QChar ch : trimmed) {
    if (ch != trimmed.front()) {
      return false;
    }
  }
  return true;
}

// True when a changed source is a rewrite of the live tail rather than another conversation. Plugin renderers commonly
// keep terminal paragraph separators and temporarily close an open code fence, so a raw startsWith(last) is too strict;
// reaching into the final content block is enough evidence to preserve the reader. With text-only transport a
// replacement sharing that prefix is indistinguishable and gets the same preserve-view treatment.
static bool isMarkdownTailRewrite(const QString& last, const QString& next) {
  if (last.isEmpty() || next.isEmpty()) {
    return false;
  }
  qsizetype common = 0;
  const qsizetype common_limit = std::min(last.size(), next.size());
  while (common < common_limit && last[common] == next[common]) {
    ++common;
  }

  qsizetype content_end = last.size();
  while (content_end > 0 && last[content_end - 1].isSpace()) {
    --content_end;
  }
  if (content_end > 0) {
    const qsizetype final_line_start = last.lastIndexOf(u'\n', content_end - 1) + 1;
    if (isFenceLine(QStringView(last).mid(final_line_start, content_end - final_line_start))) {
      content_end = final_line_start;
      while (content_end > 0 && last[content_end - 1].isSpace()) {
        --content_end;
      }
    }
  }

  const qsizetype separator = content_end > 0 ? last.lastIndexOf(u"\n\n", content_end - 1) : -1;
  const qsizetype final_block_start = separator < 0 ? 0 : separator + 2;
  return common > final_block_start;
}

static void configureMarkdownBrowser(QTextBrowser* browser) {
  if (browser->property(kMarkdownConfiguredProperty).toBool()) {
    return;
  }
  browser->setProperty(kMarkdownConfiguredProperty, true);
  browser->setReadOnly(true);
  browser->setTextInteractionFlags(Qt::TextBrowserInteraction);
  browser->setOpenLinks(false);
  browser->setOpenExternalLinks(false);
  browser->setAcceptDrops(false);
  QObject::connect(browser, &QTextBrowser::anchorClicked, browser, [](const QUrl& url) {
    const QString scheme = url.scheme();
    if (url.isValid() &&
        (scheme.compare(u"http", Qt::CaseInsensitive) == 0 || scheme.compare(u"https", Qt::CaseInsensitive) == 0)) {
      QDesktopServices::openUrl(url);
    }
  });
}

static QTextDocument::MarkdownFeatures markdownFeatures() {
  return QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub) | QTextDocument::MarkdownNoHTML;
}

// Reparses `new_text` unless the browser already shows it. With `follow_tail`, selection and scroll position survive
// the reparse and a reader at the end stays at the end.
static void applyMarkdownText(QTextBrowser* browser, const QString& new_text, bool follow_tail) {
  configureMarkdownBrowser(browser);
  const QVariant last_value = browser->property(kMarkdownLastTextProperty);
  const QString last = last_value.toString();
  if (last_value.isValid() && last == new_text) {
    return;
  }
  if (!follow_tail) {
    browser->document()->setMarkdown(new_text, markdownFeatures());
    browser->setProperty(kMarkdownLastTextProperty, new_text);
    return;
  }

  QScrollBar* sb = browser->verticalScrollBar();
  const bool tail_rewrite = last_value.isValid() && isMarkdownTailRewrite(last, new_text);
  const bool at_end = sb->value() >= sb->maximum();
  const QTextCursor saved_cursor = browser->textCursor();
  const int saved_anchor = saved_cursor.anchor();
  const int saved_position = saved_cursor.position();
  const QTextCursor top_cursor = browser->cursorForPosition(QPoint(0, 0));
  const int top_position = top_cursor.position();
  const int top_offset = browser->cursorRect(top_cursor).top();
  const int old_scroll = sb->value();

  browser->document()->setMarkdown(new_text, markdownFeatures());
  browser->setProperty(kMarkdownLastTextProperty, new_text);

  if (tail_rewrite) {
    const int document_end = std::max(0, browser->document()->characterCount() - 1);
    QTextCursor restored(browser->document());
    restored.setPosition(std::clamp(saved_anchor, 0, document_end));
    restored.setPosition(std::clamp(saved_position, 0, document_end), QTextCursor::KeepAnchor);
    browser->setTextCursor(restored);
    if (at_end) {
      sb->setValue(sb->maximum());
    } else {
      QTextCursor restored_top(browser->document());
      restored_top.setPosition(std::clamp(top_position, 0, document_end));
      sb->setValue(std::clamp(old_scroll, 0, sb->maximum()));
      sb->setValue(std::clamp(sb->value() + browser->cursorRect(restored_top).top() - top_offset, 0, sb->maximum()));
    }
  } else {
    browser->moveCursor(QTextCursor::End);
    sb->setValue(sb->maximum());
  }

  ensureTailFollowOverlay(browser);
}

// --- Embedded scene view (scene_view on a QFrame) ---
//
// The application builds the view through EmbeddedViewHost; this file keeps only the frame's bookkeeping, in dynamic
// properties so it survives across applies:
//   _pj_scene_kind      kind of the last applied request (QString)
//   _pj_scene_desired   its (dataset, topic) entries, in request order, deduplicated
//   _pj_scene_attached  the subset that attached
//   _pj_scene_malformed the last malformed request, as JSON text, until a valid one
namespace {

constexpr const char* kEmbeddedViewName = "pjEmbeddedView";
constexpr const char* kSceneKindProp = "_pj_scene_kind";
constexpr const char* kSceneDesiredProp = "_pj_scene_desired";
constexpr const char* kSceneAttachedProp = "_pj_scene_attached";
constexpr const char* kSceneMalformedProp = "_pj_scene_malformed";

/// True for an embedded view and everything inside it: its controls are not the plugin's widgets, so no event or
/// declarative rule is wired to them.
bool insideEmbeddedView(const QWidget* widget) {
  for (; widget != nullptr; widget = widget->parentWidget()) {
    if (widget->objectName() == QLatin1String(kEmbeddedViewName)) {
      return true;
    }
  }
  return false;
}

using SceneTopicKey = QPair<QString, QString>;  // (dataset, topic), as the plugin sent it
using SceneTopicKeys = QList<SceneTopicKey>;

SceneTopicKeys sceneKeys(const QFrame* frame, const char* prop) {
  return frame->property(prop).value<SceneTopicKeys>();
}

void setSceneKeys(QFrame* frame, const char* prop, const SceneTopicKeys& keys) {
  frame->setProperty(prop, QVariant::fromValue(keys));
}

/// The frame's layout, created flush (zero margins) when it has none: embedded content fills the frame, so the darker
/// panel backdrop never shows around it.
QLayout* ensureFlushFrameLayout(QFrame* frame) {
  auto* layout = frame->layout();
  if (layout == nullptr) {
    layout = new QVBoxLayout(frame);
    const int none = theme::space(theme::Space::None);
    layout->setContentsMargins(none, none, none, none);
  }
  return layout;
}

/// Detaches what the view holds and deletes it.
void dropEmbeddedView(QFrame* frame, QWidget* embedded, const PJ::EmbeddedViewHost& host) {
  for (const auto& [dataset, topic] : sceneKeys(frame, kSceneAttachedProp)) {
    host.detach(embedded, topic, dataset);
  }
  setSceneKeys(frame, kSceneAttachedProp, {});
  delete embedded;
}

/// Applies the frame's `scene_view` request: creates the view once, recreates it on a kind change, and reconciles
/// topics by difference. An unchanged request (same kind, same set in any order) is a no-op, so a refused topic is
/// neither retried nor reported again until the request changes; a changed one retries every topic that is not
/// attached. A malformed request leaves the view as it was and, like a refused topic, is reported again only once the
/// request changes.
void applyEmbeddedView(
    QFrame* frame, std::string_view name, const PJ::WidgetDataView& view, const PJ::EmbeddedViewHost& host,
    std::vector<PJ::EmbeddedViewFailure>& failures) {
  const auto request = view.sceneView(name);
  if (!request) {
    return;
  }
  const auto fail = [&failures, name](std::string kind, std::string topic, std::string dataset, std::string reason) {
    failures.push_back({std::string(name), {std::move(kind), std::move(topic), std::move(dataset), std::move(reason)}});
  };
  if (!*request) {
    const QString malformed = QString::fromStdString(view.raw().at(std::string(name)).at("scene_view").dump());
    if (frame->property(kSceneMalformedProp).toString() != malformed) {
      frame->setProperty(kSceneMalformedProp, malformed);
      fail({}, {}, {}, request->error());
    }
    return;
  }
  frame->setProperty(kSceneMalformedProp, QVariant());
  QWidget* embedded = frame->findChild<QWidget*>(kEmbeddedViewName, Qt::FindDirectChildrenOnly);
  const PJ::SceneView& wanted = **request;
  if (wanted.kind.empty()) {  // clearSceneView
    if (embedded != nullptr) {
      dropEmbeddedView(frame, embedded, host);
    }
    frame->setProperty(kSceneKindProp, QVariant());
    setSceneKeys(frame, kSceneDesiredProp, {});
    return;
  }

  const QString kind = QString::fromStdString(wanted.kind);
  SceneTopicKeys desired;
  for (const PJ::SceneTopic& entry : wanted.topics) {
    const SceneTopicKey key{QString::fromStdString(entry.dataset), QString::fromStdString(entry.topic)};
    if (!desired.contains(key)) {
      desired << key;
    }
  }
  const bool same_kind = frame->property(kSceneKindProp).toString() == kind;
  const SceneTopicKeys previous = sceneKeys(frame, kSceneDesiredProp);
  if (same_kind &&
      QSet<SceneTopicKey>(desired.begin(), desired.end()) == QSet<SceneTopicKey>(previous.begin(), previous.end())) {
    return;
  }
  frame->setProperty(kSceneKindProp, kind);
  setSceneKeys(frame, kSceneDesiredProp, desired);

  if (embedded != nullptr && !same_kind) {
    dropEmbeddedView(frame, embedded, host);
    embedded = nullptr;
  }
  if (embedded == nullptr) {
    embedded = host.create(kind, frame);
    if (embedded == nullptr) {
      fail(wanted.kind, {}, {}, "scene view kind '" + wanted.kind + "' is not available");
      return;
    }
    embedded->setObjectName(QLatin1String(kEmbeddedViewName));
    ensureFlushFrameLayout(frame)->addWidget(embedded);
  }

  SceneTopicKeys attached = sceneKeys(frame, kSceneAttachedProp);
  for (const auto& [dataset, topic] : attached) {
    if (!desired.contains({dataset, topic})) {
      host.detach(embedded, topic, dataset);
    }
  }
  attached.removeIf([&desired](const SceneTopicKey& key) { return !desired.contains(key); });
  for (const SceneTopicKey& key : desired) {
    if (attached.contains(key)) {
      continue;
    }
    const auto& [dataset, topic] = key;
    std::string error;
    if (host.attach(embedded, topic, dataset, &error)) {
      attached << key;
    } else {
      fail(
          wanted.kind, topic.toStdString(), dataset.toStdString(),
          error.empty() ? "could not attach topic '" + topic.toStdString() + "'" : error);
    }
  }
  setSceneKeys(frame, kSceneAttachedProp, attached);
}

}  // namespace

static void applyToWidget(
    QWidget* w, std::string_view name, const PJ::WidgetDataView& view, PJ::AppSession* session,
    PJ::CatalogModel* catalog, const PJ::EmbeddedViewHost* embedded_views,
    std::vector<PJ::EmbeddedViewFailure>& failures) {
  const QSignalBlocker blocker(w);

  // Generic properties (any widget). For a widget whose plain control was swapped for a styled replacement (see
  // widget_adapters), `enabled` is written to the hidden original and reaches the replacement through syncStyledWidget.
  // `visible` is redirected onto the original as a desired-visible the replacement derives from (a DualOptionsWidget's
  // visibility is the OR of its hidden radios) by redirectAdaptedVisibility; an un-adapted widget sets its own
  // visibility.
  if (auto v = view.enabled(name)) {
    w->setEnabled(*v);
  }
  if (auto v = view.visible(name)) {
    if (!redirectAdaptedVisibility(w, *v)) {
      w->setVisible(*v);
    }
  }

  // Field-validity indicator (any widget). The plugin owns the rule and pushes {valid, tooltip}; the host renders a
  // soft cue (the tooltip, plus an error outline on the field itself when invalid) without a per-field indicator
  // widget. Scoped by objectName so child widgets are unaffected; cleared when valid. The invalid cue is a Highlight
  // outline, not a fill: the field keeps its background and only its border recolours, so an empty or invalid input
  // reads as "needs attention" without a red wash.
  if (auto ok = view.fieldValid(name)) {
    if (auto tip = view.fieldValidTooltip(name)) {
      w->setToolTip(QString::fromStdString(*tip));
    }
    const QString sel = w->objectName().isEmpty() ? QString() : QStringLiteral("#%1").arg(w->objectName());
    if (*ok || sel.isEmpty()) {
      w->setStyleSheet(QString());
    } else {
      const auto fw_theme = theme::appTheme();
      w->setStyleSheet(
          sel + QStringLiteral(" { border: 1px solid %1; }")
                    .arg(
                        theme::interaction(theme::Variant::Highlight, theme::State::Nominal, fw_theme)
                            .name(QColor::HexArgb)));
    }
  }

  if (auto* le = qobject_cast<QLineEdit*>(w)) {
    if (auto v = view.text(name)) {
      // Not re-setting identical text keeps the caret in place: an editable field that refreshes on its own
      // onTextChanged would otherwise jump it to the end mid-typing.
      const QString t = QString::fromStdString(*v);
      if (le->text() != t) {
        le->setText(t);
      }
    }
    if (auto v = view.placeholder(name)) {
      le->setPlaceholderText(QString::fromStdString(*v));
    }
    if (auto v = view.readOnly(name)) {
      le->setReadOnly(*v);
    }
    return;
  }

  if (auto* browser = qobject_cast<QTextBrowser*>(w);
      browser != nullptr && browser->property(kMarkdownProperty).toBool()) {
    if (auto text = view.plainText(name)) {
      applyMarkdownText(browser, QString::fromStdString(*text), browser->property(kFollowTailProperty).toBool());
    }
    return;
  }

  if (auto* pte = qobject_cast<QPlainTextEdit*>(w)) {
    if (auto code = view.codeContent(name)) {
      // Code editors sit on the data backdrop in both themes, the surface the theme's syntax inks are tuned for. The
      // widget is tagged so the global stylesheet paints it; set once, then re-polished so the attribute selector
      // re-evaluates.
      if (!pte->property("_pj_code_editor").toBool()) {
        pte->setProperty("_pj_code_editor", true);
        pte->style()->unpolish(pte);
        pte->style()->polish(pte);
      }
      // The editor's immediate container pane is tagged too, so the area around the editor (assist dropdowns, labels)
      // shares the code surface. WA_StyledBackground lets the QSS background paint on a plain QWidget.
      if (auto* pane = pte->parentWidget(); pane != nullptr && !pane->property("_pj_code_editor_pane").toBool()) {
        pane->setProperty("_pj_code_editor_pane", true);
        pane->setAttribute(Qt::WA_StyledBackground, true);
        pane->style()->unpolish(pane);
        pane->style()->polish(pane);
      }
      // Updates only when the content differs, to preserve the cursor.
      QString new_text = QString::fromStdString(*code);
      if (pte->toPlainText() != new_text) {
        pte->setPlainText(new_text);
      }
      // The syntax highlighter is installed or swapped when the language changes.
      if (auto lang = view.codeLanguage(name)) {
        QString current = pte->property("_pj_code_lang").toString();
        QString requested = QString::fromStdString(*lang);
        if (current != requested) {
          pte->setProperty("_pj_code_lang", requested);
          if (auto* old = pte->document()->findChild<QSyntaxHighlighter*>()) {
            delete old;
          }
          if (*lang == "lua") {
            new PJ::LuaSyntaxHighlighter(pte->document());
          } else if (*lang == "python") {
            new PJ::PythonSyntaxHighlighter(pte->document());
          }
        }
      }
      // The caret goes where the plugin asked (just past an inserted completion), now that the new text is in place.
      if (auto cur = view.codeCursor(name)) {
        QTextCursor tc = pte->textCursor();
        tc.setPosition(qBound(0, *cur, static_cast<int>(pte->toPlainText().size())));
        pte->setTextCursor(tc);
      }
    } else if (auto pt = view.plainText(name)) {
      const QString new_text = QString::fromStdString(*pt);
      if (pte->property(kFollowTailProperty).toBool()) {
        applyFollowTailText(pte, new_text);
      } else {
        // Transcript semantics: setPlainText resets the viewport, which yanks a reader who was following the newest
        // lines. On an update of an already populated widget it sticks to the bottom when the reader was at the end,
        // else keeps their place (clamped). A first population keeps Qt's default (top), so document-style plain text
        // opens at the start.
        const bool had_content = !pte->document()->isEmpty();
        QScrollBar* sb = pte->verticalScrollBar();
        const bool at_bottom = sb->value() >= sb->maximum();
        const int old_value = sb->value();
        pte->setPlainText(new_text);
        if (had_content) {
          sb->setValue(at_bottom ? sb->maximum() : std::min(old_value, sb->maximum()));
        }
      }
    }
    if (auto v = view.readOnly(name)) {
      pte->setReadOnly(*v);
    }
    // With caret tracking on, connectWidgetSignals also wires cursorPositionChanged so the plugin sees caret moves, not
    // just edits.
    if (auto track = view.codeCaretTracking(name)) {
      pte->setProperty("_pj_caret_tracking", *track);
    }
    return;
  }

  if (auto* cb = qobject_cast<QComboBox*>(w)) {
    if (auto v = view.items(name)) {
      // Rebuilds only when the item set changed: for an editable combo (text and items share one diff key) an
      // unconditional clear() and add would wipe the line edit and bounce the caret to the end on every keystroke tick.
      QStringList incoming;
      incoming.reserve(static_cast<qsizetype>(v->size()));
      for (const auto& item : *v) {
        incoming << QString::fromStdString(item);
      }
      QStringList current;
      current.reserve(cb->count());
      for (int i = 0; i < cb->count(); ++i) {
        current << cb->itemText(i);
      }
      if (current != incoming) {
        const QString saved = cb->isEditable() ? cb->currentText() : QString();
        cb->clear();
        cb->addItems(incoming);
        if (cb->isEditable()) {
          cb->setCurrentText(saved);
        }
      }
    }
    if (auto v = view.currentIndex(name)) {
      cb->setCurrentIndex(*v);
    }
    // Editable combos carry free text (a server URI): the plugin's text() is reflected into the line edit, skipped when
    // identical to what the user just typed so the cursor is not reset mid-edit.
    if (cb->isEditable()) {
      if (auto v = view.text(name)) {
        const QString t = QString::fromStdString(*v);
        if (cb->currentText() != t) {
          cb->setCurrentText(t);
        }
      }
    }
    return;
  }

  if (auto* ck = qobject_cast<QCheckBox*>(w)) {
    if (auto v = view.checked(name)) {
      ck->setChecked(*v);
    }
    if (auto v = view.text(name)) {
      ck->setText(QString::fromStdString(*v));
    }
    // A styled replacement is kept in sync, and the checkbox is adapted now if it just became adaptable (its text
    // arrived through data).
    syncStyledWidget(ck);
    tryAdaptStyledWidget(ck);
    return;
  }

  if (auto* ts = qobject_cast<ToggleSwitch*>(w)) {
    if (auto v = view.checked(name)) {
      ts->setChecked(*v, /*animate=*/false);  // no animation on programmatic sync
    }
    return;
  }

  if (auto* rb = qobject_cast<QRadioButton*>(w)) {
    if (auto v = view.checked(name)) {
      rb->setChecked(*v);
    }
    // A styled replacement is kept in sync, and the group is adapted now if it just became adaptable (data selected an
    // option of a previously unselected group).
    syncStyledWidget(rb);
    tryAdaptStyledWidget(rb);
    return;
  }

  if (auto* sb = qobject_cast<QSpinBox*>(w)) {
    if (auto v = view.rangeMin(name)) {
      sb->setMinimum(*v);
    }
    if (auto v = view.rangeMax(name)) {
      sb->setMaximum(*v);
    }
    if (auto v = view.valueInt(name)) {
      sb->setValue(*v);
    }
    return;
  }

  if (auto* dsb = qobject_cast<QDoubleSpinBox*>(w)) {
    if (auto v = view.valueDouble(name)) {
      dsb->setValue(*v);
    }
    return;
  }

  if (auto* lw = qobject_cast<QListWidget*>(w)) {
    // Per-row delete affordance (setListItemsDeletable): the property drives the ListRowDeleteDelegate installed by
    // connectWidgetSignals. Toggling it after rows exist needs a relayout so the sizeHint, which reserves the icon
    // width, is re-queried.
    const bool deletable = view.listDeletable(name).value_or(false);
    if (lw->property("pj_deletable").toBool() != deletable) {
      lw->setProperty("pj_deletable", deletable);
      lw->doItemsLayout();
    }
    if (auto v = view.listItems(name)) {
      lw->clear();
      for (std::size_t i = 0; i < v->size(); ++i) {
        auto* item = new QListWidgetItem(QString::fromStdString((*v)[i]));
        // The delivered index, so itemDoubleClicked reports the plugin's index even when list sorting re-orders the
        // view (listItemPluginIndex).
        item->setData(kPluginRowRole, static_cast<int>(i));
        lw->addItem(item);
      }
    }
    if (auto v = view.listMultiSelect(name)) {
      // MultiSelection: each click toggles its row, so several rows can be picked with plain clicks, without a
      // modifier.
      lw->setSelectionMode(*v ? QAbstractItemView::MultiSelection : QAbstractItemView::SingleSelection);
    }
    if (auto v = view.selectedItems(name)) {
      std::set<std::string> selected(v->begin(), v->end());
      for (int i = 0; i < lw->count(); ++i) {
        auto* item = lw->item(i);
        item->setSelected(selected.count(item->text().toStdString()) > 0);
      }
    }
    // Items whose text is in the disabled set are greyed out (disabled and unselectable) but stay visible; the rest are
    // re-enabled. Runs after items and selection, so it tracks the latest contents.
    if (auto v = view.listDisabledItems(name)) {
      std::set<QString> disabled;
      for (const std::string& entry : *v) {
        disabled.insert(QString::fromStdString(entry));
      }
      for (int i = 0; i < lw->count(); ++i) {
        auto* item = lw->item(i);
        setItemEnabled(item, disabled.count(item->text()) == 0);
      }
    }
    // Empty-state overlay: a centered hint floating over the list viewport while it has no rows, hidden as items appear
    // (as the chart placeholder). Parented to the viewport so it tracks the content area.
    if (auto ph = view.listPlaceholder(name)) {
      auto* overlay = lw->viewport()->findChild<ChartPlaceholderOverlay*>(QString(), Qt::FindDirectChildrenOnly);
      if (overlay == nullptr) {
        overlay = new ChartPlaceholderOverlay(lw->viewport());
      }
      overlay->setText(QString::fromStdString(*ph));
      overlay->setVisible(lw->count() == 0);
      overlay->recenter();
      // Re-centered after the layout settles: on initial injection the viewport may still grow to its final height, and
      // no later resize event fires if the surrounding dialog was already sized, which left the hint stuck low.
      QTimer::singleShot(0, overlay, [overlay]() { overlay->recenter(); });
    } else if (
        auto* overlay = lw->viewport()->findChild<ChartPlaceholderOverlay*>(QString(), Qt::FindDirectChildrenOnly)) {
      // A payload that updates items without re-sending list_placeholder still recomputes the overlay: the SDK contract
      // is auto-hide as soon as data appears, not "hide only when the plugin repeats the key".
      overlay->setVisible(lw->count() == 0);
      overlay->recenter();
    }
    return;
  }

  if (auto* tw = qobject_cast<QTableWidget*>(w)) {
    // Per-row delete affordance (setListItemsDeletable), shared with QListWidget: the property drives the
    // ListRowDeleteDelegate installed by connectWidgetSignals, and a change relayouts so the delegate's sizeHint is
    // re-queried for existing rows.
    const bool deletable = view.listDeletable(name).value_or(false);
    if (tw->property("pj_deletable").toBool() != deletable) {
      tw->setProperty("pj_deletable", deletable);
      tw->doItemsLayout();
    }
    // The dialog protocol carries no cell-edit event (selection, double-click and radio only), so a plugin can never
    // read an edited cell back and an editable cell would silently discard the edit on accept. Every protocol table is
    // forced read-only, so no picker looks editable when it is not. Persistent and idempotent, so setting it on every
    // delivery is free. A future editable table would need a new protocol event and would opt out here.
    tw->setEditTriggers(QAbstractItemView::NoEditTriggers);
    // The radio column is read first: recordPluginKeyColumn needs it to pick the key column (radio columns carry no
    // item text), and the header sizing stretches the content column just after it.
    const std::optional<int> radio_col = view.tableRadioColumn(name);
    if (auto v = view.tableHeaders(name)) {
      QStringList hdr;
      for (const auto& h : *v) {
        hdr << QString::fromStdString(h);
      }
      // Re-setting labels reconfigures the header (not free): only when they changed.
      if (!tableMatchesHeaders(tw, hdr)) {
        tw->setColumnCount(static_cast<int>(hdr.size()));
        tw->setHorizontalHeaderLabels(hdr);
      }
    }
    // Header sizing runs on every delivery, not only when the header set changes: a leading radio marker means the next
    // column is the series name that should absorb the width, and that stretch must (re)apply once the radio column is
    // known even if the headers were stable. Idempotent; the one-time HeaderResizePolicy install inside stays guarded.
    installTreeLikeHeader(tw, radio_col.has_value() ? *radio_col + 1 : -1);
    bool rows_replaced = false;
    if (auto v = view.tableRows(name)) {
      applyTableRows(tw, *v, view.tableColumnValues(name));
      recordPluginKeyColumn(tw, radio_col.value_or(-1));
      // A full-rows resync resets the delta gate, so a producer whose seq counter restarted does not have its first
      // delta swallowed by a stale recorded seq.
      tw->setProperty("_pj_table_delta_seq", QVariant());
      rows_replaced = true;
    }
    // Data columns grow to fit their content the first time real rows land: installTreeLikeHeader runs before
    // applyTableRows, so its seed widths only saw the header labels and a column opened clipped to its title while its
    // cells were wider. Grow-only (never below the seeded default) and capped, applied once through the policy's
    // non-redistributing setter so it never fights a later user drag.
    if (rows_replaced && tw->rowCount() > 0 && tw->property("pjTreeLikeHeader").toBool() &&
        !tw->horizontalHeader()->isHidden() && !tw->property("pjDataColsContentFit").toBool()) {
      tw->setProperty("pjDataColsContentFit", true);
      auto* header = tw->horizontalHeader();
      auto* policy = PJ::HeaderResizePolicy::install(header, kNameColumn, 20);
      constexpr int kDataColumnMaxWidth = 320;
      // Cell text width plus left and right item padding; setSectionWidth still raises to the header label's own
      // minimum, so a short-content column never shrinks below its title. QTableView::sizeHintForColumn is protected,
      // so the width is measured directly; that also avoids QHeaderView::resizeSection's drag rebalance.
      constexpr int kCellPadding = 16;
      const QFontMetrics metrics(tw->font());
      for (int i = kNameColumn + 1; i < header->count(); ++i) {
        int content = 0;
        for (int r = 0; r < tw->rowCount(); ++r) {
          if (const QTableWidgetItem* item = tw->item(r, i)) {
            content = std::max(content, metrics.horizontalAdvance(item->text()));
          }
        }
        const int want = std::clamp(content + kCellPadding, header->sectionSize(i), kDataColumnMaxWidth);
        policy->setSectionWidth(i, want);
      }
    }
    // Batch deltas, seq-gated per widget: applied only when the seq differs from the last one applied here. A delivery
    // that also carries a full `rows` replace consumes the delta without applying it (rows wins). A delta that fails to
    // decode or to resolve against the table consumes nothing, so a corrected retransmission of the same seq still
    // applies.
    if (auto delta_seq = view.tableDeltaSeq(name)) {
      const QVariant last_seq = tw->property("_pj_table_delta_seq");
      if (!last_seq.isValid() || last_seq.toULongLong() != *delta_seq) {
        if (rows_replaced) {
          tw->setProperty("_pj_table_delta_seq", QVariant::fromValue<qulonglong>(*delta_seq));
        } else if (auto delta = view.tableDelta(name)) {
          if (applyTableDelta(tw, *delta)) {
            tw->setProperty("_pj_table_delta_seq", QVariant::fromValue<qulonglong>(*delta_seq));
          }
        }
      }
    }
    // Sort arrow for a table the plugin sorts (it re-emits rows already ordered and leaves Qt's sortingEnabled off, so
    // Qt never paints an arrow). Cosmetic only: a sorting-enabled QTableView turns the header's sortIndicatorChanged
    // into a real sortByColumn, so it stays blocked here and the plugin's row order is never re-sorted.
    if (const auto indicator = view.tableSortIndicator(name)) {
      auto* header = tw->horizontalHeader();
      const Qt::SortOrder order = indicator->second ? Qt::AscendingOrder : Qt::DescendingOrder;
      // The delivered state is remembered on the header: Qt's click handling flips the visible arrow before emitting
      // sectionClicked, so the header-click wiring (connectWidgetSignals) re-asserts it after a click the plugin
      // ignored; without it the arrow would lie until the next re-delivery.
      header->setProperty("pjSortIndicatorCol", indicator->first);
      header->setProperty("pjSortIndicatorAsc", indicator->second);
      // Skipped when unchanged, like every header aspect: the indicator rides along in every widget-data delivery
      // (streamed ticks included), and Qt repaints the section (re-measures it, with ResizeToContents) even when
      // nothing moved.
      if (!header->isSortIndicatorShown() || header->sortIndicatorSection() != indicator->first ||
          header->sortIndicatorOrder() != order) {
        const QSignalBlocker header_blocker(header);
        header->setSortIndicatorShown(true);
        header->setSortIndicator(indicator->first, order);
      }
    }
    // Every index-keyed aspect below arrives in plugin row order and is translated to the current (possibly
    // user-sorted) view order. The maps reflect the rows just applied and are built only when the delivery carries an
    // index-keyed aspect: a rows-only streaming tick skips them.
    const auto visible_rows = view.visibleRows(name);
    const auto disabled_rows = view.disabledRows(name);
    const auto selected_rows = view.selectedRows(name);
    const auto cell_tooltips = view.cellTooltips(name);
    std::vector<int> view_to_plugin;
    std::vector<int> plugin_to_view;
    if (radio_col || visible_rows || disabled_rows || selected_rows || cell_tooltips) {
      view_to_plugin = viewToPluginRowMap(tw);
      plugin_to_view = invertRowMap(view_to_plugin);
    }
    // Radio column: the designated column is rendered as an exclusive radio group and the checked row synced. The
    // radios are built unconditionally: a Modify flow delivers pre-populated rows on the very first apply, which runs
    // before connectWidgetSignals stashes the holder, and gating on the holder left the radio column empty and its
    // width mis-stretched (a Create flow's rows arrive by drop after wiring). The click callback resolves the holder
    // lazily, so clicks emit once it lands.
    if (radio_col) {
      const int checked_plugin_row = view.tableRadioCheckedRow(name).value_or(-1);
      const int checked_view_row =
          checked_plugin_row >= 0 && static_cast<std::size_t>(checked_plugin_row) < plugin_to_view.size()
              ? plugin_to_view[static_cast<std::size_t>(checked_plugin_row)]
              : -1;
      applyTableRadioColumn(tw, *radio_col, checked_view_row, [tw](int row) {
        if (auto* holder = static_cast<RadioEmitHolder*>(
                tw->findChild<QObject*>(u"pj_radio_emit_holder"_s, Qt::FindDirectChildrenOnly))) {
          holder->emit_row(row);
        }
      });
    }
    // Row visibility (live filtering): rows not in the visible set are hidden. Absent (clearVisibleRows gives nullopt)
    // means no change; an empty set hides all.
    if (visible_rows) {
      std::set<int> visible(visible_rows->begin(), visible_rows->end());
      for (int r = 0; r < tw->rowCount(); ++r) {
        tw->setRowHidden(r, !visible.contains(view_to_plugin[static_cast<std::size_t>(r)]));
      }
    }
    // Cell tooltips arrive as (plugin row, col, text): the row is translated to the current view order and the tooltip
    // set on the item. A delivery carrying cell_tooltips states the complete set, so every item tooltip is cleared
    // first, or a dropped tooltip would linger on a stale cell after an in-place row rewrite.
    if (cell_tooltips) {
      for (int r = 0; r < tw->rowCount(); ++r) {
        for (int c = 0; c < tw->columnCount(); ++c) {
          if (auto* item = tw->item(r, c)) {
            item->setToolTip(QString());
          }
        }
      }
      for (const auto& [plugin_row, col, tip] : *cell_tooltips) {
        if (plugin_row < 0 || static_cast<std::size_t>(plugin_row) >= plugin_to_view.size()) {
          continue;
        }
        const int view_row = plugin_to_view[static_cast<std::size_t>(plugin_row)];
        if (auto* item = tw->item(view_row, col)) {
          item->setToolTip(QString::fromStdString(tip));
        }
      }
    }
    // The rows the plugin selects, in view order: selected_items (text-keyed through tableRowKeyText, the key the
    // selection-changed emit uses, so sort-agnostic and fine with a leading radio column) wins over selected_rows.
    std::optional<std::set<int>> want;
    if (const auto keys = view.selectedItems(name)) {
      want = rowsKeyedBy(tw, *keys);
    } else if (selected_rows) {
      want = toViewRows(*selected_rows, plugin_to_view);
    }
    const std::set<int> locked = applyRowLocks(tw, disabled_rows, want, view_to_plugin);
    if (want) {
      // Re-applying the selection with selectRow() scrolls the view to the last selected row, so the table would jump
      // on every re-render that follows a user selection change (the common case, where the selection is already what
      // we want). It is skipped when it already matches; otherwise the scroll position is preserved, so a programmatic
      // update (deselect-all, filter) does not yank the viewport either. Locked rows are disabled, so Qt never lists
      // them as selected: they leave the comparison.
      std::set<int> free_want;
      std::set_difference(
          want->begin(), want->end(), locked.begin(), locked.end(), std::inserter(free_want, free_want.end()));
      std::set<int> have;
      for (const QModelIndex& idx : tw->selectionModel()->selectedRows()) {
        have.insert(idx.row());
      }
      if (free_want != have) {
        QScrollBar* vbar = tw->verticalScrollBar();
        const int scroll = vbar != nullptr ? vbar->value() : 0;
        tw->clearSelection();
        for (int r : free_want) {
          tw->selectRow(r);
        }
        if (vbar != nullptr) {
          vbar->setValue(scroll);
        }
      }
    }
    // Empty-state overlay: a centered hint over the table viewport while it has no rows, hidden as rows appear (as the
    // QListWidget placeholder). Parented to the viewport so it tracks the content area.
    if (auto ph = view.listPlaceholder(name)) {
      auto* overlay = tw->viewport()->findChild<ChartPlaceholderOverlay*>(QString(), Qt::FindDirectChildrenOnly);
      if (overlay == nullptr) {
        overlay = new ChartPlaceholderOverlay(tw->viewport());
      }
      overlay->setText(QString::fromStdString(*ph));
      overlay->setVisible(tw->rowCount() == 0);
      overlay->recenter();
      QTimer::singleShot(0, overlay, [overlay]() { overlay->recenter(); });
    }
    return;
  }

  if (auto* lbl = qobject_cast<QLabel*>(w)) {
    if (auto v = view.label(name)) {
      lbl->setText(QString::fromStdString(*v));
    }
    if (auto v = view.text(name)) {
      lbl->setText(QString::fromStdString(*v));
    }
    return;
  }

  if (auto* btn = qobject_cast<QPushButton*>(w)) {
    if (auto v = view.buttonText(name)) {
      btn->setText(QString::fromStdString(*v));
    }
    if (auto svg = view.buttonIconSvg(name)) {
      QByteArray svg_data = QByteArray::fromStdString(*svg);
      QSvgRenderer renderer(svg_data);
      if (renderer.isValid()) {
        int sz = btn->iconSize().height() > 0 ? btn->iconSize().height() : 16;
        QPixmap pix(sz, sz);
        pix.fill(Qt::transparent);
        QPainter painter(&pix);
        renderer.render(&painter);
        btn->setIcon(QIcon(pix));
      }
    }
    // Named icons: the plugin sends a semantic id (setButtonIconNamed) and the host resolves it from its themed icon
    // set; an unknown id leaves the icon untouched.
    if (auto icon_name = view.buttonIconName(name)) {
      const QString path = resolveNamedIconPath(*icon_name);
      if (!path.isEmpty()) {
        btn->setIcon(QIcon(loadSvg(path, currentTheme())));
      }
    }
    return;
  }

  if (auto* tw = qobject_cast<QTabWidget*>(w)) {
    // Tabs stretch across the full bar width. Needed for panels that set documentMode in their .ui, the only mode in
    // which the tab bar gets the full pane width, because QTabWidget::setDocumentMode() resets QTabBar::expanding to
    // false during the .ui load. Harmless for other tab widgets, whose bar stays at sizeHint.
    tw->tabBar()->setExpanding(true);
    if (tw->documentMode()) {
      // Document-mode bars paint a base line across the non-selected tabs (PE_FrameTabBarBase); the app's flat tab
      // styling has no pane frame for it to connect to, so it reads as a stray line.
      tw->tabBar()->setDrawBase(false);
    }
    if (auto v = view.tabIndex(name)) {
      tw->setCurrentIndex(*v);
    }
    return;
  }

  if (auto* dbb = qobject_cast<QDialogButtonBox*>(w)) {
    if (auto v = view.okEnabled(name)) {
      if (auto* ok = dbb->button(QDialogButtonBox::Ok)) {
        ok->setEnabled(*v);
      }
    }
    return;
  }

  if (auto* rs = qobject_cast<RangeSlider*>(w)) {
    // Bounds first: setRange resets the handle values, so the values sent in the same tick are applied afterwards. Both
    // ends in one call: an end set alone past the other one swaps with it. Unchanged bounds are skipped: the whole
    // rangeSlider entry rides every diff (values, bounds, span and markers share one key), so during a drag the same
    // bounds arrive every tick, and a diff without values (only markers moved) must not slam the handles to the
    // extremes. Ordered as setRange stores them, so an inverted pair is not a change on every diff.
    const auto [minimum, maximum] = std::minmax(
        {view.rangeSliderMin(name).value_or(rs->getMinimun()), view.rangeSliderMax(name).value_or(rs->getMaximun())});
    if (minimum != rs->getMinimun() || maximum != rs->getMaximun()) {
      rs->setRange(minimum, maximum);
    }
    if (auto v = view.rangeSliderLower(name)) {
      rs->setLowerValue(*v);
    }
    if (auto v = view.rangeSliderUpper(name)) {
      rs->setUpperValue(*v);
    }
    // Time labels: with a time span, each handle's offset from the start floats above it (always shown) and the
    // selected duration is a chip on the track. The track keeps the playback scrubber's 24px height; the labels add one
    // row above (minimumSizeHint), with no reserve below, so the widget grows to fit.
    if (auto span = view.rangeSliderTimeSpan(name)) {
      const std::int64_t min_ns = span->first;
      const std::int64_t max_ns = span->second;
      if (max_ns > min_ns) {
        const int slider_min = rs->getMinimun();
        const int slider_max = rs->getMaximun();
        rs->setShowHandleValueTooltip(false);
        rs->setFloatingLabelsVisible(true);
        rs->setMinimumHeight(rs->minimumSizeHint().height());
        rs->setLabelFormatter([min_ns, max_ns, slider_min, slider_max](double pos) -> QString {
          std::int64_t ns = sliderToNs(static_cast<int>(pos), slider_min, slider_max, min_ns, max_ns);
          return QString::fromStdString(formatDuration(ns - min_ns));
        });
        rs->setCenterLabelFormatter([min_ns, max_ns, slider_min, slider_max](double lo, double hi) -> QString {
          std::int64_t lo_ns = sliderToNs(static_cast<int>(lo), slider_min, slider_max, min_ns, max_ns);
          std::int64_t hi_ns = sliderToNs(static_cast<int>(hi), slider_min, slider_max, min_ns, max_ns);
          return QString::fromStdString(formatDuration(hi_ns - lo_ns));
        });
        rs->update();
      }
    }
    // Boundary markers (chunk lines, labels, in-range shading). nullopt means no change; an explicit empty list clears
    // them.
    if (auto markers = view.rangeSliderMarkers(name)) {
      std::vector<RangeSlider::Marker> out;
      out.reserve(markers->size());
      for (const auto& m : *markers) {
        out.push_back({m.start, m.end, QString::fromStdString(m.label)});
      }
      rs->setMarkers(std::move(out));
    }
    return;
  }

  if (auto* mt = qobject_cast<MarkerTimeline*>(w)) {
    // Bounds before marks: setRange clamps existing marks into the new domain.
    if (auto mn = view.markerTimelineMin(name)) {
      if (auto mx = view.markerTimelineMax(name)) {
        mt->setRange(*mn, *mx);
      }
    }
    if (auto span = view.markerTimelineTimeSpan(name)) {
      mt->setTimeSpan(span->first, span->second);
    }
    if (auto marks = view.markerTimelineMarks(name)) {
      QVector<MarkerTimeline::Mark> out;
      out.reserve(static_cast<int>(marks->size()));
      for (const TimelineMark& m : *marks) {
        out.push_back({m.id, m.region ? MarkerTimeline::Kind::kRegion : MarkerTimeline::Kind::kEvent, m.start, m.end});
      }
      // setMarks() is silent (owner-driven): no echo back as an edit.
      mt->setMarks(out);
    }
    return;
  }

  if (auto* dte = qobject_cast<QDateTimeEdit*>(w)) {
    // Range first: Qt clamps the value against the range in force when it lands.
    if (auto range = view.dateTimeRange(name)) {
      if (const QDateTime mn = QDateTime::fromString(QString::fromStdString(range->first), Qt::ISODate); mn.isValid()) {
        dte->setMinimumDateTime(mn);
      }
      if (const QDateTime mx = QDateTime::fromString(QString::fromStdString(range->second), Qt::ISODate);
          mx.isValid()) {
        dte->setMaximumDateTime(mx);
      }
    }
    if (auto iso = view.dateTime(name)) {
      if (const QDateTime dt = QDateTime::fromString(QString::fromStdString(*iso), Qt::ISODate); dt.isValid()) {
        dte->setDateTime(dt);
      }
    }
    return;
  }

  if (auto* drp = qobject_cast<DateRangePicker*>(w)) {
    if (auto iso = view.dateRangeEarliest(name)) {
      drp->setEarliestDate(QDate::fromString(QString::fromStdString(*iso), Qt::ISODate));
    }
    if (auto iso = view.dateRangeLatest(name)) {
      drp->setLatestDate(QDate::fromString(QString::fromStdString(*iso), Qt::ISODate));
    }
    return;
  }

  if (auto* frame = qobject_cast<QFrame*>(w)) {
    if (embedded_views != nullptr && *embedded_views) {
      applyEmbeddedView(frame, name, view, *embedded_views, failures);
    }
    auto series_data = view.chartSeries(name);
    auto markers_data = view.chartMarkers(name);
    auto zoom_enabled = view.chartZoomEnabled(name);
    auto auto_zoom = view.chartAutoZoom(name);
    auto chart_placeholder = view.chartPlaceholder(name);
    // chart_placeholder alone is honored too: a plugin may send the hint before, or without, any series, markers or
    // zoom keys; a placeholder-only payload constructs no chart widget, only the overlay below.
    if (series_data || markers_data || zoom_enabled || chart_placeholder) {
      // A frame carrying chart_markers renders through ChartPreviewWidget, the only chart that draws marker overlays;
      // otherwise the full PlotWidget is preferred when the session and catalog are available. The choice is sticky per
      // frame, so a tick without markers never swaps an existing chart's widget type.
      auto* existing_chart = frame->findChild<PJ::ChartPreviewWidget*>();
      const bool has_chart_data = series_data || markers_data || zoom_enabled;
      const bool use_plot_widget =
          frame->findChild<PJ::PlotWidget*>() != nullptr ||
          (existing_chart == nullptr && session != nullptr && catalog != nullptr && !markers_data);
      if (has_chart_data && use_plot_widget) {
        // The full PlotWidget (zoom, tracker, legend) with its right-click menu disabled: an embedded preview is not a
        // plot editor.
        auto* plot = frame->findChild<PJ::PlotWidget*>();
        if (!plot) {
          // Flush: breathing room comes from padding inside the chart (contentsMargins below), which the plot paints in
          // its own Data-surface background.
          auto* layout = ensureFlushFrameLayout(frame);
          plot = new PJ::PlotWidget(&session->sessionManager(), catalog, frame);
          plot->setContextMenuEnabled(false);
          // PlotWidgetBase starts with the grid disabled; shown so embedded previews match the native editor's gridded
          // look.
          plot->setGridVisible(true);
          // The canvas fills to the plot's top edge instead of reserving Qwt's top-axis-label margin.
          plot->setCanvasAlignedToScales(false);
          // QwtPlot lays its axes out inside contentsRect, so these margins are Data-toned internal padding, not a hole
          // onto the panel backdrop.
          if (auto* qwt = plot->findChild<QwtPlot*>()) {
            qwt->setContentsMargins(
                theme::space(theme::Space::Comfortable), theme::space(theme::Space::Comfortable),
                theme::space(theme::Space::Comfortable), theme::space(theme::Space::Comfortable));
          }
          layout->addWidget(plot);
        }
        if (series_data) {
          // Update strategy, as FilterEditorPanel's: curves are rebuilt only when the set of labels changes (the label
          // set is stored as a frame property to detect that); otherwise only the samples are updated and the plot
          // replotted, which preserves the user's zoom. zoomOut only on a rebuild (first paint or a new series set).
          QStringList new_labels;
          for (const auto& s : *series_data) {
            new_labels << QString::fromStdString(s.label);
          }
          const QString new_set_key = new_labels.join(QLatin1Char('|'));
          const QString old_set_key = frame->property("_chart_set_key").toString();
          const bool rebuilt = (new_set_key != old_set_key);

          if (rebuilt) {
            // The set changed: all curves are removed and re-created with empty samples.
            plot->removeAllCurves();
            for (const auto& s : *series_data) {
              QColor color;
              if (!s.color.empty()) {
                color = QColor(QString::fromStdString(s.color));
              }
              const QString label = QString::fromStdString(s.label);
              plot->PlotWidgetBase::addCurve(
                  label, new QwtPointSeriesData(), color.isValid() ? color : Qt::transparent, label);
            }
            frame->setProperty("_chart_set_key", new_set_key);
            // The user-zoom flag is reset, so autozoom applies to the new series set.
            frame->setProperty("_user_zoomed", false);
          }

          // Samples are updated on the existing curves.
          {
            const auto& curve_list = plot->curveList();
            auto curve_it = curve_list.begin();
            std::size_t i = 0;
            while (curve_it != curve_list.end() && i < series_data->size()) {
              const auto& s = (*series_data)[i];
              QVector<QPointF> pts;
              pts.reserve(static_cast<int>(s.points.size()));
              for (const auto& p : s.points) {
                pts.append(QPointF(p.first, p.second));
              }
              auto* pts_data = new QwtPointSeriesData();
              pts_data->setSamples(pts);
              curve_it->curve->setData(pts_data);
              ++curve_it;
              ++i;
            }
          }

          // The app's grid state, pushed by the host as a frame property, is re-applied on every update so it survives
          // a curve rebuild. Curve style and width are deliberately not pushed: a plugin preview has no originating
          // plot to mirror, so it keeps the PlotWidget default.
          if (frame->property("_pj_view_set").toBool()) {
            plot->setGridVisible(frame->property("_pj_view_grid").toBool());
          }

          // The per-series dashed pattern goes last: a dashed series is the faded "before" ghost (as FilterEditorPanel
          // and TransformEditorPanel show it), and applying it after the grid config makes it win over the curve's base
          // pen.
          {
            const auto& curve_list = plot->curveList();
            auto curve_it = curve_list.begin();
            std::size_t i = 0;
            while (curve_it != curve_list.end() && i < series_data->size()) {
              if (curve_it->curve != nullptr && (*series_data)[i].dashed) {
                QPen pen = curve_it->curve->pen();
                pen.setStyle(Qt::DashLine);
                curve_it->curve->setPen(pen);
              }
              ++curve_it;
              ++i;
            }
          }

          // viewResized is connected once, to detect a manual user zoom.
          if (!frame->property("_zoom_connected").toBool()) {
            QObject::connect(plot, &PJ::PlotWidgetBase::viewResized, frame, [frame](const QRectF& /*r*/) {
              frame->setProperty("_user_zoomed", true);
            });
            frame->setProperty("_zoom_connected", true);
          }

          // Replot, then auto-fit. An explicit AutoZoom flag from the plugin is honored (true: fit every update, as the
          // editor's AutoZoom box; false: keep the user's zoom but still fit once on a new series set); otherwise fit
          // until the user zooms manually.
          plot->replot();
          bool do_zoom;
          if (auto_zoom.has_value()) {
            do_zoom = rebuilt || *auto_zoom;
          } else {
            do_zoom = !frame->property("_user_zoomed").toBool();
          }
          if (do_zoom) {
            plot->zoomOut(false);
          }
        }
      } else if (has_chart_data) {
        // ChartPreviewWidget: no session or catalog available, or the frame carries chart_markers (the overlay only
        // this chart renders). Guarded by has_chart_data, so a placeholder-only payload never constructs a chart.
        auto* chart = existing_chart;
        if (!chart) {
          // Flush frame and Data-toned internal padding, as in the PlotWidget branch above.
          auto* layout = ensureFlushFrameLayout(frame);
          chart = new PJ::ChartPreviewWidget(frame);
          chart->setContentsMargins(
              theme::space(theme::Space::Comfortable), theme::space(theme::Space::Comfortable),
              theme::space(theme::Space::Comfortable), theme::space(theme::Space::Comfortable));
          layout->addWidget(chart);
        }
        if (series_data) {
          std::vector<PJ::ChartPreviewWidget::Series> chart_series;
          chart_series.reserve(series_data->size());
          for (const auto& s : *series_data) {
            chart_series.push_back({s.label, s.points, s.color});
          }
          chart->setSeries(chart_series);
        }
        if (markers_data) {
          std::vector<PJ::ChartPreviewWidget::Marker> chart_markers;
          chart_markers.reserve(markers_data->size());
          for (const auto& m : *markers_data) {
            chart_markers.push_back({m.kind, m.x0, m.x1, m.y0, m.y1, m.has_value, m.color, m.label});
          }
          chart->setMarkers(chart_markers);
        }
        if (zoom_enabled) {
          chart->setZoomEnabled(*zoom_enabled);
        }
      }

      // Placeholder overlay: a centered translucent hint shown while the chart has no series (a drop prompt). Created
      // lazily as a child of the frame; shown or hidden per the current data.
      if (chart_placeholder) {
        const bool has_data = series_data && !series_data->empty();
        const std::string& placeholder_text = *chart_placeholder;
        auto* overlay = frame->findChild<ChartPlaceholderOverlay*>(QString(), Qt::FindDirectChildrenOnly);
        if (overlay == nullptr) {
          overlay = new ChartPlaceholderOverlay(frame);
        }
        overlay->setMessage(QString::fromStdString(placeholder_text));
        overlay->setVisible(!has_data && !placeholder_text.empty());
      } else if (series_data) {
        // Series delivered without re-sending chart_placeholder: the existing overlay is recomputed, so it auto-hides
        // over fresh data and reappears if the series went empty (the SDK contract).
        if (auto* overlay = frame->findChild<ChartPlaceholderOverlay*>(QString(), Qt::FindDirectChildrenOnly)) {
          const bool has_data = !series_data->empty();
          overlay->setVisible(!has_data);
          if (!has_data) {
            overlay->recenter();
          }
        }
      }
    }
    return;
  }

  // Containers (QGroupBox, QWidget) take only the generic properties applied above; other widget types with data in the
  // view that are not handled here get a warning. Plain QWidget is matched by exact type (qobject_cast is satisfied by
  // any widget): a bare container pane taking generic show and hide is legitimate, an unhandled custom subclass is not.
  if (!qobject_cast<QGroupBox*>(w) && !qobject_cast<QSplitter*>(w) && w->metaObject() != &QWidget::staticMetaObject) {
    qWarning(
        "WidgetBinding: unsupported widget type '%s' for '%s'; "
        "see dialog-plugin-guide.md for supported types",
        w->metaObject()->className(), std::string(name).c_str());
  }
}

std::vector<EmbeddedViewFailure> applyWidgetData(
    QWidget* root, const PJ::WidgetDataView& view, PJ::AppSession* session, PJ::CatalogModel* catalog,
    const EmbeddedViewHost* embedded_views) {
  std::vector<EmbeddedViewFailure> failures;
  const std::vector<std::string> names = view.widgetNames();
  for (const auto& name : names) {
    auto* w = findNamedIn<QWidget*>(root, QString::fromStdString(name));
    if (!w) {
      continue;
    }
    applyToWidget(w, name, view, session, catalog, embedded_views, failures);
  }
  syncColumnSelectorTables(root, names);
  // The "pj_enable_when" / "pj_visible_when" rules are re-asserted: applyToWidget wraps every apply in a
  // QSignalBlocker, so a plugin-pushed combo index never fires the connected rule, and a plugin-pushed `enabled` or
  // `visible` on a rule-governed widget would fight it. After every data apply the rules win.
  refreshDeclarativeRules(root);
  // Styled-widget adaptation is not re-run on every data tick: it is structural (the widget tree is built once at
  // load), so the engines call adaptStyledWidgets once after loading the .ui, and applyToWidget adapts reactively per
  // widget (tryAdaptStyledWidget) for controls that only become adaptable after their first data.
  return failures;
}

static bool isInternalWidgetName(const QString& name) {
  return name.startsWith("qt_");
}

void connectWidgetSignals(QWidget* root, WidgetEventCallback callback) {
  using PJ::WidgetEventBuilder;

  // ChartPreviewWidget instances are unnamed children of their QFrame: their viewChanged is wired with the parent
  // frame's objectName as the event widget name. Must run after applyWidgetData(), so charts created by the first apply
  // are found.
  for (auto* chart : findAllIn<PJ::ChartPreviewWidget*>(root)) {
    auto* parent_frame = qobject_cast<QFrame*>(chart->parent());
    if (!parent_frame || parent_frame->objectName().isEmpty()) {
      continue;
    }
    std::string chart_name = parent_frame->objectName().toStdString();
    QObject::connect(
        chart, &PJ::ChartPreviewWidget::viewChanged, chart,
        [callback, chart_name](double x_min, double x_max, double y_min, double y_max) {
          callback(chart_name, WidgetEventBuilder::chartViewChanged(x_min, x_max, y_min, y_max));
        });
  }

  // Enter inside any text field triggers the panel's default button, as in a native dialog: panels are bare QWidgets,
  // so Qt's default-button auto-trigger (a QDialog feature) does not apply. Resolved once. click() is a no-op on a
  // disabled button, so a busy default is ignored, but it fires on a hidden one, so visibility is checked at Return
  // time.
  QPushButton* default_button = nullptr;
  for (auto* btn : findAllIn<QPushButton*>(root)) {
    if (btn->isDefault()) {
      default_button = btn;
      break;
    }
  }

  for (auto* w : findAllIn<QWidget*>(root)) {
    QString qname = w->objectName();
    if (qname.isEmpty() || isInternalWidgetName(qname) || insideEmbeddedView(w)) {
      continue;
    }
    std::string name = qname.toStdString();

    if (auto* le = qobject_cast<QLineEdit*>(w)) {
      QObject::connect(le, &QLineEdit::textChanged, le, [callback, name](const QString& text) {
        callback(name, WidgetEventBuilder::textChanged(text.toStdString()));
      });
      if (default_button != nullptr) {
        // Enter-to-default for hosts without native Return handling (docked panels in the QMainWindow). Inside a
        // QDialog, Qt already clicks the default button when a line edit ignores Return, and clicking here too would
        // double-fire it, so this connection stands down there.
        QObject::connect(le, &QLineEdit::returnPressed, default_button, [default_button]() {
          if (default_button->isVisible() && qobject_cast<QDialog*>(default_button->window()) == nullptr) {
            default_button->click();
          }
        });
      }
      continue;
    }
    if (auto* pte = qobject_cast<QPlainTextEdit*>(w)) {
      // Only code editors (marked by the _pj_code_lang property) are wired, not read-only plain text.
      if (pte->property("_pj_code_lang").isValid()) {
        // Caret-tracking editors (setCodeCaretTracking) emit code and caret offset on both edits and cursor moves, so
        // caret-aware completion reacts to the cursor even when the text did not change. Others fire on text changes
        // only and carry no caret, so an editor that merely validates code is not re-run on every cursor move.
        if (pte->property("_pj_caret_tracking").toBool()) {
          auto emit_code = [callback, name, pte]() {
            callback(
                name, WidgetEventBuilder::codeChanged(pte->toPlainText().toStdString(), pte->textCursor().position()));
          };
          QObject::connect(pte, &QPlainTextEdit::textChanged, pte, emit_code);
          QObject::connect(pte, &QPlainTextEdit::cursorPositionChanged, pte, emit_code);
        } else {
          QObject::connect(pte, &QPlainTextEdit::textChanged, pte, [callback, name, pte]() {
            callback(name, WidgetEventBuilder::codeChanged(pte->toPlainText().toStdString()));
          });
        }
      }
      continue;
    }
    if (auto* cb = qobject_cast<QComboBox*>(w)) {
      QObject::connect(cb, &QComboBox::currentIndexChanged, cb, [callback, name, cb](int index) {
        callback(name, WidgetEventBuilder::indexChanged(index, cb->currentText().toStdString()));
      });
      // Editable combos let the user type a free value (a server URI). currentIndexChanged alone never fires while
      // typing, and the typed dispatcher routes index events to onIndexChanged, so a plugin reading the value through
      // onTextChanged would never see it. editTextChanged fires for typing and for dropdown selection (selection
      // updates the line edit), so it is forwarded as text_changed. currentIndexChanged is kept for index-based
      // consumers.
      if (cb->isEditable()) {
        QObject::connect(cb, &QComboBox::editTextChanged, cb, [callback, name](const QString& text) {
          callback(name, WidgetEventBuilder::textChanged(text.toStdString()));
        });
      }
      continue;
    }
    if (auto* ck = qobject_cast<QCheckBox*>(w)) {
      QObject::connect(ck, &QCheckBox::toggled, ck, [callback, name](bool checked) {
        callback(name, WidgetEventBuilder::toggled(checked));
      });
      continue;
    }
    if (auto* ts = qobject_cast<ToggleSwitch*>(w)) {
      QObject::connect(ts, &ToggleSwitch::toggled, ts, [callback, name](bool checked) {
        callback(name, WidgetEventBuilder::toggled(checked));
      });
      continue;
    }
    if (auto* rb = qobject_cast<QRadioButton*>(w)) {
      QObject::connect(rb, &QRadioButton::toggled, rb, [callback, name](bool checked) {
        callback(name, WidgetEventBuilder::toggled(checked));
      });
      continue;
    }
    if (auto* sb = qobject_cast<QSpinBox*>(w)) {
      QObject::connect(sb, &QSpinBox::valueChanged, sb, [callback, name](int value) {
        callback(name, WidgetEventBuilder::valueChanged(value));
      });
      continue;
    }
    if (auto* dsb = qobject_cast<QDoubleSpinBox*>(w)) {
      QObject::connect(dsb, &QDoubleSpinBox::valueChanged, dsb, [callback, name](double value) {
        callback(name, WidgetEventBuilder::valueChanged(value));
      });
      continue;
    }
    if (auto* lw = qobject_cast<QListWidget*>(w)) {
      QObject::connect(lw, &QListWidget::itemSelectionChanged, lw, [callback, name, lw]() {
        std::vector<std::string> sel;
        for (auto* item : lw->selectedItems()) {
          sel.push_back(item->text().toStdString());
        }
        callback(name, WidgetEventBuilder::selectionChanged(sel));
      });
      QObject::connect(lw, &QListWidget::itemDoubleClicked, lw, [callback, name, lw](QListWidgetItem* item) {
        // The delivered-order index, not the (possibly sorted) view row.
        callback(name, WidgetEventBuilder::itemDoubleClicked(listItemPluginIndex(lw, item)));
      });
      // Per-row trash button: the delegate draws and handles it only when the list carries pj_deletable (set from
      // setListItemsDeletable), so it is inert on ordinary lists.
      lw->setItemDelegate(new ListRowDeleteDelegate(
          lw, [callback, name](int row) { callback(name, WidgetEventBuilder::itemDeleteRequested(row)); }));
      // Per-row context menu (kContextActionsProperty), opt-in: an absent or empty property means no menu and no policy
      // change. Right-click never collides with the trash delegate above, which consumes only Qt::LeftButton.
      if (auto actions = parseContextActions(lw->property(kContextActionsProperty).toString()); !actions.empty()) {
        lw->setContextMenuPolicy(Qt::CustomContextMenu);
        QObject::connect(
            lw, &QListWidget::customContextMenuRequested, lw,
            [callback, name, lw, actions = std::move(actions)](const QPoint& pos) {
              QListWidgetItem* item = lw->itemAt(pos);
              if (item == nullptr) {
                return;  // no row under the cursor: no menu
              }
              // The plugin's reply to the selection change below, or a panel tick during the menu's nested loop, can
              // apply new listItems, which rebuilds the list and deletes `item`. A persistent index goes invalid
              // instead of dangling, so the row is re-resolved through the model at every later step, never through the
              // pointer.
              const QPersistentModelIndex row_index = lw->indexFromItem(item);
              // Right-clicking a row outside the current selection targets just that row.
              if (!item->isSelected()) {
                lw->setCurrentItem(item);
              }
              item = nullptr;
              if (!row_index.isValid()) {
                return;  // the selection reply replaced the list: no row to act on
              }
              // Flat QPushButtons in QWidgetActions, the house pattern for a PJMenu
              // (CurveListPanel::onTreeContextMenu). QWidgetAction buttons do not dismiss the menu on click, so the
              // handler closes it and acts: the browser's popup returns at once, leaving nothing to read afterwards.
              auto* menu = new QMenu(lw);
              menu->setObjectName(u"PJMenu"_s);
              for (const auto& action : actions) {
                auto* button = new QPushButton(action.label, menu);
                button->setFlat(true);
                auto* widget_action = new QWidgetAction(menu);
                widget_action->setDefaultWidget(button);
                menu->addAction(widget_action);
                QObject::connect(
                    button, &QPushButton::clicked, menu, [menu, callback, name, lw, row_index, id = action.id]() {
                      menu->close();
                      // The list may have been rebuilt while the menu was open: the row is looked up through its
                      // persistent index, and a vanished one fires nothing.
                      QListWidgetItem* row = row_index.isValid() ? lw->itemFromIndex(row_index) : nullptr;
                      if (row != nullptr) {
                        callback(
                            name,
                            WidgetEventBuilder::itemContextAction(listItemPluginIndex(lw, row), id.toStdString()));
                      }
                    });
              }
              PJ::showOwnedMenu(menu, lw->viewport()->mapToGlobal(pos));
            });
      }
      continue;
    }
    if (auto* tw = qobject_cast<QTableWidget*>(w)) {
      QObject::connect(tw, &QTableWidget::itemSelectionChanged, tw, [callback, name, tw]() {
        // One entry per selected row, keyed by tableRowKeyText (a fixed column 0 does not work; see its comment), the
        // same key the selected_items apply path matches rows by, so both directions agree.
        std::vector<std::string> sel;
        std::vector<int> seen_rows;
        for (auto* item : tw->selectedItems()) {
          const int row = item->row();
          bool dup = false;
          for (int r : seen_rows) {
            if (r == row) {
              dup = true;
              break;
            }
          }
          if (dup) {
            continue;
          }
          seen_rows.push_back(row);
          if (auto key = tableRowKeyText(tw, row)) {
            sel.push_back(*key);
          }
        }
        callback(name, WidgetEventBuilder::selectionChanged(sel));
      });
      // Double-click on a row emits itemDoubleClicked(row), as QListWidget does, so a plugin can implement
      // double-click-to-use on a table. The plugin-order index is emitted, translated from the (possibly user-sorted)
      // view position.
      QObject::connect(tw, &QTableWidget::cellDoubleClicked, tw, [callback, name, tw](int row, int /*col*/) {
        callback(name, WidgetEventBuilder::itemDoubleClicked(viewRowToPluginRow(tw, row)));
      });
      // Per-row trash button, as QListWidget; the delegate is inert unless setListItemsDeletable enabled pj_deletable
      // on this table.
      tw->setItemDelegate(new ListRowDeleteDelegate(
          tw, [callback, name](int row) { callback(name, WidgetEventBuilder::itemDeleteRequested(row)); }));
      // Header click emits headerClicked(section), letting a plugin own its column sorting (it re-orders its row model
      // and re-emits, so index-based selection and visibility stay consistent). A plugin that does not override
      // onHeaderClicked returns false from the dispatch, the host skips the re-read, and the click is a no-op, so
      // wiring it unconditionally is safe.
      QObject::connect(tw->horizontalHeader(), &QHeaderView::sectionClicked, tw, [callback, name, tw](int section) {
        callback(name, WidgetEventBuilder::headerClicked(section));
        // Qt flipped the visible arrow to the clicked section before this signal, even with sorting off. For a
        // plugin-owned indicator the delivered state is the truth: if the callback re-delivered widget data,
        // applyToWidget just refreshed the properties; if the plugin ignored the click (or the re-delivery was diffed
        // away), they still hold the last delivered state. Re-asserting them keeps an ignored click from leaving the
        // header lying about the sort. Qt-sorted tables (sortingEnabled) own their arrow and are skipped.
        if (!tw->isSortingEnabled()) {
          auto* header = tw->horizontalHeader();
          const QVariant col = header->property("pjSortIndicatorCol");
          const QVariant asc = header->property("pjSortIndicatorAsc");
          if (col.isValid() && asc.isValid()) {
            const QSignalBlocker header_blocker(header);
            header->setSortIndicatorShown(true);
            header->setSortIndicator(col.toInt(), asc.toBool() ? Qt::AscendingOrder : Qt::DescendingOrder);
          }
        }
      });
      // The event callback is stashed so applyTableRadioColumn can wire radio cells (created lazily as rows arrive)
      // back to the dialog event stream. A clicked radio resolves to a view row; the plugin expects its own order.
      new RadioEmitHolder(tw, [callback, name, tw](int row) {
        callback(name, WidgetEventBuilder::tableRadioSelected(viewRowToPluginRow(tw, row)));
      });
      // Column-selector wiring: a table naming a sibling QListWidget in kColumnSelectorListProperty becomes a read-only
      // column mirror of that list. Selecting a list row highlights the matching table column (matched by header text),
      // and direct user selection on the table is disabled: the list is the only driver.
      if (const QString list_name = tw->property(kColumnSelectorListProperty).toString(); !list_name.isEmpty()) {
        if (auto* list = findNamedIn<QListWidget*>(root, list_name)) {
          tw->setSelectionBehavior(QAbstractItemView::SelectColumns);
          tw->setSelectionMode(QAbstractItemView::ExtendedSelection);
          tw->setFocusPolicy(Qt::NoFocus);
          tw->horizontalHeader()->setSectionsClickable(false);
          tw->verticalHeader()->setSectionsClickable(false);
          tw->viewport()->installEventFilter(new SelectionGestureBlocker(tw));
          // Live sync on user selection; the programmatic case is the post-apply pass in applyWidgetData
          // (syncColumnSelectorTables).
          QObject::connect(
              list, &QListWidget::itemSelectionChanged, tw, [list, tw]() { syncColumnSelectorTable(tw, list); });
        }
      }
      continue;
    }
    if (auto* btn = qobject_cast<QPushButton*>(w)) {
      // Buttons that belong to a QDialogButtonBox are skipped.
      if (qobject_cast<QDialogButtonBox*>(btn->parent())) {
        continue;
      }
      QObject::connect(
          btn, &QPushButton::clicked, btn, [callback, name]() { callback(name, WidgetEventBuilder::clicked()); });
      continue;
    }
    if (auto* tw = qobject_cast<QTabWidget*>(w)) {
      QObject::connect(tw, &QTabWidget::currentChanged, tw, [callback, name](int index) {
        callback(name, WidgetEventBuilder::tabChanged(index));
      });
      continue;
    }
    if (auto* rs = qobject_cast<RangeSlider*>(w)) {
      // Both handles' signals coalesce into one rangeChanged event carrying the current lower and upper, so dragging
      // either handle keeps the plugin in sync.
      auto emit_range = [callback, name, rs]() {
        callback(name, WidgetEventBuilder::rangeChanged(rs->getLowerValue(), rs->getUpperValue()));
      };
      QObject::connect(rs, &RangeSlider::lowerValueChanged, rs, [emit_range](int) { emit_range(); });
      QObject::connect(rs, &RangeSlider::upperValueChanged, rs, [emit_range](int) { emit_range(); });
      continue;
    }
    if (auto* mt = qobject_cast<MarkerTimeline*>(w)) {
      // A user drag, resize or delete republishes the whole mark set to the plugin.
      QObject::connect(mt, &MarkerTimeline::marksChanged, mt, [callback, name, mt]() {
        std::vector<TimelineMark> marks;
        marks.reserve(mt->marks().size());
        for (const MarkerTimeline::Mark& m : mt->marks()) {
          marks.push_back({m.id, m.kind == MarkerTimeline::Kind::kRegion, m.start, m.end});
        }
        callback(name, WidgetEventBuilder::markerTimelineChanged(marks));
      });
      continue;
    }
    if (auto* drp = qobject_cast<DateRangePicker*>(w)) {
      QObject::connect(drp, &DateRangePicker::filterChanged, drp, [callback, name](const RangeFilter& f) {
        // Date and time are combined into UTC ISO datetimes; an empty string is an unbounded side.
        std::string from_iso;
        std::string to_iso;
        if (f.date_from.has_value()) {
          from_iso =
              QDateTime(*f.date_from, f.from_time, QTimeZone(QTimeZone::UTC)).toString(Qt::ISODate).toStdString();
        }
        if (f.date_to.has_value()) {
          to_iso = QDateTime(*f.date_to, f.to_time, QTimeZone(QTimeZone::UTC)).toString(Qt::ISODate).toStdString();
        }
        callback(name, WidgetEventBuilder::dateRangeChanged(from_iso, to_iso));
      });
      continue;
    }
    if (auto* dte = qobject_cast<QDateTimeEdit*>(w)) {
      QObject::connect(dte, &QDateTimeEdit::dateTimeChanged, dte, [callback, name](const QDateTime& dt) {
        // Wall-clock local time, verbatim; fractional seconds only when the editor carries them, so whole-second events
        // stay bare.
        const Qt::DateFormat format = dt.time().msec() != 0 ? Qt::ISODateWithMs : Qt::ISODate;
        callback(name, WidgetEventBuilder::dateTimeChanged(dt.toString(format).toStdString()));
      });
      continue;
    }
  }
}

void installButtonShortcuts(QWidget* root, const PJ::WidgetDataView& view) {
  for (const auto& name : view.widgetNames()) {
    auto sc = view.shortcut(name);
    if (!sc) {
      continue;
    }
    auto* btn = findNamedIn<QPushButton*>(root, QString::fromStdString(name));
    if (!btn) {
      continue;
    }
    auto* shortcut = new QShortcut(QKeySequence(QString::fromStdString(*sc)), root);
    QObject::connect(shortcut, &QShortcut::activated, btn, &QPushButton::click);
  }
}

namespace {

// Opt-in .ui dynamic properties: "<comboObjectName>:<index>[,<index>...]" clauses joined by ';'. A rule holds when
// every clause's combo sits on one of that clause's indices.
constexpr const char* kEnableWhenProperty = "pj_enable_when";
constexpr const char* kVisibleWhenProperty = "pj_visible_when";

// The rules installed under one root, resolved once: refreshDeclarativeRules re-runs these closures instead of
// re-walking the tree and re-parsing every rule string on each data tick. Parented to the root so it dies with it, and
// found again by type: engines install on the loaded .ui root but refresh from the dialog that wraps it, and a refresh
// from any ancestor root reaches it.
class InstalledRules : public QObject {
  Q_OBJECT
 public:
  explicit InstalledRules(QWidget* root) : QObject(root) {}
  std::vector<std::function<void()>> reassert;
};

// One clause: the governing combo and the indices on which it holds. The combo is a QPointer because the rule outlives
// injected subtrees (a parser dialog swapped for another protocol's) in the root's cache.
struct ComboRule {
  QPointer<QComboBox> combo;
  QList<int> indices;
};

// Parses `property` off `w`. A clause that fails (no colon, unknown combo, no numeric index) invalidates the whole
// rule: it returns empty and the widget is left untouched.
std::vector<ComboRule> parseComboRules(QWidget* root, const QWidget* w, const char* property) {
  const QVariant rule = w->property(property);
  if (!rule.isValid()) {
    return {};
  }
  std::vector<ComboRule> rules;
  for (const QString& raw_clause : rule.toString().split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
    const QString clause = raw_clause.trimmed();
    const qsizetype colon = clause.indexOf(QLatin1Char(':'));
    if (colon <= 0) {
      return {};
    }
    auto* combo = findNamedIn<QComboBox*>(root, clause.left(colon).trimmed());
    if (combo == nullptr) {
      return {};
    }
    QList<int> indices;
    for (const QString& tok : clause.mid(colon + 1).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
      bool ok = false;
      const int idx = tok.trimmed().toInt(&ok);
      if (ok) {
        indices.push_back(idx);
      }
    }
    if (indices.isEmpty()) {
      return {};
    }
    rules.push_back(ComboRule{combo, std::move(indices)});
  }
  return rules;
}

bool comboRulesHold(const std::vector<ComboRule>& rules) {
  return std::all_of(rules.begin(), rules.end(), [](const ComboRule& rule) {
    return !rule.combo.isNull() && rule.indices.contains(rule.combo->currentIndex());
  });
}

// Shared walk of the "pj_enable_when" and "pj_visible_when" rules: `apply` is setEnabled for one, a redirected
// setVisible for the other.
void installComboRules(QWidget* root, InstalledRules& installed, const char* property, void (*apply)(QWidget*, bool)) {
  // findAllIn yields descendants only; a rule authored on the loaded root counts too.
  for (QWidget* w : QList<QWidget*>{root} + findAllIn<QWidget*>(root)) {
    if (insideEmbeddedView(w)) {
      continue;
    }
    const auto rules = parseComboRules(root, w, property);
    if (rules.empty()) {
      continue;
    }
    // The target is a QPointer for the same reason as the combos: a cached rule whose widget was deleted with a
    // replaced subtree must become a no-op.
    const auto reassert = [target = QPointer<QWidget>(w), rules, apply]() {
      if (!target.isNull()) {
        apply(target.data(), comboRulesHold(rules));
      }
    };
    // Any governing combo changing re-evaluates the whole rule (all clauses), not just the one that moved.
    for (const ComboRule& clause : rules) {
      QObject::connect(clause.combo, &QComboBox::currentIndexChanged, w, [reassert](int) { reassert(); });
    }
    reassert();  // initial state through the same predicate every re-assert uses
    installed.reassert.push_back(reassert);
  }
}

void setEnabledFromRule(QWidget* w, bool holds) {
  w->setEnabled(holds);
}

void setVisibleFromRule(QWidget* w, bool holds) {
  // A swapped checkbox or radio hides its adapter replacement, not the hidden original (redirectAdaptedVisibility); an
  // un-adapted widget just hides.
  if (!redirectAdaptedVisibility(w, holds)) {
    w->setVisible(holds);
  }
}

}  // namespace

void installDeclarativeRules(QWidget* root) {
  auto* installed = new InstalledRules(root);
  installComboRules(root, *installed, kEnableWhenProperty, setEnabledFromRule);
  installComboRules(root, *installed, kVisibleWhenProperty, setVisibleFromRule);
}

void refreshDeclarativeRules(QWidget* root) {
  for (InstalledRules* installed : root->findChildren<InstalledRules*>()) {
    for (const auto& reassert : installed->reassert) {
      reassert();
    }
  }
}

}  // namespace PJ

#include "widget_binding.moc"
