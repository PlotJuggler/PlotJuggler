#pragma once
// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

// "Remove all Datasets" as a user runs it: the request, then an answer to the question it asks first.

#include <gtest/gtest.h>

#include <QString>
#include <QWidget>
#include <functional>

#include "event_pump_test_utils.h"
#include "modal_answerer.h"

namespace pj_app_test {

// Runs `request` (the Datasets menu's "Remove all Datasets", or trash with every dataset selected) and clicks
// `button` in the question it asks: "Remove all" removes everything, "Cancel" nothing. Expects exactly one question.
inline void answerRemoveAll(
    const std::function<void()>& request, const QString& button = QStringLiteral("Remove all")) {
  ModalAnswerer answerer;
  int questions = 0;
  answerer.next(messageBoxWithButton({QStringLiteral("Remove all")}), [&questions, &button](QWidget* box) {
    ++questions;
    clickMessageBoxButton(box, {button});
  });
  request();
  PJ::test::pumpUntil([&questions] { return questions > 0; });
  EXPECT_EQ(questions, 1) << "\"Remove all Datasets\" did not ask first";
}

}  // namespace pj_app_test
