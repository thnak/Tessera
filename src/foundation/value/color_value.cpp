// SPDX-License-Identifier: MIT

// The colour value's small, hot functions: the CSS text of a colour and the premultiplied blend the
// interpolators use. Parsing and colour science are in the style `color` area.

#include "tessera/foundation/value/color_value.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>

namespace tessera::ui::style {
namespace {

float clamp01(float value) {
    return std::clamp(value, 0.0f, 1.0f);
}

int channel_byte(float value) {
    return static_cast<int>(std::lround(clamp01(value) * 255.0f));
}

} // namespace

void format_color_into(std::string& out, const ColorRgba& color) {
    const int r = channel_byte(color.r);
    const int g = channel_byte(color.g);
    const int b = channel_byte(color.b);
    // A scratch alpha string: formatting the alpha into `out` first would put "0.5" where the
    // function name belongs, so the number goes into a stack token and is appended after.
    char alpha[32] = {};
    if (std::abs(color.a - 1.0f) >= 0.0005f) {
        std::snprintf(alpha, sizeof(alpha), "%.3f", clamp01(color.a));
        std::size_t length = std::strlen(alpha);
        while (length > 0 && alpha[length - 1] == '0') {
            --length;
        }
        if (length > 0 && alpha[length - 1] == '.') {
            --length;
        }
        alpha[length] = '\0';
    }
    out.clear();
    out += alpha[0] == '\0' ? "rgb(" : "rgba(";
    out += std::to_string(r);
    out += ", ";
    out += std::to_string(g);
    out += ", ";
    out += std::to_string(b);
    if (alpha[0] != '\0') {
        out += ", ";
        out += alpha;
    }
    out += ')';
}

std::string format_color(const ColorRgba& color) {
    std::string result;
    format_color_into(result, color);
    return result;
}

ColorRgba interpolate_color(const ColorRgba& from, const ColorRgba& to, float t) {
    const float clamped = clamp01(t);
    // CSS Color 4 interpolates with premultiplied alpha: `transparent` is rgba(0,0,0,0), and a
    // plain per-channel blend of it with white passes through dark grey (a segment fading in looked
    // like a shadow). Blend the premultiplied channels and the alpha, then divide the alpha back
    // out.
    const float alpha = from.a + (to.a - from.a) * clamped;
    if (alpha <= 0.0f) {
        return ColorRgba{to.r, to.g, to.b, 0.0f};
    }
    const auto blend = [&](float a, float b) {
        return (a * from.a + (b * to.a - a * from.a) * clamped) / alpha;
    };
    return ColorRgba{blend(from.r, to.r), blend(from.g, to.g), blend(from.b, to.b), alpha};
}

} // namespace tessera::ui::style
