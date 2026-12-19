// SPDX-License-Identifier: MIT

#include "builder_internal.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/ui/style/color/color.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::stage {

float srgb_to_working(float c) noexcept {
    return c * c; // Gamma 2.0: exact in IEEE arithmetic, inverse of the Tier 0 encoder.
}

bool blank(std::string_view s) noexcept {
    return std::all_of(s.begin(), s.end(),
                       [](char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; });
}

// Returns an empty string when the value fits the spec, else the reason.
std::string prop_value_problem(const PropSpec& spec, const PropValue& v) {
    const auto in_range = [&](double x) {
        return std::isfinite(x) && x >= spec.min && x <= spec.max;
    };
    const auto count = [&](std::size_t n) -> std::string {
        if (v.is_text || v.numbers.size() != n) {
            return "expects " + std::to_string(n) + " number(s)";
        }
        for (const double x : v.numbers) {
            if (!in_range(x)) {
                return "a component is outside the allowed range";
            }
        }
        return {};
    };
    switch (spec.type) {
    case PropType::number:
        return count(1);
    case PropType::boolean:
        return !v.is_text && v.numbers.size() == 1 && (v.numbers[0] == 0.0 || v.numbers[0] == 1.0)
                   ? std::string{}
                   : std::string("expects a boolean");
    case PropType::vec2:
        return count(2);
    case PropType::vec3:
        return count(3);
    case PropType::vec4:
        return count(4);
    case PropType::quaternion: {
        std::string why = count(4);
        if (why.empty() && v.numbers[0] == 0.0 && v.numbers[1] == 0.0 && v.numbers[2] == 0.0 &&
            v.numbers[3] == 0.0) {
            why = "the quaternion must not be all zero";
        }
        return why;
    }
    case PropType::color:
        return v.is_text && ui::style::parse_color(v.text).ok ? std::string{}
                                                              : std::string("expects a color");
    case PropType::text:
        return v.is_text && static_cast<double>(v.text.size()) <= spec.max
                   ? std::string{}
                   : std::string("expects text within its length limit");
    case PropType::tier: {
        Tier t{};
        if (v.is_text) {
            return parse_tier(v.text, t)
                       ? std::string{}
                       : std::string("expects poster, low, standard, high or 0 to 3");
        }
        return v.numbers.size() == 1 && v.numbers[0] >= 0.0 && v.numbers[0] <= 3.0 &&
                       v.numbers[0] == std::floor(v.numbers[0])
                   ? std::string{}
                   : std::string("expects poster, low, standard, high or 0 to 3");
    }
    case PropType::enumeration:
        break;
    }
    return "unsupported prop type";
}

} // namespace tessera::stage
