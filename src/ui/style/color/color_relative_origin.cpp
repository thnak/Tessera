// SPDX-License-Identifier: MIT

// CSS Color 5 relative colour origin scan (section 2): recognising the `from` marker and
// finding where the origin colour ends. Split from `color_relative.cpp` at the source-size cap;
// the channel-expression evaluator stays there.

#include "color_relative.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color/color.hpp"

#include <optional>
#include <utility>

namespace tessera::ui::style::detail {

bool starts_relative_origin(std::string_view text, std::size_t pos) {
    if (text.size() - pos < 4 || text.substr(pos, 4) != "from") {
        return false;
    }
    const std::size_t end = pos + 4;
    if (end < text.size()) {
        const char c = text[end];
        const bool word_char = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
        if (word_char) {
            return false;
        }
    }
    return pos == 0 || tessera::detail::is_css_whitespace(text[pos - 1]);
}
// The end (exclusive) of the origin colour starting after `from`: the next top-level whitespace
// that is followed by a channel, or the top-level `/` of the alpha slot. A function origin keeps
// its inner spaces (paren depth hides them). `currentColor` never parses as a colour on its own
// (the cascade resolves the keyword), so it is an origin only when the context supplies it.
std::optional<std::pair<std::string_view, std::size_t>>
relative_origin(std::string_view args, const ColorContext& context, int depth) {
    std::string_view rest = tessera::detail::trim(args);
    if (!starts_relative_origin(rest, 0)) {
        return std::nullopt;
    }
    rest.remove_prefix(4);
    rest = tessera::detail::trim(rest);
    int paren_depth = 0;
    for (std::size_t i = 0; i < rest.size(); ++i) {
        const char c = rest[i];
        if (c == '(') {
            ++paren_depth;
        } else if (c == ')') {
            --paren_depth;
        } else if (paren_depth == 0 && c == '/') {
            break;
        } else if (paren_depth == 0 && tessera::detail::is_css_whitespace(c)) {
            std::size_t next = i;
            while (next < rest.size() && tessera::detail::is_css_whitespace(rest[next])) {
                ++next;
            }
            if (next >= rest.size() || rest[next] == '/') {
                break;
            }
            const std::string_view candidate = tessera::detail::trim(rest.substr(0, i));
            const bool is_current = tessera::detail::normalized(candidate) == "currentcolor" &&
                                    context.current_color != nullptr;
            if (is_current || parse_color(candidate, context, depth + 1).ok) {
                return std::pair{candidate, static_cast<std::size_t>(rest.size() - i)};
            }
        }
    }
    return std::nullopt;
}

} // namespace tessera::ui::style::detail
