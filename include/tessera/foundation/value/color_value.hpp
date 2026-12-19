// SPDX-License-Identifier: MIT

#pragma once

#include <string>
#include <string_view>

namespace tessera::ui::style {

struct ColorRgba {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
    [[nodiscard]] bool operator==(const ColorRgba&) const = default;
};

struct ColorParseResult {
    ColorRgba color;
    bool ok = false;
};

std::string format_color(const ColorRgba& color);
// The retained form of `format_color`: the same text written into `out` in place (its buffer is
// reused), so a caller formatting into a retained declaration allocates nothing per sample.
void format_color_into(std::string& out, const ColorRgba& color);
ColorRgba interpolate_color(const ColorRgba& from, const ColorRgba& to, float t);

} // namespace tessera::ui::style
