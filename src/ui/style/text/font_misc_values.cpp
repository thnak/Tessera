// SPDX-License-Identifier: MIT

#include "font_misc_values.hpp"
#include "tessera/detail/text_util.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <initializer_list>
#include <string>
#include <vector>

namespace tessera::ui::style {
namespace {

using tessera::detail::lower;
using tessera::detail::trim;

bool one_of(const std::string& word, std::initializer_list<std::string_view> allowed) {
    return std::find(allowed.begin(), allowed.end(), word) != allowed.end();
}

std::vector<std::string> words(const std::string& text) {
    std::vector<std::string> out;
    std::size_t start = std::string::npos;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        const bool space =
            i == text.size() || std::isspace(static_cast<unsigned char>(text[i])) != 0;
        if (!space && start == std::string::npos) {
            start = i;
        } else if (space && start != std::string::npos) {
            out.push_back(text.substr(start, i - start));
            start = std::string::npos;
        }
    }
    return out;
}

// A non-negative number with an optional unit suffix checked by the caller: returns the unit text
// through `unit`, false when there is no leading number or it is negative or not finite.
bool number_with_unit(const std::string& word, double& value, std::string& unit) {
    char* end = nullptr;
    value = std::strtod(word.c_str(), &end);
    if (end == word.c_str() || !std::isfinite(value) || value < 0.0) {
        return false;
    }
    unit = end;
    return true;
}

bool font_stretch_valid(const std::string& value) {
    if (one_of(value,
               {"normal", "ultra-condensed", "extra-condensed", "condensed", "semi-condensed",
                "semi-expanded", "expanded", "extra-expanded", "ultra-expanded"})) {
        return true;
    }
    double number = 0.0;
    std::string unit;
    return number_with_unit(value, number, unit) && unit == "%";
}

// `none`, or `[ex-height|cap-height|ch-width|ic-width|ic-height]? [from-font | <number>]`.
bool font_size_adjust_valid(const std::string& value) {
    if (value == "none") {
        return true;
    }
    std::vector<std::string> parts = words(value);
    if (parts.size() == 2 &&
        one_of(parts[0], {"ex-height", "cap-height", "ch-width", "ic-width", "ic-height"})) {
        parts.erase(parts.begin());
    }
    if (parts.size() != 1) {
        return false;
    }
    double number = 0.0;
    std::string unit;
    return parts[0] == "from-font" || (number_with_unit(parts[0], number, unit) && unit.empty());
}

// `none`, or one to four of weight, style, small-caps, position, each at most once.
bool font_synthesis_valid(const std::string& value) {
    if (value == "none") {
        return true;
    }
    const std::vector<std::string> parts = words(value);
    if (parts.empty() || parts.size() > 4) {
        return false;
    }
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (!one_of(parts[i], {"weight", "style", "small-caps", "position"}) ||
            std::find(parts.begin(), parts.begin() + static_cast<std::ptrdiff_t>(i), parts[i]) !=
                parts.begin() + static_cast<std::ptrdiff_t>(i)) {
            return false;
        }
    }
    return true;
}

// `normal`, or a comma-separated list of `"<4-char tag>" <number>`. The tag is read from the
// original text: axis tags are case-sensitive (`wght` is not `WGHT`).
bool font_variation_settings_valid(std::string_view original) {
    std::size_t begin = 0;
    bool any = false;
    while (begin <= original.size()) {
        const std::size_t comma = original.find(',', begin);
        const std::size_t end = comma == std::string_view::npos ? original.size() : comma;
        const std::string_view entry = trim(original.substr(begin, end - begin));
        if (entry.size() < 7 || (entry[0] != '"' && entry[0] != '\'') || entry[5] != entry[0]) {
            return false;
        }
        for (const char c : entry.substr(1, 4)) {
            if (c < 0x20 || c > 0x7e) {
                return false;
            }
        }
        const std::string number(trim(entry.substr(6)));
        char* stop = nullptr;
        const double parsed = std::strtod(number.c_str(), &stop);
        if (number.empty() || stop != number.c_str() + number.size() || !std::isfinite(parsed)) {
            return false;
        }
        any = true;
        if (comma == std::string_view::npos) {
            break;
        }
        begin = comma + 1;
    }
    return any;
}

} // namespace

bool is_font_misc_property(std::string_view property) noexcept {
    return property == "font-kerning" || property == "font-optical-sizing" ||
           property == "font-size-adjust" || property == "font-stretch" ||
           property == "font-synthesis" || property == "font-variation-settings";
}

bool font_misc_value_valid(std::string_view property, std::string_view value) {
    const std::string_view text = trim(value);
    const std::string lowered = lower(text);
    if (property == "font-kerning") {
        return one_of(lowered, {"auto", "normal", "none"});
    }
    if (property == "font-optical-sizing") {
        return one_of(lowered, {"auto", "none"});
    }
    if (property == "font-size-adjust") {
        return font_size_adjust_valid(lowered);
    }
    if (property == "font-stretch") {
        return font_stretch_valid(lowered);
    }
    if (property == "font-synthesis") {
        return font_synthesis_valid(lowered);
    }
    if (property == "font-variation-settings") {
        return lowered == "normal" || font_variation_settings_valid(text);
    }
    return false;
}

const char* font_misc_message(std::string_view property) noexcept {
    if (property == "font-kerning") {
        return "font-kerning takes one of auto, normal or none";
    }
    if (property == "font-optical-sizing") {
        return "font-optical-sizing takes auto or none";
    }
    if (property == "font-size-adjust") {
        return "font-size-adjust takes none, a number or from-font, optionally after a metric "
               "keyword (ex-height, cap-height, ch-width, ic-width, ic-height)";
    }
    if (property == "font-stretch") {
        return "font-stretch takes normal, a width keyword (ultra-condensed to ultra-expanded) or "
               "a "
               "non-negative percentage";
    }
    if (property == "font-synthesis") {
        return "font-synthesis takes none or one to four of weight, style, small-caps, position";
    }
    return "font-variation-settings takes normal or a comma-separated list of \"tag\" number";
}

} // namespace tessera::ui::style
