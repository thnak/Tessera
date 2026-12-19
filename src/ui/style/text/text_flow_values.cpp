// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "text_flow_values.hpp"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

namespace tessera::ui::style {
namespace {

bool one_of(std::string_view value, std::initializer_list<std::string_view> keywords) {
    for (const std::string_view keyword : keywords) {
        if (value == keyword) {
            return true;
        }
    }
    return false;
}

// `<number>` then an optional unit from `units`; a bare number is valid only when it is zero.
// `allow_negative` admits a leading minus. Percentages are not in `units`: the indent of a percent
// needs the containing block, which a text style does not have.
bool length_with_units(const std::string& token, bool allow_negative) {
    if (token.empty()) {
        return false;
    }
    char* end = nullptr;
    const float number = std::strtof(token.c_str(), &end);
    if (end == token.c_str() || !std::isfinite(number) || (number < 0.0f && !allow_negative)) {
        return false;
    }
    const std::string_view unit(end);
    if (unit.empty()) {
        return number == 0.0f;
    }
    return one_of(unit, {"px", "em", "rem"});
}

bool line_clamp_valid(const std::string& token) {
    if (token == "none") {
        return true;
    }
    if (token.empty() || token.size() > 5) {
        return false;
    }
    for (const char c : token) {
        if (std::isdigit(static_cast<unsigned char>(c)) == 0) {
            return false;
        }
    }
    return std::atoi(token.c_str()) >= 1;
}

} // namespace

bool is_text_flow_property(std::string_view property) {
    return one_of(property, {"overflow-wrap", "word-break", "hyphens", "text-wrap", "text-indent",
                             "line-clamp", "white-space", "white-space-collapse", "text-transform",
                             "text-overflow"});
}

bool text_flow_value_valid(std::string_view property, std::string_view value) {
    const std::string token = tessera::detail::lower(tessera::detail::trim(value));
    if (one_of(token, {"inherit", "initial", "unset", "revert", "revert-layer"})) {
        return true;
    }
    if (property == "white-space") {
        return one_of(token, {"normal", "nowrap", "pre", "pre-wrap", "pre-line", "break-spaces"});
    }
    if (property == "white-space-collapse") {
        return one_of(token,
                      {"collapse", "preserve", "breaks", "preserve-breaks", "preserve-spaces"});
    }
    if (property == "text-transform") {
        return one_of(token, {"none", "capitalize", "uppercase", "lowercase"});
    }
    if (property == "text-overflow") {
        // One value only: the two-value `<overflow> <side>` form is not implemented (the registry
        // rejects it too, docs/design/text.md section 6.3).
        return one_of(token, {"clip", "ellipsis"});
    }
    if (property == "overflow-wrap") {
        return one_of(token, {"normal", "anywhere", "break-word"});
    }
    if (property == "word-break") {
        return one_of(token, {"normal", "break-all", "keep-all", "break-word"});
    }
    if (property == "hyphens") {
        return one_of(token, {"none", "manual", "auto"});
    }
    if (property == "text-wrap") {
        return one_of(token, {"wrap", "nowrap", "balance", "pretty", "stable"});
    }
    if (property == "text-indent") {
        return length_with_units(token, true);
    }
    return line_clamp_valid(token);
}

std::string text_flow_message(std::string_view property) {
    if (property == "white-space-collapse") {
        return "white-space-collapse takes collapse or preserve";
    }
    if (property == "overflow-wrap") {
        return "overflow-wrap takes normal, anywhere or break-word";
    }
    if (property == "word-break") {
        return "word-break takes normal, break-all, keep-all or break-word";
    }
    if (property == "hyphens") {
        return "hyphens takes none, manual or auto";
    }
    if (property == "text-wrap") {
        return "text-wrap takes wrap, nowrap, balance, pretty or stable";
    }
    if (property == "text-indent") {
        return "text-indent takes one length in px, em or rem; percentages, hanging and each-line "
               "are not supported in V1";
    }
    return "line-clamp takes none or a positive integer";
}

} // namespace tessera::ui::style
