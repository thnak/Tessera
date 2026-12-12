// SPDX-License-Identifier: MIT
//
// Typed interpolation of registered `@property` custom properties (stylesheet-v1 section 10). The
// animation sampler calls this for a non-universal registration; the computed-value pass already
// guaranteed that stored values are canonical, so the pair is both syntax-checked here (a keyframe
// may still carry an invalid value) and serialized through the same canonical form.

#include "property_syntax.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/property_registration.hpp"

#include <cmath>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {

namespace {

using detail::PropertySyntax;
using detail::SyntaxComponent;
using tessera::detail::lower;
using tessera::detail::trim;

struct NumberWithUnit {
    double number = 0.0;
    std::string unit;
};

std::optional<NumberWithUnit> parse_number_and_unit(std::string_view text) {
    text = trim(text);
    if (text.empty()) {
        return std::nullopt;
    }
    const std::string owned(text);
    char* end = nullptr;
    const double number = std::strtod(owned.c_str(), &end);
    if (end == owned.c_str() || !std::isfinite(number)) {
        return std::nullopt;
    }
    return NumberWithUnit{number, lower(std::string_view(end))};
}

bool is_numeric_type(std::string_view type) {
    return type == "length" || type == "number" || type == "percentage" || type == "angle" ||
           type == "time" || type == "resolution" || type == "integer";
}

// A unitless zero is a length (and an angle/time/resolution) as far as interpolation is concerned:
// `0` to `10px` blends instead of flipping. Two different real units stay discrete until
// `calc()` interpolation exists.
std::optional<std::string> interpolate_numeric(const SyntaxComponent& component,
                                               std::string_view from, std::string_view to,
                                               double t) {
    const std::optional<NumberWithUnit> lhs = parse_number_and_unit(from);
    const std::optional<NumberWithUnit> rhs = parse_number_and_unit(to);
    if (!lhs || !rhs) {
        return std::nullopt;
    }
    std::string unit = lhs->unit;
    if (unit != rhs->unit) {
        if (unit.empty() && lhs->number == 0.0) {
            unit = rhs->unit;
        } else if (rhs->unit.empty() && rhs->number == 0.0) {
            unit = lhs->unit;
        } else {
            return std::nullopt;
        }
    }
    double value = lhs->number + (rhs->number - lhs->number) * t;
    if (component.name == "integer") {
        if (!unit.empty()) {
            return std::nullopt;
        }
        // CSS interpolates `<integer>` as a number and rounds; half away from zero.
        value = std::round(value);
    }
    return detail::canonical_component_value(component, detail::format_syntax_number(value) + unit);
}

// `10px` to `20%` needs `calc()` and stays discrete. A unitless zero matches `<length>`, so it is
// compared on the length side and cannot pair with a percentage.
std::optional<std::string> interpolate_length_percentage(const SyntaxComponent& component,
                                                         std::string_view from, std::string_view to,
                                                         double t) {
    const std::optional<NumberWithUnit> lhs = parse_number_and_unit(from);
    const std::optional<NumberWithUnit> rhs = parse_number_and_unit(to);
    if (!lhs || !rhs) {
        return std::nullopt;
    }
    const bool lhs_percent = lhs->unit == "%";
    const bool rhs_percent = rhs->unit == "%";
    if (lhs_percent != rhs_percent) {
        return std::nullopt;
    }
    return interpolate_numeric(component, from, to, t);
}

std::optional<std::string> interpolate_typed(const SyntaxComponent& component,
                                             std::string_view from, std::string_view to, double t) {
    if (component.name == "color") {
        const ColorParseResult lhs = parse_color(from);
        const ColorParseResult rhs = parse_color(to);
        if (!lhs.ok || !rhs.ok) {
            // `currentcolor` is not a resolved colour here, so it stays discrete (like the
            // untyped path); the paint pass resolves it from the element it paints.
            return std::nullopt;
        }
        return detail::canonical_component_value(
            component,
            format_color(interpolate_color(lhs.color, rhs.color, static_cast<float>(t))));
    }
    if (component.name == "length-percentage") {
        return interpolate_length_percentage(component, from, to, t);
    }
    if (is_numeric_type(component.name)) {
        return interpolate_numeric(component, from, to, t);
    }
    return std::nullopt;
}

} // namespace

std::optional<std::string> interpolate_registered_value(const PropertyRegistration& registration,
                                                        std::string_view from, std::string_view to,
                                                        double t) {
    if (registration.universal) {
        return std::nullopt;
    }
    PropertySyntax syntax;
    if (!detail::parse_property_syntax(registration.syntax, syntax)) {
        // A hand-built registration with an unparsable syntax is untyped, matching the
        // computed-value pass's fallback.
        return std::nullopt;
    }
    const SyntaxComponent* lhs = detail::matching_syntax_component(syntax, from);
    const SyntaxComponent* rhs = detail::matching_syntax_component(syntax, to);
    if (lhs == nullptr || rhs == nullptr) {
        return std::nullopt;
    }
    // The pair must be the same component: a union like `<length> | <number>` across two values,
    // or a keyword against a type, is a discrete change.
    if (lhs->is_type != rhs->is_type || lhs->name != rhs->name ||
        lhs->multiplier != rhs->multiplier) {
        return std::nullopt;
    }
    // List forms and keyword components have no continuous interpolation here.
    if (lhs->multiplier != 0 || !lhs->is_type) {
        return std::nullopt;
    }
    return interpolate_typed(*lhs, from, to, t);
}

} // namespace tessera::ui::style
