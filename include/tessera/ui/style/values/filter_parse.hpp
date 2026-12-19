// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/filter_value.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// Parses the V1 `filter` grammar:
//
//     none | <filter-function>+
//     <filter-function> = blur(<length>) | drop-shadow(<color>? && <length>{2,3})
//                       | brightness(<amount>?) | contrast(<amount>?) | saturate(<amount>?)
//                       | grayscale(<amount>?) | sepia(<amount>?) | invert(<amount>?)
//                       | opacity(<amount>?) | hue-rotate(<angle>?)
//
// `<length>` is a bare number or `px`; a blur length may not be negative, offsets may. `<amount>`
// is a number or a percentage and may not be negative (the argument may be omitted: it is 1, so
// `grayscale()` is the full effect and only `brightness()`, `contrast()`, `saturate()` and
// `opacity()` are identities);
// grayscale, sepia, invert and opacity clamp above 1 (100%). `<angle>` is deg, grad, rad or turn,
// or a bare 0. These rules are measured in Chromium (tests/unit/filter_color_tests.cpp). A function
// that changes nothing (blur(0), brightness(1), grayscale(0), hue-rotate(360deg), a transparent
// unblurred shadow) is dropped. A list needing more than kMaxFilterOps renderer ops, `calc()` and
// any other function (url(), ...) make the whole declaration invalid, like `backdrop-filter`.
[[nodiscard]] FilterParseResult parse_filter(std::string_view value);

} // namespace tessera::ui::style
