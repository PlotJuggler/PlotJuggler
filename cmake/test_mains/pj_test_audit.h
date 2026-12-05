// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <gtest/gtest.h>

#include <QByteArrayView>
#include <QMessageLogContext>
#include <QString>
#include <QtGlobal>
#include <cstdio>
#include <cstring>

namespace pj_test {

namespace detail {

inline QtMessageHandler& previousHandler() {
  static QtMessageHandler handler = nullptr;
  return handler;
}

inline void failOnAuditReport(QtMsgType type, const QMessageLogContext& context, const QString& message) {
  if (context.category != nullptr && std::strcmp(context.category, "pj.audit") == 0) {
    ADD_FAILURE() << "runtime audit: " << message.toStdString();
  }
  if (previousHandler() != nullptr) {
    previousHandler()(type, context, message);
  } else {
    std::fprintf(stderr, "%s\n", qPrintable(qFormatLogMessage(type, context, message)));
  }
}

}  // namespace detail

// The runtime audits (pj_app's RuntimeAudit.h) on in this test process, unless the caller set PJ_AUDIT; a report, on
// the "pj.audit" category, fails the running test (change the category in both places). Every main() that can build a
// MainWindow calls it before the QApplication.
inline void enableRuntimeAudits() {
  if (!qEnvironmentVariableIsSet("PJ_AUDIT")) {
    qputenv("PJ_AUDIT", "1");
  }
  detail::previousHandler() = qInstallMessageHandler(detail::failOnAuditReport);
}

}  // namespace pj_test
