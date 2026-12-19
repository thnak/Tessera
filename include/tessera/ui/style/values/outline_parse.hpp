// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/outline_values.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// `outline-color`: `currentColor` or any colour the colour parser accepts.
[[nodiscard]] bool is_outline_color(std::string_view text);

} // namespace tessera::ui::style
