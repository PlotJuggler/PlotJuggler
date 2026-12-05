#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QByteArray>
#include <QDomDocument>
#include <QString>
#include <QStringList>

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

// A <data_processors> entry's identity: a filter by its output, the other kinds by owner and id.
[[nodiscard]] QString processorIdentity(const QDomElement& entry);

// Sorts the layout's <data_processors> entries by identity. Plugin-created transforms save in an order a load or a
// restore can change (pj_runtime ARCHITECTURE, "Known gaps"); goes with that gap's fix.
void sortDataProcessors(QDomDocument& layout);

}  // namespace PJ::audit
