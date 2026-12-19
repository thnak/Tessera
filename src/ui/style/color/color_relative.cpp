// SPDX-License-Identifier: MIT

// CSS Color 5 relative colour syntax (section 2): `oklch(from <color> l c h)` and kin. Split
// from `color_spaces.cpp` because the channel-expression evaluator is a second responsibility
// beside the absolute space grammars, following the `color_functions.cpp` split precedent.

#include "color/math_function.hpp"
#include "color_relative.hpp"
#include "color_relative_internal.hpp"
#include "color_space_convert.hpp"
#include "color_spaces_internal.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color/color.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style::detail {
namespace {

using Vec3 = SpaceVec3;

// ---- CSS Color 5 relative colour syntax --------------------------------------------------------
//
// `oklch(from <color> l c h)`: the origin is resolved (through `parse_color`, so a nested
// relative colour or a `color-mix()` origin works and the depth budget bounds the recursion),
// converted into this function's space, and its channels feed the channel expressions — a
// keyword (`l`, `c`, `h`, `alpha`, ...), a number or percentage, `none`, `calc(...)`, or plain
// arithmetic (`l * 0.9`, `c + 10%`, written with spaces around the operator, as CSS requires
// around `+` and `-`). The substituted numbers then run through the absolute grammar above, so
// the percentage scales and the gamut mapping are the function's own.
//
// `none` in a channel is the missing value: 0 for every numeric channel here and for alpha in
// a *relative* alpha slot (CSS Color 5 section 2.1 makes a missing alpha 1 only for a colour
// that has no alpha channel at all, which an absolute `hwb(120 none none / none)` is — the
// absolute grammar keeps that rule in `alpha_component`).

std::optional<std::string_view> calc_body(std::string_view token) {
    const std::string_view value = tessera::detail::trim(token);
    if (value.size() < 6 || value.substr(0, 5) != "calc(" || value.back() != ')') {
        return std::nullopt;
    }
    int depth = 0;
    for (std::size_t i = 4; i < value.size(); ++i) {
        if (value[i] == '(') {
            ++depth;
        } else if (value[i] == ')') {
            if (--depth == 0) {
                if (i + 1 != value.size()) {
                    return std::nullopt;
                }
                return value.substr(5, i - 5);
            }
        }
    }
    return std::nullopt;
}

// Evaluates one relative channel expression to a plain token in the function's units, with a
// trailing `%` (or an angle unit on a hue) for the absolute grammar to scale. `hue_slot` marks
// the polar hue channel, whose arithmetic is in degrees.
std::optional<std::string> evaluate_channel(std::string_view token, std::string_view function,
                                            const SpaceChannels& origin, bool hue_slot,
                                            double full_percent) {
    const std::string_view text = tessera::detail::trim(token);
    if (text == "none") {
        return std::string(hue_slot ? "0deg" : "0");
    }
    if (const auto body = calc_body(text)) {
        const std::string substituted =
            substitute_keywords(*body, function, origin, hue_slot, full_percent);
        if (substituted.empty()) {
            return std::nullopt;
        }
        const std::string wrapped = "calc(" + substituted + ")";
        const auto result = evaluate_math_function(wrapped);
        if (!result) {
            return std::nullopt;
        }
        if (hue_slot) {
            if (result->type != MathType::Number && result->type != MathType::Angle) {
                return std::nullopt;
            }
            return angle_text(result->value);
        }
        if (result->type == MathType::Percent) {
            return plain_number(result->value * full_percent / 100.0);
        }
        if (result->type != MathType::Number) {
            return std::nullopt;
        }
        return plain_number(result->value);
    }
    // Plain arithmetic (no `calc()` shell): operands are channel keywords, numbers and
    // percentages; `+`/`-`/`*`/`/` need whitespace around them (`l*0.9` is fine, `l+10` is the
    // token `l+10`, which is invalid — the same rule `calc()` keeps).
    const auto words_in = space_words(text);
    if (!words_in || words_in->empty()) {
        return std::nullopt;
    }
    // A hue keyword gets its angle unit only when the expression also carries an angle literal
    // (`h + 180deg` is Angle + Angle); with bare numbers (`h + 180`) the evaluator needs plain
    // numbers, exactly as in the `calc()` path above.
    const bool angle_context = hue_slot && (text.find("deg") != std::string_view::npos ||
                                            text.find("turn") != std::string_view::npos ||
                                            text.find("rad") != std::string_view::npos ||
                                            text.find("grad") != std::string_view::npos);
    std::string expression;
    for (const std::string_view word : *words_in) {
        if (word == "+" || word == "-" || word == "*" || word == "/") {
            expression += (expression.empty() ? "" : " ") + std::string(word);
            continue;
        }
        const auto binding = binding_for(function, word);
        if (binding) {
            const double value = binding->index < 3 ? origin.value[binding->index] : origin.alpha;
            expression +=
                (expression.empty() ? "" : " ") +
                (angle_context && binding->index == 2 ? angle_text(value) : plain_number(value));
            continue;
        }
        if (is_channel_word(word)) {
            return std::nullopt; // a keyword of another function (or an unknown ident)
        }
        // A percentage operand becomes the function's own units for the same reason `calc()`'s
        // are scaled (`c + 10%` adds a tenth of the chroma range); a bare percentage as the whole
        // channel keeps its `%` so the absolute grammar scales it, handled below.
        if (!hue_slot && word.size() > 1 && word.back() == '%' && words_in->size() > 1) {
            const auto component = read_space_component(word);
            if (!component || !component->percent) {
                return std::nullopt;
            }
            expression += (expression.empty() ? "" : " ") +
                          plain_number(component->value * full_percent / 100.0);
            continue;
        }
        // A number, a percentage, or an angle on a hue: keep it for the math evaluator, which
        // types it. A bare percentage is also a valid lone channel (`50%`), handled below.
        expression += (expression.empty() ? "" : " ") + std::string(word);
    }
    if (hue_slot) {
        // The whole expression is one hue: an angle unit on a lone term stays, and the math
        // evaluator converts `45deg + h` the same way.
        const std::string wrapped = "calc(" + expression + ")";
        const auto result = evaluate_math_function(wrapped);
        if (!result || (result->type != MathType::Number && result->type != MathType::Angle)) {
            return std::nullopt;
        }
        return angle_text(result->value);
    }
    if (words_in->size() == 1) {
        // A lone channel keyword is just the origin's value, already in this function's units.
        if (const auto binding = binding_for(function, (*words_in)[0])) {
            const double value = binding->index < 3 ? origin.value[binding->index] : origin.alpha;
            return hue_slot && binding->index == 2 ? angle_text(value) : plain_number(value);
        }
        // A lone number or percentage needs no evaluator (and `50%` must keep its percent).
        return std::string((*words_in)[0]);
    }
    const std::string wrapped = "calc(" + expression + ")";
    const auto result = evaluate_math_function(wrapped);
    if (!result) {
        return std::nullopt;
    }
    if (result->type == MathType::Percent) {
        return plain_number(result->value * full_percent / 100.0);
    }
    if (result->type != MathType::Number) {
        return std::nullopt;
    }
    return plain_number(result->value);
}

} // namespace

