// SPDX-License-Identifier: MIT

// CSS Color 5 relative colour channel substitution (section 2): keyword binding tables and
// the `calc()` body rewriter for `color_relative.cpp`. Split out at the source-size cap.

#include "color_relative_internal.hpp"
#include "color_space_convert.hpp"
#include "color_spaces_internal.hpp"
#include "tessera/detail/text_util.hpp"

#include <cstdio>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style::detail {

std::optional<ChannelBinding> binding_for(std::string_view function, std::string_view token) {
    if (token == "alpha") {
        return ChannelBinding{token, 3};
    }
    if (function == "lab" || function == "lch") {
        if (token == "l") {
            return ChannelBinding{token, 0};
        }
        if (function == "lab" ? token == "a" : token == "c") {
            return ChannelBinding{token, 1};
        }
        if (token == (function == "lab" ? "b" : "h")) {
            return ChannelBinding{token, 2};
        }
        return std::nullopt;
    }
    if (function == "oklab" || function == "oklch") {
        if (token == "l") {
            return ChannelBinding{token, 0};
        }
        if (function == "oklab" ? token == "a" : token == "c") {
            return ChannelBinding{token, 1};
        }
        if (token == (function == "oklab" ? "b" : "h")) {
            return ChannelBinding{token, 2};
        }
        return std::nullopt;
    }
    if (function == "hwb") {
        if (token == "h") {
            return ChannelBinding{token, 0};
        }
        if (token == "w") {
            return ChannelBinding{token, 1};
        }
        if (token == "b") {
            return ChannelBinding{token, 2};
        }
        return std::nullopt;
    }
    if (function == "color") {
        if (token == "r" || token == "g" || token == "b") {
            return ChannelBinding{
                token, static_cast<std::size_t>(token == "r" ? 0 : (token == "g" ? 1 : 2))};
        }
        return std::nullopt;
    }
    return std::nullopt;
}

bool is_channel_word(std::string_view token) {
    return token.size() == 1 || token == "alpha";
}

// Prints a substituted channel in the function's own units. `.17g` is the shortest form that
// round-trips a double, so `l` of the origin reproduces the origin exactly.
std::string plain_number(double value) {
    char buffer[40] = {};
    const int written = std::snprintf(buffer, sizeof(buffer), "%.17g", value);
    return written > 0 ? std::string(buffer, static_cast<std::size_t>(written)) : std::string{};
}

std::string angle_text(double degrees) {
    return plain_number(degrees) + "deg";
}

// Substitutes the channel keywords of one `calc()` body, respecting identifier boundaries so
// `alpha2` or a nested function's name is never rewritten. A hue channel is already in degrees
// (the origin conversion returns it so). A percentage literal is rewritten to the function's own
// units before evaluation: the math evaluator refuses Number + Percent, but CSS Color 5 makes
// `calc(l + 10%)` add 10% *of the channel's range* to `l`, which is exactly the scaled number.
std::string substitute_keywords(std::string_view body, std::string_view function,
                                const SpaceChannels& origin, bool hue_slot, double full_percent) {
    // A hue keyword is substituted with its angle unit when the body also carries an angle
    // literal, so `calc(h + 180deg)` is Angle + Angle for the evaluator; with only bare numbers
    // (`calc(h + 180)`) it stays a plain number.
    const bool angle_context = hue_slot && (body.find("deg") != std::string_view::npos ||
                                            body.rfind("turn") != std::string_view::npos ||
                                            body.rfind("rad") != std::string_view::npos ||
                                            body.rfind("grad") != std::string_view::npos);
    std::string out;
    std::size_t i = 0;
    while (i < body.size()) {
        const char c = body[i];
        const bool letter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        if (!letter) {
            if (c == '%' && !hue_slot) {
                // `10%` becomes the plain number `10 * full / 100` (see above): drop the digits
                // just written and write the scaled value instead.
                std::size_t begin = out.size();
                while (begin > 0 && ((out[begin - 1] >= '0' && out[begin - 1] <= '9') ||
                                     out[begin - 1] == '.')) {
                    --begin;
                }
                const std::string digits = out.substr(begin);
                out.resize(begin);
                double parsed = 0.0;
                const std::string_view suffix = tessera::detail::parse_number(digits, parsed);
                if (suffix.data() == digits.data() || !suffix.empty()) {
                    return {};
                }
                out += plain_number(parsed * full_percent / 100.0);
            } else if (c == '%' || (c >= '0' && c <= '9') || c == '.' || c == '+' || c == '-' ||
                       c == '*') {
                out += c;
            } else if (c == '(' || c == ')' || c == '/' || c == ',') {
                out += c;
            } else if (tessera::detail::is_css_whitespace(c)) {
                out += c;
            }
            ++i;
            continue;
        }
        std::size_t end = i;
        while (end < body.size() &&
               ((body[end] >= 'a' && body[end] <= 'z') || (body[end] >= 'A' && body[end] <= 'Z') ||
                (body[end] >= '0' && body[end] <= '9') || body[end] == '-')) {
            ++end;
        }
        const std::string_view word = body.substr(i, end - i);
        // An angle unit stays attached to a number; it is not a channel keyword.
        if ((word == "deg" || word == "grad" || word == "rad" || word == "turn") && !out.empty() &&
            (out.back() >= '0' && out.back() <= '9')) {
            out += std::string(word);
            i = end;
            continue;
        }
        if (word == "calc" || word == "min" || word == "max" || word == "clamp") {
            out += std::string(word);
            i = end;
            continue;
        }
        const auto binding = binding_for(function, word);
        if (!binding) {
            return {};
        }
        const double value = binding->index < 3 ? origin.value[binding->index] : origin.alpha;
        out += angle_context && binding->index == 2 ? angle_text(value) : plain_number(value);
        i = end;
    }
    return out;
}

} // namespace tessera::ui::style::detail
