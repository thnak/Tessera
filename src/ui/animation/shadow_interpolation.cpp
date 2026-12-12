// SPDX-License-Identifier: MIT

#include "shadow_interpolation.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace tessera::ui::animation {

using tessera::detail::lower;
using tessera::detail::split_top_level;
using tessera::detail::trim;
namespace {

// Matches paint_shadow.hpp's kMaxBoxShadows: the paint pass honours no more layers than this, so a
// longer list is not worth interpolating past it.
constexpr std::size_t kMaxLayers = 4;

struct Layer {
    float offset_x = 0.0f;
    float offset_y = 0.0f;
    float blur = 0.0f;
    float spread = 0.0f;
    style::ColorRgba color{0.0f, 0.0f, 0.0f, 0.0f};
    bool inset = false;
};

// Splits at `separator` outside parentheses (a colour such as rgba(0, 0, 0, .2) has commas and
// spaces of its own).

bool is_length_token(std::string_view token) {
    const char c = token.front();
    return std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '+' || c == '.';
}

// A length in px, or a bare 0. Any other unit is outside what this interpolator resolves.
bool parse_px(std::string_view text, float& value) {
    std::string token = lower(text);
    bool has_unit = false;
    if (token.size() > 2 && token.compare(token.size() - 2, 2, "px") == 0) {
        token.resize(token.size() - 2);
        has_unit = true;
    }
    char* end = nullptr;
    const float parsed = std::strtof(token.c_str(), &end);
    if (token.empty() || end == nullptr || *end != '\0' || !std::isfinite(parsed) ||
        (!has_unit && parsed != 0.0f)) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_layer(std::string_view text, Layer& out, bool text_shadow) {
    float lengths[4] = {};
    int length_count = 0;
    bool have_color = false;
    out = Layer{};
    for (const std::string_view token : split_top_level(text, ' ')) {
        const std::string word = lower(token);
        if (word == "inset") {
            // `text-shadow` has no inset form, so the token makes the value a `box-shadow` one.
            if (text_shadow) {
                return false;
            }
            out.inset = true;
        } else if (is_length_token(token)) {
            if (length_count == 4 || !parse_px(token, lengths[length_count])) {
                return false;
            }
            ++length_count;
        } else {
            // `currentColor` resolves against the node's own `color`, which this string-level
            // sampler cannot see; leaving it to the discrete switch is the honest answer.
            const style::ColorParseResult parsed = style::parse_color(token);
            if (!parsed.ok || have_color) {
                return false;
            }
            have_color = true;
            out.color = parsed.color;
        }
    }
    if (length_count < 2 || !have_color) {
        return false;
    }
    // `text-shadow` is `[<color>? <x> <y> <blur>?]`: a fourth length is a spread, which it has no
    // grammar for.
    if (text_shadow && length_count > 3) {
        return false;
    }
    out.offset_x = lengths[0];
    out.offset_y = lengths[1];
    out.blur = length_count >= 3 ? lengths[2] : 0.0f;
    out.spread = length_count >= 4 ? lengths[3] : 0.0f;
    return out.blur >= 0.0f;
}

bool parse_list_into(std::string_view text, std::array<Layer, kMaxLayers>& out, std::size_t& count,
                     bool text_shadow) {
    count = 0;
    const std::string_view value = trim(text);
    if (value.empty()) {
        return false;
    }
    if (lower(value) == "none") {
        return true;
    }
    for (const std::string_view part : split_top_level(value, ',')) {
        Layer layer;
        if (count == kMaxLayers || !parse_layer(trim(part), layer, text_shadow)) {
            return false;
        }
        out[count++] = layer;
    }
    return count != 0;
}

float lerp(float from, float to, double t) {
    return static_cast<float>(from + (to - from) * t);
}

void format_length_into(std::string& out, float value) {
    if (std::abs(value) < 0.00005f) {
        value = 0.0f;
    }
    char buffer[48] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", static_cast<double>(value));
    std::size_t length = std::strlen(buffer);
    while (length > 0 && buffer[length - 1] == '0') {
        --length;
    }
    if (length > 0 && buffer[length - 1] == '.') {
        --length;
    }
    out.assign(buffer, length == 0 ? std::size_t{1} : length);
    if (length == 0) {
        out[0] = '0';
    }
    out += "px";
}

std::string& append_layer(std::string& text, const Layer& layer, bool text_shadow) {
    if (layer.inset) {
        text += "inset ";
    }
    std::string length;
    format_length_into(length, layer.offset_x);
    text += length;
    text += ' ';
    format_length_into(length, layer.offset_y);
    text += length;
    text += ' ';
    format_length_into(length, layer.blur);
    text += length;
    // `text-shadow` has no spread, so emitting one would produce a value its own parser rejects.
    if (!text_shadow) {
        text += ' ';
        format_length_into(length, layer.spread);
        text += length;
    }
    text += ' ';
    std::string color;
    style::format_color_into(color, layer.color);
    text += color;
    return text;
}

// The shared layer walk. `text_shadow` pins the two fields its grammar lacks (spread, inset) and
// formats without them, so one implementation serves both properties. The layer lists live in
// fixed arrays, so building the text allocates nothing; `out` is written only on success.
bool interpolate_shadow_list_into(std::string& out, std::string_view from, std::string_view to,
                                  double t, bool text_shadow) {
    std::array<Layer, kMaxLayers> lhs{};
    std::array<Layer, kMaxLayers> rhs{};
    std::size_t lhs_count = 0;
    std::size_t rhs_count = 0;
    if (!parse_list_into(from, lhs, lhs_count, text_shadow) ||
        !parse_list_into(to, rhs, rhs_count, text_shadow) || !std::isfinite(t)) {
        return false;
    }
    const std::size_t count = std::max(lhs_count, rhs_count);
    if (count == 0) {
        out.assign("none"); // none -> none
        return true;
    }
    out.clear();
    std::string& result = out;
    for (std::size_t index = 0; index < count; ++index) {
        // A missing layer is a transparent zero shadow that borrows its partner's `inset` flag.
        Layer a;
        Layer b;
        if (index < lhs_count) {
            a = lhs[index];
            b.inset = a.inset;
        }
        if (index < rhs_count) {
            b = rhs[index];
            if (index >= lhs_count) {
                a.inset = b.inset;
            }
        }
        if (a.inset != b.inset) {
            return false;
        }
        Layer layer;
        layer.inset = a.inset;
        layer.offset_x = lerp(a.offset_x, b.offset_x, t);
        layer.offset_y = lerp(a.offset_y, b.offset_y, t);
        layer.blur = std::max(0.0f, lerp(a.blur, b.blur, t));
        layer.spread = text_shadow ? 0.0f : lerp(a.spread, b.spread, t);
        layer.color = style::interpolate_color(a.color, b.color, static_cast<float>(t));
        if (!result.empty()) {
            result += ", ";
        }
        append_layer(result, layer, text_shadow);
    }
    return true;
}

std::optional<std::string> interpolate_shadow_list(std::string_view from, std::string_view to,
                                                   double t, bool text_shadow) {
    std::string result;
    if (!interpolate_shadow_list_into(result, from, to, t, text_shadow)) {
        return std::nullopt;
    }
    return result;
}

} // namespace

std::optional<std::string> interpolate_box_shadow(std::string_view from, std::string_view to,
                                                  double t) {
    return interpolate_shadow_list(from, to, t, false);
}

std::optional<std::string> interpolate_text_shadow(std::string_view from, std::string_view to,
                                                   double t) {
    return interpolate_shadow_list(from, to, t, true);
}

bool interpolate_box_shadow_into(std::string& out, std::string_view from, std::string_view to,
                                 double t) {
    return interpolate_shadow_list_into(out, from, to, t, false);
}

bool interpolate_text_shadow_into(std::string& out, std::string_view from, std::string_view to,
                                  double t) {
    return interpolate_shadow_list_into(out, from, to, t, true);
}

} // namespace tessera::ui::animation
