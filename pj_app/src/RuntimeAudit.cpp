// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "RuntimeAudit.h"

#include <QLoggingCategory>
#include <algorithm>

using namespace Qt::StringLiterals;

namespace PJ::audit {

namespace {
Q_LOGGING_CATEGORY(lcAudit, "pj.audit")
}  // namespace

bool enabled() {
  static const bool on = qEnvironmentVariable("PJ_AUDIT") == QLatin1String("1");
  return on;
}

void report(const QString& where, const QStringList& violations) {
  for (const QString& violation : violations) {
    qCCritical(lcAudit).noquote() << where << ":" << violation;
  }
}

QString firstDifference(const QByteArray& expected, const QByteArray& actual) {
  const QStringList was = QString::fromUtf8(expected).split(u'\n');
  const QStringList now = QString::fromUtf8(actual).split(u'\n');
  for (qsizetype i = 0; i < std::max(was.size(), now.size()); ++i) {
    if (was.value(i) != now.value(i)) {
      // Two lines of each side: an element that gained children differs first at its opening tag.
      const auto two = [i](const QStringList& lines) {
        return lines.value(i).trimmed() + u" "_s + lines.value(i + 1).trimmed();
      };
      return QStringLiteral("line %1, after: %2\n  was: %3\n  now: %4")
          .arg(i + 1)
          .arg(was.value(i - 1).trimmed(), two(was), two(now));
    }
  }
  return {};
}

}  // namespace PJ::audit
