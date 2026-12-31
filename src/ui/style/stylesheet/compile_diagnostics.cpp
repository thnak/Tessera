// SPDX-License-Identifier: MIT

#include "compile_diagnostics.hpp"
#include "tessera/detail/text_util.hpp"

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>

namespace tessera::ui::style::detail {
namespace {

// A length that keeps a constant or a context-dependent math function: what neither typing keeps (a
// percentage mixed with another unit) would otherwise do nothing, silently. `var()`, `env()` and
// `anchor()` resolve later.
bool is_box_length(std::string_view property) {
    constexpr std::string_view kNames[] = {
        "width",       "height",       "min-width",   "min-height",    "max-width",
        "max-height",  "margin-top",   "margin-left", "margin-right",  "margin-bottom",
        "padding-top", "padding-left", "top",         "padding-right", "padding-bottom",
        "right",       "bottom",       "left",        "row-gap",       "column-gap",
        "flex-basis",  "font-size"};
    return std::find(std::begin(kNames), std::end(kNames), property) != std::end(kNames);
}

} // namespace

void diagnose_nesting(const StyleSheet& sheet, std::vector<StyleDiagnostic>& out) {
    for (const std::size_t offset : sheet.nested) {
        out.push_back(StyleDiagnostic{
            StyleDiagnosticKind::InvalidAtRule, offset, "nesting",
            "CSS nesting is not supported: a rule or at-rule inside a declaration block is "
            "ignored; emit flat CSS"});
    }
}

void diagnose_unfolded_math(const std::vector<Declaration>& declarations,
                            std::vector<StyleDiagnostic>& out) {
    for (const Declaration& declaration : declarations) {
        if (declaration.typed.tag != ValueTag::None || !is_box_length(declaration.property)) {
            continue;
        }
        const std::string value = tessera::detail::lower(declaration.value);
        if ((value.find("calc(") == std::string::npos && value.find("min(") == std::string::npos &&
             value.find("max(") == std::string::npos &&
             value.find("clamp(") == std::string::npos) ||
            value.find("minmax(") != std::string::npos || value.find("var(") != std::string::npos ||
            value.find("env(") != std::string::npos || value.find("anchor") != std::string::npos) {
            continue;
        }
        out.push_back(StyleDiagnostic{
            StyleDiagnosticKind::UnsupportedValue, declaration.offset, declaration.property,
            "this math function has no effect: a percentage cannot be mixed with another unit "
            "here (except in font-size), and the operands must add up to a length"});
    }
}

} // namespace tessera::ui::style::detail
