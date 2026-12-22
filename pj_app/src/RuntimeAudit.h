#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QByteArray>
#include <QString>
#include <QStringList>
#include <utility>

namespace PJ::audit {

// Invariants checked inside the running app, at the points where they must hold, so every test and every QA session
// exercises them. On when PJ_AUDIT=1 at startup; compiled into every build, since every build and every QA session is
// Release. Each owner states its own invariant (StreamingSourceManager::pauseBufferViolations,
// CatalogModel::consistencyViolations); MainWindow::auditInvariants names the points and collects them.
[[nodiscard]] bool enabled();

// Logs each violation under the "pj.audit" category at critical level, prefixed with `where`. Every test main fails
// the running test on such a line (cmake/test_mains/pj_test_audit.h): change the category in both places.
void report(const QString& where, const QStringList& violations);

// Where two texts first differ, by line: the line number, the line before, and both versions. Empty when equal.
[[nodiscard]] QString firstDifference(const QByteArray& expected, const QByteArray& actual);

// The two layouts of an undo audit, `target_xml` the history state and `restored_xml` the capture after the restore,
// with what a restore changes by design made equal: the tab selected is not undo state (TabbedPlotWidget keeps the page
// the user is on); a derived entry whose live twin is history-exempt is kept over the snapshot's
// (DataProcessorService's history restore), and `live_full_xml`, the full capture after the restore, names those; a
// curve the snapshot holds pending binds once its data is there, since undo leaves data alone; a plot saved without a
// <range> (its view was degenerate) and a bare <scene3d> get theirs written once restored; a splitter's ratios may
// come back up to 0.005 off, since a restore meets them to a whole pixel. An unparsable layout comes back as it was.
[[nodiscard]] std::pair<QByteArray, QByteArray> historyComparable(
    const QByteArray& target_xml, const QByteArray& restored_xml, const QByteArray& live_full_xml);

}  // namespace PJ::audit
