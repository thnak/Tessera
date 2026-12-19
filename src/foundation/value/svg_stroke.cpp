// SPDX-License-Identifier: MIT

// The `stroke-width` and `stroke-linecap` grammars the paint pass reads; colour validation is in
// the style `values` area.

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/svg_paint_values.hpp"

#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <system_error>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

} // namespace

std::optional<float> parse_stroke_width(std::string_view text) {
    std::string token = lower(trim(text));
    if (token.empty()) {
        return std::nullopt;
    }
    if (token.front() == '+') {
        token.erase(token.begin());
    }
    if (token.empty()) {
        return std::nullopt;
    }
    double parsed = 0.0;
    const char* const first = token.data();
    const auto result = std::from_chars(first, first + token.size(), parsed);
    if (result.ec != std::errc{} || !std::isfinite(parsed)) {
        return std::nullopt;
    }
    const std::size_t used = static_cast<std::size_t>(result.ptr - first);
    const std::string_view suffix(token.data() + used, token.size() - used);
    if (!suffix.empty() && suffix != "px") {
        return std::nullopt;
    }
    const float value = static_cast<float>(parsed);
    if (!std::isfinite(value) || value < 0.0f) {
        return std::nullopt;
    }
    return value;
}

std::optional<SvgStrokeLineCap> parse_stroke_linecap(std::string_view text) {
    const std::string token = lower(trim(text));
    if (token == "butt") {
        return SvgStrokeLineCap::butt;
    }
    if (token == "round") {
        return SvgStrokeLineCap::round;
    }
    if (token == "square") {
        return SvgStrokeLineCap::square;
    }
    return std::nullopt;
}

} // namespace tessera::ui::style