std::optional<ColorRgba> relative_color(std::string_view function, std::string_view args_body,
                                        std::string_view alpha_body, const ColorContext& context,
                                        int depth) {
    const auto origin = relative_origin(args_body, context, depth);
    if (!origin) {
        return std::nullopt;
    }
    const std::string_view origin_text = origin->first;
    const std::string_view channels_text =
        tessera::detail::trim(args_body.substr(args_body.size() - origin->second));
    ColorRgba origin_color;
    bool from_current = tessera::detail::trim(origin_text) == "currentcolor";
    if (from_current) {
        if (context.current_color == nullptr) {
            return std::nullopt;
        }
        origin_color = *context.current_color;
    } else {
        const ColorParseResult parsed = parse_color(origin_text, context, depth + 1);
        if (!parsed.ok) {
            return std::nullopt;
        }
        origin_color = parsed.color;
    }
    std::string space = std::string(function);
    if (function == "color") {
        // `color(from red srgb r g b)` names its space after the origin, like every other
        // function's space is its own name.
        const auto named = channels_text.substr(0, channels_text.find_first_of(" \t\r\n\f"));
        space = std::string(tessera::detail::trim(named));
        if (space != "srgb" && space != "srgb-linear" && space != "display-p3" &&
            space != "a98-rgb" && space != "rec2020" && space != "prophoto-rgb" && space != "xyz" &&
            space != "xyz-d65" && space != "xyz-d50") {
            return std::nullopt;
        }
    }
    const auto channels = srgb_to_space_channels(origin_color, space);
    if (!channels) {
        return std::nullopt;
    }
    // The channel expressions after the origin (and, for `color()`, its space name).
    std::string_view expressions = channels_text;
    if (function == "color") {
        const std::size_t split = channels_text.find_first_of(" \t\r\n\f");
        if (split == std::string_view::npos) {
            return std::nullopt;
        }
        expressions = tessera::detail::trim(channels_text.substr(split));
    }
    // Split the channel list on top-level whitespace: a `calc(...)` channel holds spaces (and
    // operators) of its own, so the plain `words` split would cut it into pieces.
    std::vector<std::string_view> parts;
    {
        int depth_scan = 0;
        std::size_t start = std::string_view::npos;
        for (std::size_t i = 0; i <= expressions.size(); ++i) {
            const bool end = i == expressions.size();
            if (!end && expressions[i] == '(') {
                ++depth_scan;
            } else if (!end && expressions[i] == ')') {
                --depth_scan;
            }
            const bool space_at =
                end || (depth_scan == 0 && tessera::detail::is_css_whitespace(expressions[i]));
            if (space_at) {
                if (start != std::string_view::npos) {
                    parts.push_back(expressions.substr(start, i - start));
                    start = std::string_view::npos;
                }
            } else if (start == std::string_view::npos) {
                start = i;
            }
            if (!end && expressions[i] == ',') {
                return std::nullopt;
            }
        }
    }
    if (parts.empty()) {
        return std::nullopt;
    }
    // A plain-arithmetic channel (`l * 0.9`, `h + 180`, `l - 0.1`) is several whitespace-separated
    // words; regroup them until the next word that *begins* a channel (a keyword, `none`, a
    // `calc(`, or a number/percentage that does not follow an operator or a `-` sign's operand).
    // A bare `+`/`-`/`*`/`/` word is an operator inside the current channel, never a boundary,
    // and so is the signed number after a `-` (`l - 0.1` is one channel, not `l -` then `0.1`).
    std::vector<std::string> channel_texts;
    {
        const auto is_operator = [](std::string_view word) {
            return word == "+" || word == "-" || word == "*" || word == "/";
        };
        const auto starts_channel = [&](std::string_view word) {
            if (is_operator(word)) {
                return false;
            }
            if (binding_for(function, word)) {
                return true;
            }
            if (word == "none" || word.starts_with("calc(")) {
                return true;
            }
            if (word.starts_with("-") && word.size() > 1 &&
                ((word[1] >= '0' && word[1] <= '9') || word[1] == '.')) {
                return true; // a negative literal begins a channel: `h -20` is `h` then `-20`
            }
            const char first = word.empty() ? '\0' : word.front();
            return (first >= '0' && first <= '9') || first == '.';
        };
        std::string current;
        bool after_operator = false;
        for (const std::string_view part : parts) {
            if (current.empty()) {
                current = std::string(part);
                after_operator = is_operator(part);
                continue;
            }
            // An operator word never begins a channel, and the word after an operator is its
            // operand, never a boundary either (`h + 180` at the end of the list is one channel).
            if (is_operator(part) || after_operator) {
                current += " " + std::string(part);
                after_operator = is_operator(part);
                continue;
            }
            if (starts_channel(part)) {
                channel_texts.push_back(current);
                current = std::string(part);
                after_operator = false;
                continue;
            }
            current += " " + std::string(part);
        }
        if (!current.empty()) {
            channel_texts.push_back(current);
        }
    }
    if (channel_texts.size() != 3) {
        return std::nullopt;
    }
    const bool polar = function == "lch" || function == "oklch";
    const bool ok = function == "oklab" || function == "oklch";
    std::array<std::string, 3> evaluated;
    for (std::size_t i = 0; i < 3; ++i) {
        const bool hue_slot = (polar && i == 2) || (function == "hwb" && i == 0);
        const double full = (function == "lab" || function == "lch")
                                ? (i == 0 ? 100.0 : (polar ? 150.0 : 125.0))
                            : ok                ? (i == 0 ? 1.0 : 0.4)
                            : function == "hwb" ? 100.0
                                                : 1.0;
        const auto value = evaluate_channel(channel_texts[i], function, *channels, hue_slot, full);
        if (!value) {
            return std::nullopt;
        }
        evaluated[i] = *value;
    }
    float alpha = 1.0f;
    if (!alpha_body.empty()) {
        const auto value = evaluate_channel(alpha_body, function, *channels, false, 1.0);
        if (!value) {
            return std::nullopt;
        }
        const auto parsed_alpha = alpha_component(*value);
        if (!parsed_alpha) {
            return std::nullopt;
        }
        alpha = *parsed_alpha;
    }
    const std::array<std::string_view, 3> views = {evaluated[0], evaluated[1], evaluated[2]};
    if (function == "color") {
        return predefined_channels_to_rgb(
            space,
            SpaceVec3{evaluated[0].empty() ? 0.0 : std::strtod(evaluated[0].c_str(), nullptr),
                      evaluated[1].empty() ? 0.0 : std::strtod(evaluated[1].c_str(), nullptr),
                      evaluated[2].empty() ? 0.0 : std::strtod(evaluated[2].c_str(), nullptr)},
            alpha);
    }
    if (function == "hwb") {
        const auto hue = hue_component(views[0]);
        const auto white = scaled_component(views[1], 100.0);
        const auto black = scaled_component(views[2], 100.0);
        if (!hue || !white || !black) {
            return std::nullopt;
        }
        return hwb_channels_to_rgb(*hue, std::clamp(*white / 100.0, 0.0, 1.0),
                                   std::clamp(*black / 100.0, 0.0, 1.0), alpha);
    }
    return lab_family_channels(function, views.data(), views.size(), alpha);
}

} // namespace tessera::ui::style::detail
