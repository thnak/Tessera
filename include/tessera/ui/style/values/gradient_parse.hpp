// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/gradient.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

// Offsets follow CSS Images 3 section 3.4.3: a missing first/last position is 0/100 %, a missing
// middle one is spread evenly between its neighbours, and a position behind an earlier one is
// raised to it. A list with a px stop keeps its authored positions until
// `resolve_stop_positions` runs the same fix-up in fractions. A corner direction (`to top right`)
// resolves to the diagonal angle of a square box; CSS bends it with the box's aspect ratio, which
// this does not.
//
// `parse_gradient` accepts both shapes and both repeating forms. `parse_linear_gradient` is the
// linear-only entry point kept for callers that only ever want a linear ramp; it returns nullopt
// for a radial value. Both share one grammar implementation.
[[nodiscard]] std::optional<GradientValue> parse_gradient(std::string_view text);

[[nodiscard]] std::optional<LinearGradientValue> parse_linear_gradient(std::string_view text);

// True when `text` starts with a gradient function name this grammar knows (`linear-gradient(`,
// `radial-gradient(`, or either with the `repeating-` prefix), case-insensitively. The `background`
// shorthand uses it to tell a gradient layer from a colour without parsing twice.
[[nodiscard]] bool is_gradient_function(std::string_view text);

} // namespace tessera::ui::style
