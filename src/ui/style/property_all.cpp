// SPDX-License-Identifier: MIT

#include "property_all.hpp"
#include "tessera/detail/text_util.hpp"

#include <string>
#include <utility>

namespace tessera::ui::style {

bool is_css_wide_keyword(std::string_view value) {
    const std::string lowered = tessera::detail::lower(tessera::detail::trim(value));
    return lowered == "initial" || lowered == "inherit" || lowered == "unset" ||
           lowered == "revert" || lowered == "revert-layer";
}

PropertyExpansionResult expand_all_shorthand(const Declaration& declaration,
                                             std::span<const std::string_view> longhands) {
    PropertyExpansionResult result;
    if (!is_css_wide_keyword(declaration.value)) {
        result.diagnostics.push_back(
            StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset, "all",
                            "all takes one of initial, inherit, unset, revert or revert-layer"});
        return result;
    }
    const std::string keyword = tessera::detail::lower(tessera::detail::trim(declaration.value));
    result.declarations.reserve(longhands.size());
    for (const std::string_view name : longhands) {
        // `direction` is excluded by CSS; the `-webkit-` names are registry aliases that fold to
        // a canonical longhand already in the list.
        if (name == "direction" || name.starts_with('-')) {
            continue;
        }
        result.declarations.push_back(
            Declaration{std::string(name), keyword, declaration.important, declaration.offset});
    }
    return result;
}

} // namespace tessera::ui::style
