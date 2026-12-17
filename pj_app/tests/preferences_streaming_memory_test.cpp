// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0
//
// "Streaming memory" in Preferences reaches the running streams as soon as OK closes the dialog, and the next launch.

#include <gtest/gtest.h>

#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>

#include "MainWindow.h"
#include "PreferencesDialog.h"
#include "StreamingSourceManager.h"
#include "pj_widgets/IntScrubber.h"

using namespace Qt::StringLiterals;

namespace {

constexpr auto kKey = "Preferences::streaming_object_memory_mib";

// Opens Preferences, checks the shown value, sets another one and closes with OK or Cancel.
void editStreamingMemory(PJ::MainWindow& window, int shown, int wanted, bool accept) {
  QTimer::singleShot(0, &window, [&window, shown, wanted, accept] {
    auto* dialog = window.findChild<PJ::PreferencesDialog*>();
    ASSERT_NE(dialog, nullptr);
    auto* scrubber = dialog->findChild<PJ::IntScrubber*>(u"scrubberStreamingMemoryMiB"_s);
    EXPECT_EQ(scrubber->value(), shown);
    scrubber->setValue(wanted);
    accept ? dialog->accept() : dialog->reject();
  });
  QMetaObject::invokeMethod(&window, "onShowPreferencesDialog");
}

TEST(PreferencesStreamingMemoryTest, OkAppliesItToTheRunningManagerAndTheNextLaunch) {
  QSettings().remove(QLatin1StringView(kKey));
  QTemporaryDir extensions_dir;
  ASSERT_TRUE(extensions_dir.isValid());
  {
    PJ::MainWindow window(extensions_dir.path());
    auto* manager = window.findChild<PJ::StreamingSourceManager*>();
    ASSERT_NE(manager, nullptr);
    EXPECT_EQ(manager->objectMemoryBudgetForTests(), size_t{1} << 30);

    editStreamingMemory(window, 1024, 2048, /*accept=*/false);
    EXPECT_EQ(manager->objectMemoryBudgetForTests(), size_t{1} << 30);
    EXPECT_FALSE(QSettings().contains(QLatin1StringView(kKey)));

    editStreamingMemory(window, 1024, 2048, /*accept=*/true);
    EXPECT_EQ(manager->objectMemoryBudgetForTests(), size_t{2} << 30);

    // The value another instance stored is the one shown, and OK applies it here too.
    QSettings().setValue(QLatin1StringView(kKey), 512);
    editStreamingMemory(window, 512, 512, /*accept=*/true);
    EXPECT_EQ(manager->objectMemoryBudgetForTests(), size_t{512} << 20);
    QSettings().setValue(QLatin1StringView(kKey), 2048);
  }
  {
    PJ::MainWindow window(extensions_dir.path());
    EXPECT_EQ(window.findChild<PJ::StreamingSourceManager*>()->objectMemoryBudgetForTests(), size_t{2} << 30);
  }

  QSettings().setValue(QLatin1StringView(kKey), 0);
  EXPECT_EQ(PJ::StreamingSourceManager::loadObjectMemoryMiB(), PJ::StreamingSourceManager::kMinObjectMemoryMiB);
  QSettings().setValue(QLatin1StringView(kKey), u"plenty"_s);
  EXPECT_EQ(PJ::StreamingSourceManager::loadObjectMemoryMiB(), PJ::StreamingSourceManager::kDefaultObjectMemoryMiB);
  QSettings().remove(QLatin1StringView(kKey));
}

}  // namespace
