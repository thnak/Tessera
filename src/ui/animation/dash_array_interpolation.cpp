// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/svg_paint_values.hpp"
#include "tessera/ui/animation/dash_array_interpolation.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>

namespace tessera::ui::animation {
namespace {

bool append_entry(std::string& out, float value) {
    if (!std::isfinite(value)) {
        return false;
    }
    char buffer[48] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", static_cast<double>(value));
    std::string text(buffer);
    while (!text.empty() && text.back() == '0') {
        text.pop_back();
    }
    if (!text.empty() && text.back() == '.') {
        text.pop_back();
    }
    if (text.empty() || text == "-0") {
        text = "0";
    }
    if (!out.empty()) {
        out += ' ';
    }
    out += text;
    return true;
}

} // namespace

bool interpolate_dash_array_into(std::string& out, std::string_view from, std::string_view to,
                                 double t) {
    if (!std::isfinite(t)) {
        return false;
    }
    const auto lhs = style::stroke_dasharray_from_text(from);
    const auto rhs = style::stroke_dasharray_from_text(to);
    if (!lhs || !rhs) {
        return false;
    }
    if (lhs->count == 0 || rhs->count == 0) {
        if (lhs->count == 0 && rhs->count == 0) {
            out = "none";
            return true;
        }
        return false; // `none` to a list is discrete
    }
    // SVG 2 section 13.5.3: repeat the shorter list to the longer list's length.
    const std::size_t count = lhs->count > rhs->count ? lhs->count : rhs->count;
    out.clear();
    for (std::size_t i = 0; i < count; ++i) {
        const float a = lhs->lengths[i % lhs->count];
        const float b = rhs->lengths[i % rhs->count];
        if (!append_entry(out, static_cast<float>(a + (static_cast<double>(b) - a) * t))) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::ui::animation
