// SPDX-License-Identifier: MPL-2.0
#pragma once

#include <QString>
#include <QTranslator>

class QCoreApplication;
class QSettings;

namespace PJ {

// Owns the startup translator for the entire UI lifetime. Construct after the
// settings backend is ready and before any window; destroy before the app.
// Changing the saved preference never retranslates an existing widget tree.
// The translator uninstalls itself on destruction.
class AppLanguage final {
 public:
  static inline const QString kPreferenceKey = QStringLiteral("Preferences::language");

  struct CliLanguageSelection {
    QString language;
    QString unsupported_value;
  };

  // True for zh_CN/zh-CN, zh_TW/zh-TW, and en_US/en-US.
  [[nodiscard]] static bool isSupportedLanguage(const QString& language);

  // Returns zh_CN for zh_CN/zh-CN, zh_TW for zh_TW/zh-TW, and en_US otherwise.
  [[nodiscard]] static QString normalizedLanguage(const QString& language);

  // A fresh profile keeps the English UI, independent of the OS locale.
  [[nodiscard]] static QString preferredLanguage(const QSettings& settings);

  // Resolves the session language from --language in `arguments` (or `settings` when absent) before
  // QCommandLineParser runs, so --help translates too. Leaves `unsupported_value` empty when valid or absent.
  [[nodiscard]] static CliLanguageSelection resolveCliLanguage(const QStringList& arguments, const QSettings& settings);

  explicit AppLanguage(QCoreApplication& app, const QString& language);

  AppLanguage(const AppLanguage&) = delete;
  AppLanguage& operator=(const AppLanguage&) = delete;

  [[nodiscard]] const QString& language() const {
    return language_;
  }
  [[nodiscard]] bool catalogLoaded() const {
    return catalog_loaded_;
  }

 private:
  QString language_;
  QTranslator translator_;
  bool catalog_loaded_ = false;
};

}  // namespace PJ
