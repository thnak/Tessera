// SPDX-License-Identifier: MIT
//
// Parsed box-shadow and text-shadow lists (ADR-085 slice 5). The same grammar the paint library
// uses, moved to the style library so prepare can type the value once; paint still owns the paint
// fallback for hand-built raw styles.

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/values/aggregate_parse.hpp"

#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::split_top_level;
using tessera::detail::trim;

bool parse_px(std::string_view text, float& value) {
    std::string token = lower(trim(text));
    bool has_unit = false;
    if (token.size() > 2 && token.substr(token.size() - 2) == "px") {
        token.resize(token.size() - 2);
        has_unit = true;
    } else if (!token.empty() && std::isalpha(static_cast<unsigned char>(token.back())) != 0) {
        return false;
    }
    if (token.empty()) {
        return false;
    }
    char* end = nullptr;
    const float parsed = std::strtof(token.c_str(), &end);
    if (end == nullptr || *end != '\0' || !std::isfinite(parsed)) {
        return false;
    }
    if (!has_unit && parsed != 0.0f) {
        return false;
    }
    value = parsed;
    return true;
}

bool is_length_token(std::string_view token) {
    if (token.empty()) {
        return false;
    }
    const char c = token.front();
    return std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '+' || c == '.';
}

bool parse_color_token(std::string_view token, ColorRgba& color, bool& current_color) {
    if (lower(token) == "currentcolor") {
        if (current_color) {
            return false;
        }
        current_color = true;
        return true;
    }
    if (current_color) {
        return false;
    }
    const ColorParseResult parsed = parse_color(token);
    if (!parsed.ok) {
        return false;
    }
    color = parsed.color;
    return true;
}

bool parse_box_one(std::string_view text, BoxShadowValue& out) {
    float lengths[4] = {};
    int length_count = 0;
    bool have_color = false;
    out = BoxShadowValue{};
    for (const std::string_view token : split_top_level(text, ' ')) {
        if (lower(token) == "inset") {
            out.inset = true;
        } else if (is_length_token(token)) {
            if (length_count == 4 || !parse_px(token, lengths[length_count])) {
                return false;
            }
            ++length_count;
        } else {
            if (have_color || !parse_color_token(token, out.color, out.current_color)) {
                return false;
            }
            have_color = true;
        }
    }
    if (length_count < 2) {
        return false;
    }
    out.offset_x = lengths[0];
    out.offset_y = lengths[1];
    out.blur = length_count >= 3 ? lengths[2] : 0.0f;
    out.spread = length_count >= 4 ? lengths[3] : 0.0f;
    if (out.blur < 0.0f) {
        return false;
    }
    if (!have_color) {
        out.current_color = true;
    }
    return true;
}

bool parse_text_one(std::string_view text, TextShadowValue& out) {
    float lengths[3] = {};
    int length_count = 0;
    bool have_color = false;
    out = TextShadowValue{};
    for (const std::string_view token : split_top_level(text, ' ')) {
        if (lower(token) == "inset") {
            return false;
        }
        if (is_length_token(token)) {
            if (length_count == 3 || !parse_px(token, lengths[length_count])) {
                return false;
            }
            ++length_count;
        } else {
            if (have_color || !parse_color_token(token, out.color, out.current_color)) {
                return false;
            }
            have_color = true;
        }
    }
    if (length_count < 2) {
        return false;
    }
    out.offset_x = lengths[0];
    out.offset_y = lengths[1];
    out.blur = length_count >= 3 ? lengths[2] : 0.0f;
    if (out.blur < 0.0f) {
        return false;
    }
    if (!have_color) {
        out.current_color = true;
    }
    return true;
}

} // namespace

std::optional<BoxShadowListValue> parse_box_shadow_list(std::string_view text) {
    const std::string_view trimmed = trim(text);
    if (trimmed.empty() || lower(trimmed) == "none") {
        return std::nullopt;
    }
    BoxShadowListValue list;
    for (const std::string_view entry : split_top_level(trimmed, ',')) {
        BoxShadowValue shadow;
        if (!parse_box_one(trim(entry), shadow)) {
            return std::nullopt;
        }
        if (list.count < kMaxTypedBoxShadows) {
            list.items[list.count++] = shadow;
        }
    }
    return list;
}

std::optional<TextShadowListValue> parse_text_shadow_list(std::string_view text) {
    const std::string_view trimmed = trim(text);
    if (trimmed.empty() || lower(trimmed) == "none") {
        return std::nullopt;
    }
    TextShadowListValue list;
    for (const std::string_view entry : split_top_level(trimmed, ',')) {
        TextShadowValue shadow;
        if (!parse_text_one(trim(entry), shadow)) {
            return std::nullopt;
        }
        if (list.count < kMaxTypedTextShadows) {
            list.items[list.count++] = shadow;
        }
    }
    return list;
}

} // namespace tessera::ui::style
