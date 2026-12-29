// SPDX-License-Identifier: MIT

#include "calc_fold.hpp"
#include "color/math_function.hpp"
#include "tessera/detail/text_util.hpp"

#include <array>
#include <charconv>
#include <cmath>
#include <cstddef>

namespace tessera::ui::style::detail {
namespace {

constexpr double kRootFontSizePx = 16.0;

bool is_name_byte(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
           c == '_';
}

// The length of the math function name at `at` including its `(`, or 0.
std::size_t math_head(std::string_view text, std::size_t at) {
    if (at > 0 && is_name_byte(text[at - 1])) {
        return 0; // `minmax(` is not `max(`
    }
    for (const std::string_view head : {"calc(", "min(", "max(", "clamp("}) {
        if (text.size() - at < head.size()) {
            continue;
        }
        std::size_t i = 0;
        while (i < head.size() && tessera::detail::ascii_lower(text[at + i]) == head[i]) {
            ++i;
        }
        if (i == head.size()) {
            return head.size();
        }
    }
    return 0;
}

// One past the `)` closing the `(` before `from`, or npos.
std::size_t closing(std::string_view text, std::size_t from) {
    int depth = 1;
    for (std::size_t i = from; i < text.size(); ++i) {
        if (text[i] == '(') {
            ++depth;
        } else if (text[i] == ')' && --depth == 0) {
            return i + 1;
        }
    }
    return std::string_view::npos;
}

bool append_literal(std::string& out, const MathValue& value) {
    const float number = static_cast<float>(value.value);
    if (!std::isfinite(number) || value.type == MathType::Angle) {
        return false;
    }
    std::array<char, 64> buffer{};
    const auto written = std::to_chars(buffer.data(), buffer.data() + buffer.size(), number,
                                       std::chars_format::fixed);
    if (written.ec != std::errc{}) {
        return false;
    }
    out.append(buffer.data(), written.ptr);
    if (value.type == MathType::Length) {
        out += "px";
    } else if (value.type == MathType::Percent) {
        out += '%';
    }
    return true;
}

} // namespace

std::optional<std::string> fold_constant_math(std::string_view text) {
    if (text.find('(') == std::string_view::npos) {
        return std::nullopt;
    }
    std::string out;
    std::size_t copied = 0;
    char quote = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (quote != 0) {
            if (c == '\\') {
                ++i;
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            continue;
        }
        const std::size_t head = math_head(text, i);
        if (head == 0) {
            continue;
        }
        const std::size_t end = closing(text, i + head);
        if (end == std::string_view::npos) {
            break;
        }
        const auto value =
            evaluate_math_function(text.substr(i, end - i), MathOptions{kRootFontSizePx, true});
        if (!value) {
            continue; // an inner function may still fold
        }
        std::string literal;
        if (!append_literal(literal, *value)) {
            continue;
        }
        out.append(text.substr(copied, i - copied));
        out += literal;
        copied = end;
        i = end - 1;
    }
    if (copied == 0) {
        return std::nullopt;
    }
    out.append(text.substr(copied));
    return out;
}

} // namespace tessera::ui::style::detail
