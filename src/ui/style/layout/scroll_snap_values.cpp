// SPDX-License-Identifier: MIT

#include "scroll_snap_values.hpp"
#include "tessera/detail/text_util.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <string>
#include <vector>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

std::vector<std::string> words(std::string_view value) {
    std::vector<std::string> out;
    std::size_t start = std::string_view::npos;
    for (std::size_t i = 0; i <= value.size(); ++i) {
        const bool space =
            i == value.size() || std::isspace(static_cast<unsigned char>(value[i])) != 0;
        if (!space && start == std::string_view::npos) {
            start = i;
        } else if (space && start != std::string_view::npos) {
            out.push_back(lower(value.substr(start, i - start)));
            start = std::string_view::npos;
        }
    }
    return out;
}

bool one_of(const std::string& word, std::initializer_list<std::string_view> allowed) {
    return std::find(allowed.begin(), allowed.end(), word) != allowed.end();
}

// `<number>` followed by letters or `%`, or a bare zero. `negative` allows a leading minus.
bool length_valid(const std::string& word, bool negative) {
    std::size_t i = 0;
    if (i < word.size() && (word[i] == '+' || word[i] == '-')) {
        if (word[i] == '-' && !negative) {
            return false;
        }
        ++i;
    }
    const std::size_t digits = i;
    while (i < word.size() &&
           (std::isdigit(static_cast<unsigned char>(word[i])) != 0 || word[i] == '.')) {
        ++i;
    }
    if (i == digits) {
        return false;
    }
    float number = 0.0f;
    const auto parsed = std::from_chars(word.data() + digits, word.data() + i, number);
    if (parsed.ec != std::errc{} || parsed.ptr != word.data() + i) {
        return false;
    }
    if (i == word.size()) {
        return number == 0.0f;
    }
    if (word[i] == '%') {
        return i + 1 == word.size();
    }
    return std::all_of(word.begin() + static_cast<std::ptrdiff_t>(i), word.end(),
                       [](unsigned char c) { return std::isalpha(c) != 0; });
}

bool starts_with(std::string_view text, std::string_view prefix) noexcept {
    return text.substr(0, prefix.size()) == prefix;
}

} // namespace

bool is_scroll_inset_property(std::string_view property) noexcept {
    return starts_with(property, "scroll-margin") || starts_with(property, "scroll-padding");
}

bool is_scroll_snap_property(std::string_view property) noexcept {
    return starts_with(property, "scroll-snap-") || is_scroll_inset_property(property);
}

bool scroll_snap_value_valid(std::string_view property, std::string_view value) {
    const std::vector<std::string> parts = words(trim(value));
    if (parts.empty()) {
        return false;
    }
    if (property == "scroll-snap-type") {
        if (parts.size() == 1 && parts[0] == "none") {
            return true;
        }
        return parts.size() <= 2 && one_of(parts[0], {"x", "y", "block", "inline", "both"}) &&
               (parts.size() == 1 || one_of(parts[1], {"mandatory", "proximity"}));
    }
    if (property == "scroll-snap-align") {
        return parts.size() <= 2 &&
               std::all_of(parts.begin(), parts.end(), [](const std::string& word) {
                   return one_of(word, {"none", "start", "end", "center"});
               });
    }
    if (property == "scroll-snap-stop") {
        return parts.size() == 1 && one_of(parts[0], {"normal", "always"});
    }
    const bool padding = starts_with(property, "scroll-padding");
    const std::size_t limit = property == "scroll-margin" || property == "scroll-padding" ? 4 : 1;
    return parts.size() <= limit &&
           std::all_of(parts.begin(), parts.end(), [&](const std::string& word) {
               return (padding && word == "auto") || length_valid(word, !padding);
           });
}

const char* scroll_snap_message(std::string_view property) noexcept {
    if (property == "scroll-snap-type") {
        return "scroll-snap-type takes none or one of x, y, block, inline, both with an optional "
               "mandatory or proximity";
    }
    if (property == "scroll-snap-align") {
        return "scroll-snap-align takes one or two of none, start, end, center";
    }
    if (property == "scroll-snap-stop") {
        return "scroll-snap-stop takes normal or always";
    }
    if (starts_with(property, "scroll-padding")) {
        return "scroll-padding takes auto or a non-negative length or percentage (1 to 4 for the "
               "shorthand)";
    }
    return "scroll-margin takes a length or percentage (1 to 4 for the shorthand)";
}

} // namespace tessera::ui::style
