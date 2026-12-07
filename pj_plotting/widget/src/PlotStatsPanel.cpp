// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "pj_plotting/PlotStatsPanel.h"

#include <qwt_plot_curve.h>
#include <qwt_text.h>

#include <QComboBox>
#include <QHeaderView>
#include <QPushButton>
#include <QRectF>
#include <QScrollBar>
#include <QShowEvent>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>
#include <vector>

#include "pj_plotting/CurveStats.h"
#include "pj_plotting/PlotWidget.h"
#include "pj_runtime/CatalogModel.h"
#include "pj_runtime/SessionManager.h"
#include "pj_runtime/agent_tools/series_stats.hpp"
#include "ui_PlotStatsPanel.h"

using namespace Qt::StringLiterals;

namespace PJ {
namespace {

enum Column { kName, kCount, kMin, kMax, kPeakToPeak, kAverage, kRms, kStddev, kMeanAbs, kAvgInterval, kColumnCount };

// Index of the "Whole series" entry in `comboRange`; entry 0 is "Visible range".
constexpr int kWholeSeriesIndex = 1;

constexpr int kViewChangeDelayMs = 100;
constexpr int kIngestDelayMs = 1000;
constexpr int kDefaultColumnWidth = 100;
constexpr int kNameColumnWidth = 240;

struct Row {
  QString name;
  bool hidden = false;
  // False when the curve has no datastore series to read (a placeholder, a vanished topic): shown as "no data".
  bool resolved = false;
  agent_tools::SeriesStats stats;
};

// One curve's statistics over the visible range [x0, x1] (display seconds) or the whole series.
Row readRow(
    const PlotWidgetBase::CurveInfo& info, SessionManager& session, const CatalogModel& catalog, bool whole_series,
    double x0, double x1) {
  Row row;
  row.name = info.curve != nullptr ? info.curve->title().text() : info.source_name;
  row.hidden = info.curve != nullptr && !info.curve->isVisible();

  const auto descriptor = catalog.curveDescriptor(info.source_name);
  if (!descriptor.has_value()) {
    return row;
  }
  const auto stats = computeCurveStats(
      session, *descriptor, whole_series ? CurveStatsRange::kWholeSeries : CurveStatsRange::kVisible, x0, x1);
  if (stats.has_value()) {
    row.stats = *stats;
    row.resolved = true;
  }
  return row;
}

QTableWidgetItem* makeItem(const QString& text) {
  auto* item = new QTableWidgetItem(text);
  item->setTextAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  return item;
}

QString number(double value) {
  return QString::number(value, 'g', 6);
}

}  // namespace

PlotStatsPanel::PlotStatsPanel(PlotWidget* plot, SessionManager* session, CatalogModel* catalog, QWidget* parent)
    : QWidget(parent), ui_(new Ui::PlotStatsPanel), plot_(plot), session_(session), catalog_(catalog) {
  ui_->setupUi(this);

  ui_->tableStats->setColumnCount(kColumnCount);
  ui_->tableStats->setHorizontalHeaderLabels(
      {tr("Series Name"), tr("Samples Count"), tr("Minimum"), tr("Maximum"), tr("Peak to Peak"), tr("Average"),
       tr("RMS"), tr("Std Dev"), tr("Mean Abs Value"), tr("Avg Interval")});
  ui_->tableStats->verticalHeader()->setVisible(false);
  // Interactive: the user drags the column borders. A refresh rewrites the rows only, so the widths stay.
  QHeaderView* header = ui_->tableStats->horizontalHeader();
  header->setSectionResizeMode(QHeaderView::Interactive);
  header->setStretchLastSection(false);
  header->setDefaultSectionSize(kDefaultColumnWidth);
  header->resizeSection(kName, kNameColumnWidth);
  ui_->tableStats->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
  ui_->tableStats->viewport()->installEventFilter(this);

  refresh_timer_.setSingleShot(true);
  connect(&refresh_timer_, &QTimer::timeout, this, &PlotStatsPanel::refresh);

  connect(ui_->comboRange, &QComboBox::currentIndexChanged, this, [this]() { refresh(); });
  connect(ui_->buttonClose, &QPushButton::clicked, this, [this]() { window()->close(); });

  if (plot != nullptr) {
    connect(plot, &PlotWidgetBase::curveListChanged, this, [this]() { requestRefresh(kViewChangeDelayMs); });
    connect(plot, &PlotWidget::curveVisibilityChanged, this, [this]() { requestRefresh(kViewChangeDelayMs); });
    // Reads the axis after the delay, not in the slot: the signal can fire before the axis map settles.
    connect(plot, &PlotWidget::visibleXRangeChanged, this, [this]() {
      if (ui_->comboRange->currentIndex() != kWholeSeriesIndex) {
        requestRefresh(kViewChangeDelayMs);
      }
    });
  }
  if (session_ != nullptr) {
    connect(session_, &SessionManager::samplesIngested, this, [this](const QVector<TopicId>& ids, bool) {
      onSamplesIngested(ids);
    });
    connect(session_, qOverload<>(&SessionManager::displayOffsetChanged), this, [this]() {
      requestRefresh(kViewChangeDelayMs);
    });
    connect(session_, qOverload<DatasetId>(&SessionManager::displayOffsetChanged), this, [this](DatasetId) {
      requestRefresh(kViewChangeDelayMs);
    });
  }
}

PlotStatsPanel::~PlotStatsPanel() {
  delete ui_;
}

void PlotStatsPanel::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  refresh();
}

