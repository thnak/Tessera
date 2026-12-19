// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/clip_path_values.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// Parses the CSS `clip-path` basic-shape subset without a reference box: shapes keep their
// lengths and percentages; `none` is `Kind::None`; `url()`/`path()` set `unsupported`; malformed
// input sets `invalid`.
[[nodiscard]] ClipPathValueResult parse_clip_path_value(std::string_view value);

// True when `value` is a basic shape interpolable with the typed interpolator (a non-none shape,
// and for a polygon within the fixed vertex bound).
[[nodiscard]] bool clip_path_value_interpolable(const ClipPathValue& value) noexcept;

} // namespace tessera::ui::style
