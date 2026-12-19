// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/backdrop_filter.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// Parses the `backdrop-filter` / `-webkit-backdrop-filter` grammar of glass-v1 section 2:
//
//     none | <filter-function>+
//     <filter-function> = blur(<length>) | saturate(<number>|<percent>)
//                       | brightness(<number>|<percent>) | contrast(<number>|<percent>)
//
// `<length>` accepts a bare number or a `px` suffix (the stylesheet engine's V1 length rule; `em`,
// `rem`, `vw` and percentages are invalid). A negative or non-finite blur length/number is invalid.
// Any other function (sepia, hue-rotate, drop-shadow, ...) is invalid: the caller reports
// `UnsupportedValue` and ignores the whole declaration (glass-v1 section 2), never half of it.
[[nodiscard]] BackdropFilterParseResult parse_backdrop_filter(std::string_view value);

} // namespace tessera::ui::style
