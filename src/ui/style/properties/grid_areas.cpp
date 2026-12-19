// SPDX-License-Identifier: MIT
//
// `grid-template-areas` and the `grid-area` shorthand (docs/specs/grid-v1.md). The area grid is
// parsed here once so the declaration validator, `@supports` and the layout engine agree on which
// values are rectangles.

#include "grid_areas.hpp"
#include "layout/grid_values_internal.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::split_top_level;
using tessera::detail::trim;
using namespace grid_detail;

namespace {

// Reads the quoted row strings. False for anything between the strings that is not whitespace.
bool read_rows(std::string_view text, std::vector<std::string_view>& rows) {
    std::size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            ++i;
            continue;
        }
        if (c != '"' && c != '\'') {
            return false;
        }
        const std::size_t close = text.find(c, i + 1);
        if (close == std::string_view::npos) {
            return false;
        }
        rows.push_back(text.substr(i + 1, close - i - 1));
        i = close + 1;
    }
    return !rows.empty();
}

bool is_null_cell(std::string_view cell) {
    return !cell.empty() && std::all_of(cell.begin(), cell.end(), [](char c) { return c == '.'; });
}

struct Bounds {
    int row_min = 0;
    int row_max = 0;
    int column_min = 0;
    int column_max = 0;
    int cells = 0;
};

} // namespace

GridAreas parse_grid_areas(std::string_view value) {
    GridAreas result;
    const std::string_view text = trim(value);
    if (lower(text) == "none") {
        result.valid = true;
        return result;
    }
    std::vector<std::string_view> rows;
    if (!read_rows(text, rows) || rows.size() > kMaxTracks) {
        return GridAreas{};
    }
    std::vector<std::string> names;
    std::vector<Bounds> bounds;
    int columns = -1;
    int row = 0;
    for (const std::string_view row_text : rows) {
        const std::vector<std::string_view> cells = split_tokens(row_text);
        if (cells.empty() || cells.size() > kMaxTracks ||
            (columns >= 0 && cells.size() != static_cast<std::size_t>(columns))) {
            return GridAreas{};
        }
        columns = static_cast<int>(cells.size());
        int column = 0;
        for (const std::string_view cell : cells) {
            if (!is_null_cell(cell)) {
                if (!is_grid_ident(cell)) {
                    return GridAreas{};
                }
                const auto found = std::find(names.begin(), names.end(), cell);
                const std::size_t index = static_cast<std::size_t>(found - names.begin());
                if (found == names.end()) {
                    names.emplace_back(cell);
                    bounds.push_back(Bounds{row, row, column, column, 0});
                }
                Bounds& area = bounds[index];
                area.row_min = std::min(area.row_min, row);
                area.row_max = std::max(area.row_max, row);
                area.column_min = std::min(area.column_min, column);
                area.column_max = std::max(area.column_max, column);
                ++area.cells;
            }
            ++column;
        }
        ++row;
    }
    for (std::size_t i = 0; i < names.size(); ++i) {
        const Bounds& area = bounds[i];
        // A rectangle holds exactly rows * columns cells of its name, so a gap or an L shape (more
        // bounding cells than named ones) is rejected here.
        const int expected =
            (area.row_max - area.row_min + 1) * (area.column_max - area.column_min + 1);
        if (area.cells != expected) {
            return GridAreas{};
        }
        result.areas.push_back(GridArea{names[i], area.row_min + 1, area.row_max + 2,
                                        area.column_min + 1, area.column_max + 2});
    }
    result.rows = row;
    result.columns = std::max(columns, 0);
    result.valid = true;
    return result;
}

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
