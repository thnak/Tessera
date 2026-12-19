// SPDX-License-Identifier: MIT
//
// Typed interpolation of registered `@property` custom properties (stylesheet-v1 section 10). The
// animation sampler calls this for a non-universal registration; the computed-value pass already
// guaranteed that stored values are canonical, so the pair is both syntax-checked here (a keyframe
// may still carry an invalid value) and serialized through the same canonical form.

#include "property_syntax.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/var/property_registration.hpp"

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
bool interpolate_numeric_into(std::string& out, const SyntaxComponent& component,
                              std::string_view from, std::string_view to, double t) {
    const std::optional<NumberWithUnit> lhs = parse_number_and_unit(from);
    const std::optional<NumberWithUnit> rhs = parse_number_and_unit(to);
    if (!lhs || !rhs) {
        return false;
    }
    std::string unit = lhs->unit;
    if (unit != rhs->unit) {
        if (unit.empty() && lhs->number == 0.0) {
            unit = rhs->unit;
        } else if (rhs->unit.empty() && rhs->number == 0.0) {
            unit = lhs->unit;
        } else {
            return false;
        }
    }
    double value = lhs->number + (rhs->number - lhs->number) * t;
    if (component.name == "integer") {
        if (!unit.empty()) {
            return false;
        }
        // CSS interpolates `<integer>` as a number and rounds; half away from zero.
        value = std::round(value);
    }
    const std::optional<std::string> canonical =
        detail::canonical_component_value(component, detail::format_syntax_number(value) + unit);
    if (!canonical) {
        return false;
    }
    out.assign(*canonical);
    return true;
}

bool interpolate_length_percentage_into(std::string& out, const SyntaxComponent& component,
                                        std::string_view from, std::string_view to, double t) {
    const std::optional<NumberWithUnit> lhs = parse_number_and_unit(from);
    const std::optional<NumberWithUnit> rhs = parse_number_and_unit(to);
    if (!lhs || !rhs) {
        return false;
    }
    const bool lhs_percent = lhs->unit == "%";
    const bool rhs_percent = rhs->unit == "%";
    if (lhs_percent != rhs_percent) {
        return false;
    }
    return interpolate_numeric_into(out, component, from, to, t);
}

bool interpolate_typed_into(std::string& out, const SyntaxComponent& component,
                            std::string_view from, std::string_view to, double t) {
    if (component.name == "color") {
        const ColorParseResult lhs = parse_color(from);
        const ColorParseResult rhs = parse_color(to);
        if (!lhs.ok || !rhs.ok) {
            // `currentcolor` is not a resolved colour here, so it stays discrete (like the
            // untyped path); the paint pass resolves it from the element it paints.
            return false;
        }
        std::string color;
        format_color_into(color, interpolate_color(lhs.color, rhs.color, static_cast<float>(t)));
        const std::optional<std::string> canonical =
            detail::canonical_component_value(component, color);
        if (!canonical) {
            return false;
        }
        out.assign(*canonical);
        return true;
    }
    if (component.name == "length-percentage") {
        return interpolate_length_percentage_into(out, component, from, to, t);
    }
    if (is_numeric_type(component.name)) {
        return interpolate_numeric_into(out, component, from, to, t);
    }
    return false;
}

} // namespace

bool interpolate_registered_value_into(std::string& out, const PropertyRegistration& registration,
                                       std::string_view from, std::string_view to, double t) {
    if (registration.universal) {
        return false;
    }
    PropertySyntax syntax;
    if (!detail::parse_property_syntax(registration.syntax, syntax)) {
        // A hand-built registration with an unparsable syntax is untyped, matching the
        // computed-value pass's fallback.
        return false;
    }
    const SyntaxComponent* lhs = detail::matching_syntax_component(syntax, from);
    const SyntaxComponent* rhs = detail::matching_syntax_component(syntax, to);
    if (lhs == nullptr || rhs == nullptr) {
        return false;
    }
    // The pair must be the same component: a union like `<length> | <number>` across two values,
    // or a keyword against a type, is a discrete change.
    if (lhs->is_type != rhs->is_type || lhs->name != rhs->name ||
        lhs->multiplier != rhs->multiplier) {
        return false;
    }
    // List forms and keyword components have no continuous interpolation here.
    if (lhs->multiplier != 0 || !lhs->is_type) {
        return false;
    }
    return interpolate_typed_into(out, *lhs, from, to, t);
}

std::optional<std::string> interpolate_registered_value(const PropertyRegistration& registration,
                                                        std::string_view from, std::string_view to,
                                                        double t) {
    std::string result;
    if (!interpolate_registered_value_into(result, registration, from, to, t)) {
        return std::nullopt;
    }
    return result;
}

} // namespace tessera::ui::style
