// SPDX-License-Identifier: MIT

#include "gradient_bodies.hpp"
#include "gradient_internal.hpp"
#include "tessera/foundation/value/gradient.hpp"
#include "tessera/ui/style/values/gradient_parse.hpp"

#include <algorithm>
#include <array>
#include <string>
#include <string_view>

namespace tessera::ui::style {
namespace {

using detail::lower;
using detail::trim;

// The four function names this grammar knows, longest first so `repeating-linear-gradient(` is not
// matched as `linear-gradient(`.
struct FunctionName {
    std::string_view text;
    GradientValue::Kind kind;
    bool repeating;
};

constexpr FunctionName kFunctionNames[] = {
    {"repeating-linear-gradient(", GradientValue::Kind::Linear, true},
    {"repeating-radial-gradient(", GradientValue::Kind::Radial, true},
    {"linear-gradient(", GradientValue::Kind::Linear, false},
    {"radial-gradient(", GradientValue::Kind::Radial, false},
    {"repeating-conic-gradient(", GradientValue::Kind::Conic, true},
    {"conic-gradient(", GradientValue::Kind::Conic, false},
};

// Matches `text` against one function name and returns the text between its parentheses. The value
// must end with the matching `)`.
std::optional<std::string_view> body_of(std::string_view text, std::string_view head) {
    if (text.size() <= head.size() || text.back() != ')') {
        return std::nullopt;
    }
    if (text.substr(0, head.size()) != head) {
        return std::nullopt;
    }
    return text.substr(head.size(), text.size() - head.size() - 1);
}

} // namespace

bool is_gradient_function(std::string_view text) {
    const std::string value = lower(trim(text));
    for (const FunctionName& name : kFunctionNames) {
        if (value.rfind(name.text, 0) == 0) {
            return true;
        }
    }
    return false;
}

std::optional<GradientValue> parse_gradient(std::string_view text) {
    const std::string value = lower(trim(text));
    for (const FunctionName& name : kFunctionNames) {
        const std::optional<std::string_view> body = body_of(value, name.text);
        if (!body) {
            continue;
        }
        GradientValue gradient;
        gradient.kind = name.kind;
        gradient.repeating = name.repeating;
        // The three shapes share one union slot (issue #731), so the active member must be
        // constructed before the body parser writes into it: a union member's default member
        // initializers do not run when it is not the one the constructor activated.
        if (name.kind == GradientValue::Kind::Linear) {
            gradient.linear = LinearGradientValue{};
            if (!detail::parse_linear_body(*body, gradient.linear)) {
                return std::nullopt;
            }
        } else if (name.kind == GradientValue::Kind::Radial) {
            gradient.radial = RadialGradientValue{};
            if (!detail::parse_radial_body(*body, gradient.radial)) {
                return std::nullopt;
            }
        } else {
            gradient.conic = ConicGradientValue{};
            if (!detail::parse_conic_body(*body, gradient.conic)) {
                return std::nullopt;
            }
        }
        return gradient;
    }
    return std::nullopt;
}

std::optional<LinearGradientValue> parse_linear_gradient(std::string_view text) {
    const std::optional<GradientValue> gradient = parse_gradient(text);
    if (!gradient || gradient->kind != GradientValue::Kind::Linear) {
        return std::nullopt;
    }
    return gradient->linear;
}

} // namespace tessera::ui::style
