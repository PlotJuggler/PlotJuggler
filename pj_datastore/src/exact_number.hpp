// Copyright 2026 Davide Faconti
// SPDX-License-Identifier: MPL-2.0

#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
#include <variant>

namespace PJ {

// A numeric scalar in the widest carrier of its kind; every source value is exact in it.
using ExactNumber = std::variant<int64_t, uint64_t, double>;

// `number` as T, or nullopt unless it converts exactly (no wrap, truncation or rounding).
template <typename T>
[[nodiscard]] std::optional<T> exactAs(const ExactNumber& number) {
  return std::visit(
      [](auto x) -> std::optional<T> {
        using S = decltype(x);
        if constexpr (std::is_integral_v<T> && std::is_integral_v<S>) {
          return std::in_range<T>(x) ? std::optional<T>(static_cast<T>(x)) : std::nullopt;
        } else if constexpr (std::is_integral_v<T>) {
          // hi = 2^digits (= max + 1), exact in double for every integer width.
          constexpr double hi = static_cast<double>(std::numeric_limits<T>::max() / 2 + 1) * 2.0;
          constexpr double lo = std::is_signed_v<T> ? -hi : 0.0;
          const bool ok = x >= lo && x < hi && x == std::trunc(x);  // false for NaN
          return ok ? std::optional<T>(static_cast<T>(x)) : std::nullopt;
        } else if constexpr (std::is_integral_v<S>) {
          const T rounded = static_cast<T>(x);
          const auto back = exactAs<S>(ExactNumber{static_cast<double>(rounded)});
          return back == x ? std::optional<T>(rounded) : std::nullopt;
        } else if constexpr (std::is_same_v<T, double>) {
          return x;
        } else {
          if (std::isnan(x) || std::isinf(x)) {
            return static_cast<T>(x);
          }
          if (std::fabs(x) > static_cast<double>(std::numeric_limits<T>::max())) {
            return std::nullopt;
          }
          const T narrowed = static_cast<T>(x);
          return static_cast<double>(narrowed) == x ? std::optional<T>(narrowed) : std::nullopt;
        }
      },
      number);
}

}  // namespace PJ
