// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <QPointer>
#include <QTimer>
#include <QVector>
#include <QWidget>

#include "pj_base/types.hpp"

namespace Ui {
class PlotStatsPanel;
}

namespace PJ {

class CatalogModel;
class PlotWidget;
class SessionManager;

// Statistics table for the curves of one time-series plot: one row per curve, over either the plot's visible X range or
// the whole series. A plain QWidget that knows nothing about the window or dock holding it, so the host picks the
// presentation.
//
// Reads the datastore through computeCurveStats, not the plot's curve adapters: they serve only the visible window, so
// they cannot answer for the whole series.
class PlotStatsPanel : public QWidget {
  Q_OBJECT
 public:
  // `plot`, `session` and `catalog` must outlive the panel, except that `plot` may be destroyed first: the panel then
  // keeps its last table and stops refreshing.
  PlotStatsPanel(PlotWidget* plot, SessionManager* session, CatalogModel* catalog, QWidget* parent = nullptr);
  ~PlotStatsPanel() override;

  // Recomputes every row now.
  void refresh();

 protected:
  void showEvent(QShowEvent* event) override;
  // Shift + wheel over the table scrolls it sideways, whichever axis the platform reports the wheel on.
  bool eventFilter(QObject* watched, QEvent* event) override;

 private:
  // Refresh after `delay_ms`. Coalesces: a request does not postpone an already pending refresh, and a shorter delay
  // pulls it forward.
  void requestRefresh(int delay_ms);
  void onSamplesIngested(const QVector<PJ::TopicId>& ids);

  Ui::PlotStatsPanel* ui_;
  QPointer<PlotWidget> plot_;
  SessionManager* session_;
  CatalogModel* catalog_;
  QTimer refresh_timer_;
};

}  // namespace PJ
