// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include "RuntimeAudit.h"

#include <QDomDocument>
#include <QLoggingCategory>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <optional>
#include <tuple>
#include <vector>

#include "LayoutXml.h"

using namespace Qt::StringLiterals;

namespace PJ::audit {

namespace {

Q_LOGGING_CATEGORY(lcAudit, "pj.audit")

// A <data_processors> entry's identity: a filter by its output, the other kinds by owner and id.
QString processorIdentity(const QDomElement& entry) {
  return entry.tagName() + u'/' + entry.attribute(u"owner_plugin"_s) + u'/' + entry.attribute(u"id"_s) + u'/' +
         entry.attribute(u"output_name"_s);
}

// Whether two splitters' saved ratios are the same split. A restore meets a ratio to a whole pixel, so a window resized
// since the capture brings it back slightly off.
bool sameSplit(const QString& a, const QString& b) {
  constexpr double kRatioTolerance = 0.005;  // one pixel of a 200-pixel splitter, five of a 1000-pixel one
  const QStringList want = a.split(u';');
  const QStringList got = b.split(u';');
  return std::ranges::equal(want, got, [](const QString& x, const QString& y) {
    return std::abs(x.toDouble() - y.toDouble()) < kRatioTolerance;
  });
}

// Where the restore wrote into `got` defaults the history state left out of `want`: a plot whose requested view was
// degenerate saves no <range> and writes the one it computes once restored; a scene whose view was never built saves
// a bare element and writes its camera. The same meaning, as long as every saved attribute holds and the defaults
// bring back no curve. A splitter's ratios are made equal when they are the same split. Walks the two trees in step
// while they match.
void acceptWrittenDefaults(const QDomElement& want, QDomElement got) {
  if (want.tagName() != got.tagName()) {
    return;
  }
  if (want.tagName() == u"DockSplitter"_s && got.hasAttribute(u"sizes"_s) &&
      sameSplit(want.attribute(u"sizes"_s), got.attribute(u"sizes"_s))) {
    got.setAttribute(u"sizes"_s, want.attribute(u"sizes"_s));
  }
  if (want.tagName() == u"plot"_s && want.firstChildElement(u"range"_s).isNull()) {
    if (const QDomElement range = got.firstChildElement(u"range"_s); !range.isNull()) {
      got.removeChild(range);
    }
  }
  if (want.tagName() == u"scene3d"_s && want.firstChildElement().isNull() && !got.firstChildElement().isNull()) {
    const QDomNamedNodeMap attributes = want.attributes();
    for (int i = 0; i < attributes.size(); ++i) {
      const QDomAttr attribute = attributes.item(i).toAttr();
      if (got.attribute(attribute.name()) != attribute.value()) {
        return;
      }
    }
    if (got.elementsByTagName(u"curve"_s).isEmpty()) {
      got.parentNode().replaceChild(want.cloneNode(true), got);
    }
    return;
  }
  QDomElement got_child = got.firstChildElement();
  for (QDomElement want_child = want.firstChildElement(); !want_child.isNull() && !got_child.isNull();
       want_child = want_child.nextSiblingElement()) {
    const QDomElement next = got_child.nextSiblingElement();
    acceptWrittenDefaults(want_child, got_child);
    got_child = next;
  }
}

// The <data_processors> entries, in document order.
std::vector<QDomElement> processorEntries(const QDomDocument& doc) {
  std::vector<QDomElement> entries;
  for (QDomElement entry = doc.documentElement().firstChildElement(u"data_processors"_s).firstChildElement();
       !entry.isNull(); entry = entry.nextSiblingElement()) {
    entries.push_back(entry);
  }
  return entries;
}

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

std::pair<QByteArray, QByteArray> historyComparable(
    const QByteArray& target_xml, const QByteArray& restored_xml, const QByteArray& live_full_xml) {
  QDomDocument target;
  QDomDocument restored;
  if (!target.setContent(target_xml) || !restored.setContent(restored_xml)) {
    return {target_xml, restored_xml};
  }
  const auto elements = [](const QDomDocument& doc, const QString& tag) {
    std::vector<QDomElement> found;
    const QDomNodeList nodes = doc.elementsByTagName(tag);
    for (int i = 0; i < nodes.size(); ++i) {
      found.push_back(nodes.at(i).toElement());
    }
    return found;
  };
  for (QDomDocument* doc : {&target, &restored}) {
    for (QDomElement& index : elements(*doc, u"currentTabIndex"_s)) {
      index.parentNode().removeChild(index);
    }
  }
  QDomDocument live;
  if (live.setContent(live_full_xml)) {
    QSet<QString> exempt;
    for (const QDomElement& entry : processorEntries(live)) {
      if (entry.attribute(u"history_exempt"_s) == u"1"_s) {
        exempt.insert(processorIdentity(entry));
      }
    }
    for (QDomElement& entry : processorEntries(target)) {
      if (exempt.contains(processorIdentity(entry))) {
        entry.parentNode().removeChild(entry);
      }
    }
  }
  // The binder adds the source qualifiers once the curve binds: the same series by topic, field and dataset.
  const auto series = [](const std::optional<layout_xml::SeriesPath>& path) {
    return path ? std::optional(std::tuple(path->topic, path->field, path->dataset_id)) : std::nullopt;
  };
  const auto same_series = [&series](const QDomElement& a, const QDomElement& b) {
    return series(layout_xml::readTimeSeriesPath(a)) == series(layout_xml::readTimeSeriesPath(b)) &&
           series(layout_xml::readXyXPath(a)) == series(layout_xml::readXyXPath(b)) &&
           series(layout_xml::readXyYPath(a)) == series(layout_xml::readXyYPath(b));
  };
  const std::vector<QDomElement> bound = elements(restored, u"curve"_s);
  for (const QDomElement& pending : elements(target, u"curve"_s)) {
    if (pending.attribute(u"pending_intent"_s) != u"true"_s) {
      continue;
    }
    for (const QDomElement& curve : bound) {
      if (same_series(pending, curve) && !curve.hasAttribute(u"pending_intent"_s)) {
        curve.parentNode().replaceChild(pending.cloneNode(true), curve);
        break;
      }
    }
  }
  acceptWrittenDefaults(target.documentElement(), restored.documentElement());
  return {target.toByteArray(2), restored.toByteArray(2)};
}

}  // namespace PJ::audit