bool PlotStatsPanel::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() == QEvent::Wheel && watched == ui_->tableStats->viewport()) {
    const auto* wheel = static_cast<QWheelEvent*>(event);
    if (wheel->modifiers().testFlag(Qt::ShiftModifier)) {
      // Some platforms already swap the axis under Shift (angleDelta().x()), others leave it on y().
      const QPoint delta = wheel->angleDelta();
      const int amount = delta.x() != 0 ? delta.x() : delta.y();
      QScrollBar* bar = ui_->tableStats->horizontalScrollBar();
      bar->setValue(bar->value() - amount);
      return true;
    }
  }
  return QWidget::eventFilter(watched, event);
}

void PlotStatsPanel::requestRefresh(int delay_ms) {
  if (refresh_timer_.isActive() && refresh_timer_.remainingTime() <= delay_ms) {
    return;
  }
  refresh_timer_.start(delay_ms);
}

void PlotStatsPanel::onSamplesIngested(const QVector<TopicId>& ids) {
  if (plot_.isNull() || catalog_ == nullptr) {
    return;
  }
  for (const auto& info : plot_->curveList()) {
    const auto descriptor = catalog_->curveDescriptor(info.source_name);
    if (descriptor.has_value() && ids.contains(descriptor->topic_id)) {
      requestRefresh(kIngestDelayMs);
      return;
    }
  }
}

void PlotStatsPanel::refresh() {
  if (plot_.isNull() || session_ == nullptr || catalog_ == nullptr) {
    return;
  }

  const bool whole_series = ui_->comboRange->currentIndex() == kWholeSeriesIndex;
  const QRectF view = plot_->currentBoundingRect();
  const double x0 = std::min(view.left(), view.right());
  const double x1 = std::max(view.left(), view.right());

  std::vector<Row> rows;
  for (const auto& info : plot_->curveList()) {
    rows.push_back(readRow(info, *session_, *catalog_, whole_series, x0, x1));
  }

  QTableWidget* table = ui_->tableStats;
  table->setRowCount(static_cast<int>(rows.size()));
  const QString none = QString::fromUtf8("\xE2\x80\x94");
  for (int index = 0; index < static_cast<int>(rows.size()); ++index) {
    const Row& row = rows[static_cast<std::size_t>(index)];
    const agent_tools::SeriesStats& stats = row.stats;

    table->setItem(index, kName, makeItem(row.hidden ? tr("%1 (hidden)").arg(row.name) : row.name));

    if (!row.resolved) {
      table->setItem(index, kCount, makeItem(tr("no data")));
      for (int column = kMin; column < kColumnCount; ++column) {
        table->setItem(index, column, makeItem(none));
      }
      continue;
    }

    table->setItem(index, kCount, makeItem(QString::number(stats.count)));
    // A series with no finite values, or with no sample in range, has no value statistics: a dash, never a fabricated
    // 0.
    const auto value_or_dash = [&](double value) { return stats.has_values ? number(value) : none; };
    table->setItem(index, kMin, makeItem(value_or_dash(stats.min)));
    table->setItem(index, kMax, makeItem(value_or_dash(stats.max)));
    table->setItem(index, kPeakToPeak, makeItem(value_or_dash(stats.peak_to_peak)));
    table->setItem(index, kAverage, makeItem(value_or_dash(stats.mean)));
    table->setItem(index, kRms, makeItem(value_or_dash(stats.rms)));
    table->setItem(index, kStddev, makeItem(value_or_dash(stats.stddev)));
    table->setItem(index, kMeanAbs, makeItem(value_or_dash(stats.mean_abs)));
    // Seconds; a single sample or one timestamp has no spacing.
    table->setItem(index, kAvgInterval, makeItem(stats.avg_interval_s > 0.0 ? number(stats.avg_interval_s) : none));
  }
}

}  // namespace PJ
