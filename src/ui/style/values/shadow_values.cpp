// SPDX-License-Identifier: MIT
//
// Parsed box-shadow and text-shadow lists (ADR-085 slice 5). The same grammar the paint library
// uses, moved to the style library so prepare can type the value once; paint still owns the paint
// fallback for hand-built raw styles.

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/values/aggregate_parse.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::split_top_level;
using tessera::detail::trim;

bool parse_px(std::string_view text, float& value) {
    std::string token = lower(trim(text));
    bool has_unit = false;
    float scale = 1.0f;
    if (token.size() > 3 && token.substr(token.size() - 3) == "rem") {
        token.resize(token.size() - 3);
        has_unit = true;
        scale = 16.0f;
    } else if (token.size() > 2 && token.substr(token.size() - 2) == "px") {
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
    value = parsed * scale;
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

// The components of one shadow. Any CSS whitespace separates them and runs collapse: a `var()`
// fallback or a multi-line list leaves doubled spaces and newlines.
std::vector<std::string_view> shadow_tokens(std::string_view text) {
    std::vector<std::string_view> tokens;
    int depth = 0;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const bool end = i == text.size();
        if (!end && text[i] == '(') {
            ++depth;
        } else if (!end && text[i] == ')') {
            --depth;
        }
        if (end || (depth <= 0 && tessera::detail::is_css_whitespace(text[i]))) {
            if (i > start) {
                tokens.push_back(text.substr(start, i - start));
            }
            start = i + 1;
        }
    }
    return tokens;
}

// A layer that paints nothing: generated utility CSS pads every list with `0 0 #0000`.
template<typename Shadow> bool is_invisible(const Shadow& shadow) {
    return !shadow.current_color && shadow.color.a <= 0.0f;
}

// Keeps the first `Max` layers. A list that does not fit drops its invisible layers first, so the
// real shadows at its end are not the ones cut.
template<std::size_t Max, typename Shadow, typename List>
void store_shadows(std::vector<Shadow>& parsed, List& list) {
    if (parsed.size() > Max) {
        std::erase_if(parsed, [](const Shadow& shadow) { return is_invisible(shadow); });
    }
    for (const Shadow& shadow : parsed) {
        if (list.count < Max) {
            list.items[list.count++] = shadow;
        }
    }
}

bool parse_box_one(std::string_view text, BoxShadowValue& out) {
    float lengths[4] = {};
    int length_count = 0;
    bool have_color = false;
    out = BoxShadowValue{};
    for (const std::string_view token : shadow_tokens(text)) {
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
    for (const std::string_view token : shadow_tokens(text)) {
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
    std::vector<BoxShadowValue> parsed;
    for (const std::string_view entry : split_top_level(trimmed, ',')) {
        BoxShadowValue shadow;
        if (!parse_box_one(trim(entry), shadow)) {
            return std::nullopt;
        }
        parsed.push_back(shadow);
    }
    BoxShadowListValue list;
    store_shadows<kMaxTypedBoxShadows>(parsed, list);
    return list;
}

std::optional<TextShadowListValue> parse_text_shadow_list(std::string_view text) {
    const std::string_view trimmed = trim(text);
    if (trimmed.empty() || lower(trimmed) == "none") {
        return std::nullopt;
    }
    std::vector<TextShadowValue> parsed;
    for (const std::string_view entry : split_top_level(trimmed, ',')) {
        TextShadowValue shadow;
        if (!parse_text_one(trim(entry), shadow)) {
            return std::nullopt;
        }
        parsed.push_back(shadow);
    }
    TextShadowListValue list;
    store_shadows<kMaxTypedTextShadows>(parsed, list);
    return list;
}

} // namespace tessera::ui::style
