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

namespace {

// One dash entry: a finite number with an optional `px` suffix. A leading `+` is accepted, as in
// `parse_stroke_width`.
bool parse_length_token(std::string_view token, float& out, bool allow_negative) {
    if (token.empty()) {
        return false;
    }
    if (token.front() == '+') {
        token.remove_prefix(1);
    }
    if (token.empty()) {
        return false;
    }
    double parsed = 0.0;
    const char* const first = token.data();
    const auto result = std::from_chars(first, first + token.size(), parsed);
    if (result.ec != std::errc{} || !std::isfinite(parsed)) {
        return false;
    }
    const std::size_t used = static_cast<std::size_t>(result.ptr - first);
    const std::string_view suffix(token.data() + used, token.size() - used);
    if (!suffix.empty() && suffix != "px") {
        return false;
    }
    const float value = static_cast<float>(parsed);
    if (!std::isfinite(value) || (!allow_negative && value < 0.0f)) {
        return false;
    }
    out = value;
    return true;
}

} // namespace

std::optional<float> stroke_dashoffset_from_text(std::string_view text) {
    float value = 0.0f;
    if (!parse_length_token(lower(trim(text)), value, true)) {
        return std::nullopt;
    }
    return value;
}

std::optional<SvgDashArray> stroke_dasharray_from_text(std::string_view text) {
    const std::string token = lower(trim(text));
    if (token.empty()) {
        return std::nullopt;
    }
    if (token == "none") {
        return SvgDashArray{};
    }
    SvgDashArray out;
    std::string_view rest(token);
    while (true) {
        while (!rest.empty() &&
               (rest.front() == ',' || rest.front() == ' ' || rest.front() == '\t' ||
                rest.front() == '\n' || rest.front() == '\r' || rest.front() == '\f')) {
            rest.remove_prefix(1);
        }
        if (rest.empty()) {
            break;
        }
        std::size_t end = 0;
        while (end < rest.size() && rest[end] != ',' && rest[end] != ' ' && rest[end] != '\t' &&
               rest[end] != '\n' && rest[end] != '\r' && rest[end] != '\f') {
            ++end;
        }
        float value = 0.0f;
        if (out.count >= kMaxSvgDashEntries ||
            !parse_length_token(rest.substr(0, end), value, false)) {
            return std::nullopt;
        }
        out.lengths[out.count++] = value;
        rest.remove_prefix(end);
    }
    if (out.count == 0) {
        return std::nullopt; // only separators
    }
    return out;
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
