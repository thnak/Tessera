// SPDX-License-Identifier: MIT
//
// The `grid-area` shorthand (docs/specs/grid-v1.md section 3.2). The `grid-template-areas` grid
// parser lives in the layout area (`layout/grid_template_areas.cpp`).

#include "grid_areas.hpp"
#include "layout/grid_values_internal.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::split_top_level;
using tessera::detail::trim;
using namespace grid_detail;

namespace {

bool is_ident_side(std::string_view part) {
    return is_grid_ident(trim(part));
}

} // namespace

PropertyExpansionResult expand_grid_area_shorthand(const Declaration& declaration) {
    PropertyExpansionResult result;
    const std::vector<std::string_view> parts = split_top_level(trim(declaration.value), '/');
    bool ok = !parts.empty() && parts.size() <= 4;
    for (const std::string_view part : parts) {
        ok = ok && parse_grid_line(part).valid;
    }
    if (!ok) {
        result.diagnostics.push_back(
            StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset, "grid-area",
                            "grid-area takes one to four <line> values separated by /"});
        return result;
    }
    // An omitted side copies the matching start when that is a name, otherwise it is `auto`.
    const auto side = [&](std::size_t index, const std::string& copy_from) -> std::string {
        if (index < parts.size()) {
            return std::string(trim(parts[index]));
        }
        return is_ident_side(copy_from) ? copy_from : "auto";
    };
    const std::string row_start = std::string(trim(parts[0]));
    const std::string column_start = side(1, row_start);
    const std::string row_end = side(2, row_start);
    const std::string column_end = side(3, column_start);
    for (const auto& [property, value] :
         {std::pair<const char*, std::string>{"grid-row", row_start + " / " + row_end},
          std::pair<const char*, std::string>{"grid-column", column_start + " / " + column_end}}) {
        Declaration longhand = declaration;
        longhand.property = property;
        longhand.value = value;
        result.declarations.push_back(std::move(longhand));
    }
    return result;
}

} // namespace tessera::ui::style
