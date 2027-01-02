// SPDX-License-Identifier: MIT
//
// Text fallback interpolation for animation keyframe samples that remain untyped (ADR-085 slice
// 7f): registrations, colour/geometry/numeric helpers, and the interpolators built for text.

#include "clip_path_interpolation.hpp"
#include "gradient_interpolation.hpp"
#include "keyframe_text.hpp"
#include "layer_geometry_interpolation.hpp"
#include "shadow_interpolation.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/path_data_parse.hpp"
#include "tessera/ui/animation/dash_array_interpolation.hpp"
#include "tessera/ui/animation/path_data_interpolation.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "transform_interpolation.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>

namespace tessera::ui::animation {
namespace {

struct NumericValue {
    double value = 0.0;
    std::string unit;
    bool ok = false;
};

NumericValue parse_numeric(std::string_view value) {
    // strtod needs a terminated string; a stack copy keeps this off the heap for the usual short
    // values (a heap string per sampled property per tick was an allocation each frame, #701).
    value = tessera::detail::trim(value);
    char token[64];
    if (value.empty() || value.size() >= sizeof(token)) {
        return {};
    }
    std::copy(value.begin(), value.end(), token);
    token[value.size()] = '\0';
    char* end = nullptr;
    const double number = std::strtod(token, &end);
    if (end == nullptr || end == token || !std::isfinite(number)) {
        return {};
    }

    const std::string_view unit = tessera::detail::trim(std::string_view(end));
    for (const char c : unit) {
        if (std::isalpha(static_cast<unsigned char>(c)) == 0 && c != '%') {
            return {};
        }
    }
    return NumericValue{number, std::string(unit), true};
}

void format_number_into(std::string& out, double value) {
    if (std::abs(value) < 0.00005) {
        value = 0.0;
    }
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.4f", value);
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
}

// Whether `value` can be a colour: a function other than the colour ones (a `translateX(...)`) is
// not, and rejecting it here skips a parse that lowercases and copies the text twice per sampled
// property per tick (#701).
bool may_be_color(std::string_view value) {
    value = tessera::detail::trim(value);
    const std::size_t open = value.find('(');
    if (open == std::string_view::npos) {
        return true;
    }
    const std::string_view name = tessera::detail::trim(value.substr(0, open));
    // Every colour function `parse_color` accepts, including the modern spaces, so an
    // `oklch()`/`lab()`/`color()` keyframe reaches the colour interpolator instead of the
    // discrete text fallback (issue #1313).
    constexpr std::string_view kColorFunctions[] = {"rgb",   "rgba",  "hsl",        "hsla",
                                                    "hwb",   "lab",   "lch",        "oklab",
                                                    "oklch", "color", "light-dark", "color-mix"};
    for (const std::string_view candidate : kColorFunctions) {
        if (name.size() != candidate.size()) {
            continue;
        }
        bool same = true;
        for (std::size_t i = 0; i < name.size() && same; ++i) {
            same = std::tolower(static_cast<unsigned char>(name[i])) == candidate[i];
        }
        if (same) {
            return true;
        }
    }
    return false;
}

// The effective registration of a keyframe property, or null. The sheet's vector is small and a
// later registration wins, so the scan runs from the end (the same rule as the computed-value
// pass).
const style::PropertyRegistration*
find_registration(const std::vector<style::PropertyRegistration>* registrations,
                  std::string_view property) {
    if (registrations == nullptr) {
        return nullptr;
    }
    for (auto it = registrations->rbegin(); it != registrations->rend(); ++it) {
        if (it->name == property) {
            return &*it;
        }
    }
    return nullptr;
}

// Writes the interpolated value into `out` in place (its buffer is reused, so a retained sample
// slot pays no allocation), returning a reference to it. The special interpolators would each
// build their own string; the `_into` forms in their headers write here instead.
std::string& interpolate_value_into(std::string& out, std::string_view property,
                                    std::string_view from, std::string_view to, double t,
                                    const style::PropertyRegistration* registration) {
    // A non-universal `@property` registration owns the interpolation: a typed pair blends by
    // type, and a mismatched pair (a different union component, or a value the syntax rejects) is
    // discrete. The untyped heuristics below would otherwise guess from the text alone.
    if (registration != nullptr && !registration->universal) {
        if (style::interpolate_registered_value_into(out, *registration, from, to, t)) {
            return out;
        }
        out.assign(t < 0.5 ? from : to);
        return out;
    }
    if (property == "visibility" && t > 0.0 && t < 1.0 &&
        (tessera::detail::trim(from) == "visible" || tessera::detail::trim(to) == "visible")) {
        // CSS Transitions 2: a visibility interpolation stays visible for the whole run when
        // either end is visible, so a fade-out is seen before the element hides.
        out.assign("visible");
        return out;
    }
    if (property == "display" && t > 0.0 && t < 1.0) {
        // CSS Display 4: between `none` and another value, the other one holds for the whole run.
        const bool from_none = tessera::detail::trim(from) == "none";
        if (from_none != (tessera::detail::trim(to) == "none")) {
            out.assign(from_none ? to : from);
            return out;
        }
    }
    if (property == "box-shadow") {
        if (interpolate_box_shadow_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "text-shadow") {
        if (interpolate_text_shadow_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "clip-path") {
        if (interpolate_clip_path_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "transform") {
        if (interpolate_transform_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "d") {
        // CSS Masking 1 section 6.4: two path values interpolate only when their command lists
        // match. A mismatched pair is rejected by holding the `from` endpoint, never a 50 % flip;
        // the typed sampler reports the named diagnostic and both paths keep the same rule.
        const style::PathDataParseResult lhs = style::path_data_from_text(from);
        const style::PathDataParseResult rhs = style::path_data_from_text(to);
        if (lhs.ok() && rhs.ok()) {
            if (const auto mixed = interpolate_path_data_typed(lhs.value, rhs.value, t)) {
                format_path_data_typed_into(out, *mixed);
            } else {
                out.assign(tessera::detail::trim(from));
            }
            return out;
        }
    }
    if (property == "stroke-dasharray") {
        if (interpolate_dash_array_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "background-image") {
        if (interpolate_gradient_into(out, from, to, t)) {
            return out;
        }
    }
    if (property == "background-size" || property == "background-position") {
        if (interpolate_layer_length_list_into(out, from, to, t)) {
            return out;
        }
    }
    if (may_be_color(from) && may_be_color(to)) {
        const style::ColorParseResult from_color = style::parse_color(from);
        const style::ColorParseResult to_color = style::parse_color(to);
        if (from_color.ok && to_color.ok) {
            // CSS Color 4 section 12: the authored spaces choose the interpolation space (sRGB for
            // legacy colours, the shared modern space when both match, `oklab` otherwise), so an
            // `oklch()`-to-`oklch()` keyframe pair sweeps the shorter hue arc instead of blending
            // the resolved sRGB channels.
            const auto space = style::color_interpolation_space(from, to);
            const style::ColorRgba blended =
                space ? style::interpolate_color_in_space(from_color.color, to_color.color,
                                                          static_cast<float>(t), *space)
                      : style::interpolate_color(from_color.color, to_color.color,
                                                 static_cast<float>(t));
            style::format_color_into(out, blended);
            return out;
        }
    }

    const NumericValue lhs = parse_numeric(from);
    const NumericValue rhs = parse_numeric(to);
    if (lhs.ok && rhs.ok && lhs.unit == rhs.unit) {
        format_number_into(out, lhs.value + (rhs.value - lhs.value) * t);
        out += lhs.unit;
        return out;
    }
    out.assign(t < 0.5 ? from : to);
    return out;
}

} // namespace

const style::PropertyRegistration*
find_keyframe_registration(const std::vector<style::PropertyRegistration>* registrations,
                           std::string_view property) {
    return find_registration(registrations, property);
}

void format_keyframe_number_into(std::string& out, double value) {
    format_number_into(out, value);
}

bool interpolate_z_index_into(std::string& out, std::string_view from, std::string_view to,
                              double t, float& value) {
    const NumericValue lhs = parse_numeric(from);
    const NumericValue rhs = parse_numeric(to);
    if (!lhs.ok || !rhs.ok || !lhs.unit.empty() || !rhs.unit.empty()) {
        return false;
    }
    value = static_cast<float>(std::floor(lhs.value + (rhs.value - lhs.value) * t + 0.5));
    format_number_into(out, value);
    return true;
}

std::string& interpolate_keyframe_value_into(std::string& out, std::string_view property,
                                             std::string_view from, std::string_view to, double t,
                                             const style::PropertyRegistration* registration) {
    return interpolate_value_into(out, property, from, to, t, registration);
}

} // namespace tessera::ui::animation
