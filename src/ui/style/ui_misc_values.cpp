// SPDX-License-Identifier: MIT

#include "property_outline.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/outline_values.hpp"
#include "ui_misc_values.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <string>
#include <vector>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

bool one_of(const std::string& word, std::initializer_list<std::string_view> allowed) {
    return std::find(allowed.begin(), allowed.end(), word) != allowed.end();
}

std::vector<std::string> words(std::string_view value) {
    std::vector<std::string> out;
    std::size_t start = std::string_view::npos;
    int depth = 0;
    for (std::size_t i = 0; i <= value.size(); ++i) {
        const bool end = i == value.size();
        if (!end && value[i] == '(') {
            ++depth;
        } else if (!end && value[i] == ')') {
            --depth;
        }
        const bool space =
            end || (depth == 0 && std::isspace(static_cast<unsigned char>(value[i])) != 0);
        if (!space && start == std::string_view::npos) {
            start = i;
        } else if (space && start != std::string_view::npos) {
            out.emplace_back(value.substr(start, i - start));
            start = std::string_view::npos;
        }
    }
    return out;
}

bool is_color_or_auto(const std::string& word) {
    return word == "auto" || word == "currentcolor" || parse_color(word).ok;
}

bool is_ident(const std::string& word) {
    return !word.empty() &&
           (std::isalpha(static_cast<unsigned char>(word.front())) != 0 || word.front() == '-' ||
            word.front() == '_') &&
           std::all_of(word.begin(), word.end(), [](char c) {
               return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '-' || c == '_';
           });
}

// A length, a percentage, or a bare zero: a number followed by letters or `%`.
bool is_length_percentage(const std::string& word) {
    char* end = nullptr;
    const double number = std::strtod(word.c_str(), &end);
    if (end == word.c_str()) {
        return false;
    }
    const std::string unit(end);
    if (unit.empty()) {
        return number == 0.0;
    }
    return unit == "%" || std::all_of(unit.begin(), unit.end(), [](char c) {
               return std::isalpha(static_cast<unsigned char>(c)) != 0;
           });
}

// `object-position`: one to four of left/right/top/bottom/center or a length-percentage. The
// grammar is not checked past that: nothing reads the value yet (parsed only).
bool object_position_valid(const std::vector<std::string>& parts) {
    if (parts.empty() || parts.size() > 4) {
        return false;
    }
    return std::all_of(parts.begin(), parts.end(), [](const std::string& part) {
        return one_of(part, {"left", "right", "top", "bottom", "center"}) ||
               is_length_percentage(part);
    });
}

bool will_change_valid(std::string_view value) {
    std::vector<std::string> items;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= value.size(); ++i) {
        if (i == value.size() || value[i] == ',') {
            items.push_back(lower(trim(value.substr(start, i - start))));
            start = i + 1;
        }
    }
    if (items.size() == 1 && items.front() == "auto") {
        return true;
    }
    return std::all_of(items.begin(), items.end(), [](const std::string& item) {
        return is_ident(item) && !one_of(item, {"auto", "none", "all", "will-change"});
    });
}

constexpr std::array<std::string_view, 12> kProperties = {
    "outline",         "outline-width", "outline-style", "outline-color",
    "outline-offset",  "caret-color",   "accent-color",  "scrollbar-width",
    "scrollbar-color", "will-change",   "resize",        "touch-action"};
constexpr std::array<std::string_view, 3> kMore = {"appearance", "object-fit", "object-position"};

} // namespace

bool is_ui_misc_property(std::string_view property) noexcept {
    return std::find(kProperties.begin(), kProperties.end(), property) != kProperties.end() ||
           std::find(kMore.begin(), kMore.end(), property) != kMore.end();
}

bool ui_misc_value_valid(std::string_view property, std::string_view value) {
    const std::string_view text = trim(value);
    const std::string lowered = lower(text);
    if (property == "outline") {
        return !expand_outline_shorthand(Declaration{"outline", std::string(text), false, 0})
                    .declarations.empty();
    }
    if (property == "outline-width") {
        return parse_outline_width(text).has_value();
    }
    if (property == "outline-style") {
        return is_outline_style_keyword(text);
    }
    if (property == "outline-color") {
        return is_outline_color(text);
    }
    if (property == "outline-offset") {
        return parse_outline_offset(text).has_value();
    }
    if (property == "caret-color" || property == "accent-color") {
        return is_color_or_auto(lowered);
    }
    if (property == "scrollbar-width") {
        return one_of(lowered, {"auto", "thin", "none"});
    }
    if (property == "scrollbar-color") {
        const std::vector<std::string> parts = words(lowered);
        return (parts.size() == 1 && parts.front() == "auto") ||
               (parts.size() == 2 && parse_color(parts[0]).ok && parse_color(parts[1]).ok);
    }
    if (property == "will-change") {
        return will_change_valid(text);
    }
    if (property == "resize") {
        return one_of(lowered, {"none", "both", "horizontal", "vertical", "block", "inline"});
    }
    if (property == "touch-action") {
        // One of the keywords or a `pan-*`/`pinch-zoom` combination (space separated). `auto`,
        // `none` and `manipulation` are the only single-keyword forms CSS allows alone; the rest
        // combine `pan-x`, `pan-y`, `pan-left`/`-right`/`-up`/`-down` and `pinch-zoom`.
        if (one_of(lowered, {"auto", "none", "manipulation"})) {
            return true;
        }
        const std::vector<std::string> parts = words(lowered);
        if (parts.empty()) {
            return false;
        }
        return std::all_of(parts.begin(), parts.end(), [](const std::string& part) {
            return one_of(part, {"pan-x", "pan-y", "pan-left", "pan-right", "pan-up", "pan-down",
                                 "pinch-zoom"});
        });
    }
    if (property == "appearance") {
        return one_of(lowered,
                      {"auto", "none", "textfield", "menulist-button", "button", "checkbox",
                       "radio", "menulist", "listbox", "meter", "progress-bar", "push-button",
                       "searchfield", "slider-horizontal", "square-button", "textarea"});
    }
    if (property == "object-fit") {
        return one_of(lowered, {"fill", "contain", "cover", "none", "scale-down"});
    }
    return object_position_valid(words(lowered));
}

const char* ui_misc_message(std::string_view property) noexcept {
    if (property == "outline" || property == "outline-width" || property == "outline-style" ||
        property == "outline-color" || property == "outline-offset") {
        return "outline takes a px width (or thin, medium, thick), a style (none, auto, solid, "
               "dashed, dotted, double, groove, ridge, inset, outset) and a colour; "
               "outline-offset takes a px length; em and rem are not resolved here";
    }
    if (property == "caret-color" || property == "accent-color") {
        return "expected auto, currentColor or a colour";
    }
    if (property == "scrollbar-width") {
        return "scrollbar-width takes one of auto, thin or none";
    }
    if (property == "scrollbar-color") {
        return "scrollbar-color takes auto or two colours (thumb then track)";
    }
    if (property == "will-change") {
        return "will-change takes auto or a comma-separated list of property names";
    }
    if (property == "resize") {
        return "resize takes one of none, both, horizontal, vertical, block or inline";
    }
    if (property == "touch-action") {
        return "touch-action takes auto, none, manipulation or a pan-*/pinch-zoom combination";
    }
    if (property == "appearance") {
        return "appearance takes auto, none or a CSS compat keyword";
    }
    if (property == "object-fit") {
        return "object-fit takes one of fill, contain, cover, none or scale-down";
    }
    return "object-position takes one to four of left, right, top, bottom, center or a "
           "length/percentage";
}

} // namespace tessera::ui::style
