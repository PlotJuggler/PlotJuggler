// SPDX-License-Identifier: MPL-2.0
#include "AppLanguage.h"

#include <QCoreApplication>
#include <QDebug>
#include <QSettings>
#include <QVariant>

using namespace Qt::StringLiterals;

namespace PJ {

bool AppLanguage::isSupportedLanguage(const QString& language) {
  return language == "zh_CN"_L1 || language == "zh-CN"_L1 || language == "zh_TW"_L1 || language == "zh-TW"_L1 ||
         language == "en_US"_L1 || language == "en-US"_L1;
}

QString AppLanguage::normalizedLanguage(const QString& language) {
  if (language == "zh_CN"_L1 || language == "zh-CN"_L1) {
    return u"zh_CN"_s;
  }
  if (language == "zh_TW"_L1 || language == "zh-TW"_L1) {
    return u"zh_TW"_s;
  }
  return u"en_US"_s;
}

QString AppLanguage::preferredLanguage(const QSettings& settings) {
  return normalizedLanguage(settings.value(kPreferenceKey, u"en_US"_s).toString());
}

AppLanguage::CliLanguageSelection AppLanguage::resolveCliLanguage(
    const QStringList& arguments, const QSettings& settings) {
  bool has_cli = false;
  QString requested;
  for (qsizetype i = 1; i < arguments.size(); ++i) {
    const QString& arg = arguments[i];
    if (arg == "--"_L1) {
      break;
    }
    if (arg == "--language"_L1) {
      if (i + 1 < arguments.size()) {
        requested = arguments[++i];
        has_cli = true;
      }
      continue;
    }
    if (arg.startsWith("--language="_L1)) {
      requested = arg.mid(11);
      has_cli = true;
    }
  }
  if (!has_cli) {
    return {preferredLanguage(settings), {}};
  }
  if (isSupportedLanguage(requested)) {
    return {normalizedLanguage(requested), {}};
  }
  return {u"en_US"_s, requested};
}

AppLanguage::AppLanguage(QCoreApplication& app, const QString& language) : language_(normalizedLanguage(language)) {
  if (language_ != "en_US"_L1) {
    catalog_loaded_ =
        translator_.load(u":/i18n/plotjuggler4_%1.qm"_s.arg(language_)) && app.installTranslator(&translator_);
    if (!catalog_loaded_) {
      qWarning("Chinese translation catalog is missing for '%s'; using English source text", qUtf8Printable(language_));
    }
  }
}

}  // namespace PJ

// The pinned Qt's qtbase_zh_CN and qtbase_zh_TW lack the current QFileDialog labels and
// file-icon keys. Extract them into the application catalog so the merged
// catalog covers them; drop an entry once Qt's own catalog carries it.
[[maybe_unused]] static const char* const kQtFileDialogKeys[] = {
    QT_TRANSLATE_NOOP("QFileDialog", "&Look in:"),
    QT_TRANSLATE_NOOP("QFileDialog", "Files of &type:"),
    QT_TRANSLATE_NOOP("QAbstractFileIconProvider", "Drive"),
    QT_TRANSLATE_NOOP("QAbstractFileIconProvider", "File"),
    QT_TRANSLATE_NOOP("QAbstractFileIconProvider", "Unknown"),
};
[[maybe_unused]] static const struct {
  const char* source;
  const char* comment;
} kQtFileIconProviderKeys[] = {
    QT_TRANSLATE_NOOP3("QAbstractFileIconProvider", "File Folder", "Match Windows Explorer"),
    QT_TRANSLATE_NOOP3("QAbstractFileIconProvider", "Folder", "All other platforms"),
    QT_TRANSLATE_NOOP3("QAbstractFileIconProvider", "Alias", "macOS Finder"),
    QT_TRANSLATE_NOOP3("QAbstractFileIconProvider", "Shortcut", "All other platforms"),
};
