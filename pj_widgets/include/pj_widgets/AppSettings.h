#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#include <QSettings>
#include <QString>
#include <QVariant>
#include <atomic>

namespace PJ {

// One long-lived default QSettings per thread. Constructing a QSettings costs 2-3 ms in the browser (the emscripten
// file system stats every candidate file); a constructed one reads from memory. It is not a value cache: every
// QSettings on a path shares Qt's in-process file state, so a write, remove or clear through any other QSettings on
// that file, on any thread, is visible here at once (tests/app_settings_test.cpp).
//
// The first call fixes the instance's format and path: in the browser it must come after BrowserPersistence switches
// the default format to its session IniFormat store (pj_app/src/main.cpp). Leaked on purpose, so thread exit and static
// destruction order cannot race it.
[[nodiscard]] inline QSettings& appSettings() {
#ifdef __EMSCRIPTEN__
  Q_ASSERT(QSettings::defaultFormat() == QSettings::IniFormat);
#endif
  thread_local QSettings* settings = new QSettings();
  return *settings;
}

// A default-QSettings value, for hot paths. The browser reads it through appSettings(). The desktop keeps a fresh
// QSettings per read: it is cheap there, and it re-reads the file, so a change saved by another running PlotJuggler
// still reaches this one.
[[nodiscard]] inline QVariant appSetting(const QString& key, const QVariant& fallback) {
#ifdef __EMSCRIPTEN__
  return appSettings().value(key, fallback);
#else
  return QSettings().value(key, fallback);
#endif
}

inline constexpr const char* kPrecisionSettingsKey = "Preferences::precision";

namespace detail {
inline std::atomic<int> value_precision{-1};  // -1: not read from the settings yet
}  // namespace detail

// Significant digits for value text (tracker, hover, curve list). Read from the settings once per process, then
// cached: a desktop read costs a fresh QSettings (about 17-28 µs), twice per tracker re-sample. Change it only through
// setValuePrecision(): a plain QSettings write, or one saved by another running PlotJuggler, reaches it at the next
// start.
[[nodiscard]] inline int valuePrecision() {
  int digits = detail::value_precision.load(std::memory_order_relaxed);
  if (digits < 0) {
    digits = appSetting(QString::fromLatin1(kPrecisionSettingsKey), 3).toInt();
    detail::value_precision.store(digits, std::memory_order_relaxed);
  }
  return digits;
}

// Saves the precision and updates the value valuePrecision() returns.
inline void setValuePrecision(int digits) {
  QSettings().setValue(QString::fromLatin1(kPrecisionSettingsKey), digits);
  detail::value_precision.store(digits, std::memory_order_relaxed);
}

}  // namespace PJ
