// SPDX-License-Identifier: MIT
//
// The CLDR plural-category subset the MessageFormat engine selects branches with (docs/design/
// message-format.md section 3). A table in code, so the engine needs no ICU data pack.

#pragma once

#include <cstdint>
#include <string_view>

namespace tessera::appfw {

enum class PluralCategory : std::uint8_t { Zero, One, Two, Few, Many, Other };

[[nodiscard]] std::string_view plural_category_name(PluralCategory category) noexcept;

// The category of `value` for the language of `locale` (`en`, `en_US` and `en-US` all use `en`).
// A language outside the table has only `other`, which is ICU's root rule: an unsupported locale
// degrades to a single form instead of guessing. A non-integral value counts as having visible
// fraction digits (CLDR `v != 0`).
[[nodiscard]] PluralCategory plural_category(std::string_view locale, double value,
                                             bool ordinal) noexcept;

} // namespace tessera::appfw
