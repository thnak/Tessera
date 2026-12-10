// SPDX-License-Identifier: MIT
//
// Named grid lines and `grid-template-areas` for the CSS Grid subset (docs/specs/grid-v1.md section
// 3.2): the area grid contributes explicit tracks and `<area>-start`/`<area>-end` line names, and
// every item's named `grid-column`/`grid-row` sides are resolved to plain line numbers before the
// placement pass runs, so placement itself never sees a name.

#include "grid_engine.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::layout::detail {
namespace {

using Names = std::vector<std::vector<std::string>>;

bool has_name(const std::vector<std::string>& names, std::string_view name) {
    return std::find(names.begin(), names.end(), name) != names.end();
}

int count_named(const Names& names, std::string_view name) {
    int count = 0;
    for (const auto& line : names) {
        count += has_name(line, name) ? 1 : 0;
    }
    return count;
}

// The line carrying `name` for the `n`th time, counting from the start (n > 0) or the end (n < 0).
// A positive count past the last named line lands on implicit lines, all of which are assumed to
// carry the name (CSS Grid 1, 8.3); a negative one is clamped to line 1.
int named_line(const Names& names, std::string_view name, int n, int explicit_count) {
    const int lines = static_cast<int>(names.size());
    int seen = 0;
    if (n > 0) {
        for (int i = 0; i < lines; ++i) {
            if (has_name(names[static_cast<std::size_t>(i)], name) && ++seen == n) {
                return i + 1;
            }
        }
        return explicit_count + 1 + (n - seen);
    }
    for (int i = lines - 1; i >= 0; --i) {
        if (has_name(names[static_cast<std::size_t>(i)], name) && ++seen == -n) {
            return i + 1;
        }
    }
    return 1;
}

// One named side. With no integer (`n == 0`) and no line of that name, an area of that name
// supplies its `-start` (start side) or `-end` (end side) line.
int resolve_side(const Names& names, const std::string& name, int n, bool is_end,
                 int explicit_count) {
    if (n == 0) {
        if (count_named(names, name) == 0) {
            const std::string implicit = name + (is_end ? "-end" : "-start");
            if (count_named(names, implicit) > 0) {
                return named_line(names, implicit, 1, explicit_count);
            }
        }
        n = 1;
    }
    return named_line(names, name, n, explicit_count);
}

void resolve_span_name(style::GridLine& line, const Names& names, int explicit_count) {
    const int count = std::max(1, line.span);
    const int start = resolve_grid_line(line.start, explicit_count);
    const int end = resolve_grid_line(line.end, explicit_count);
    const int lines = static_cast<int>(names.size());
    if (start > 0 && end <= 0) {
        int seen = 0;
        line.end = 0;
        for (int index = start + 1; index <= lines; ++index) {
            if (has_name(names[static_cast<std::size_t>(index - 1)], line.span_name) &&
                ++seen == count) {
                line.end = index;
                break;
            }
        }
        if (line.end == 0) {
            line.end = std::max(start, explicit_count + 1) + (count - seen);
        }
    } else if (end > 0 && start <= 0) {
        int seen = 0;
        line.start = 1;
        for (int index = std::min(end - 1, lines); index >= 1; --index) {
            if (has_name(names[static_cast<std::size_t>(index - 1)], line.span_name) &&
                ++seen == count) {
                line.start = index;
                break;
            }
        }
    } else {
        // An automatic position with a named span counts as `span 1` (CSS Grid 1, 8.3.1).
        line.span = 1;
    }
    line.span_name.clear();
}

void resolve_axis(style::GridLine& line, const Names& names, int explicit_count) {
    if (!line.start_name.empty()) {
        line.start = resolve_side(names, line.start_name, line.start, false, explicit_count);
        line.start_name.clear();
    }
    if (!line.end_name.empty()) {
        line.end = resolve_side(names, line.end_name, line.end, true, explicit_count);
        line.end_name.clear();
    }
    if (!line.span_name.empty()) {
        resolve_span_name(line, names, explicit_count);
    }
}

// Idempotent: the auto-repeat expansion re-derives the area lines on a grid that already has them.
void add_area_lines(Names& names, int first_line, int last_line, const std::string& area) {
    const auto add = [&names](int line, std::string name) {
        auto& at = names[static_cast<std::size_t>(line - 1)];
        if (std::find(at.begin(), at.end(), name) == at.end()) {
            at.push_back(std::move(name));
        }
    };
    add(first_line, area + "-start");
    add(last_line, area + "-end");
}

} // namespace

void GridEngine::parse_areas() {
    columns_.explicit_count = static_cast<int>(columns_.explicit_tracks.size());
    rows_.explicit_count = static_cast<int>(rows_.explicit_tracks.size());
    const auto value = container_.style.find(style::PropertyId::GridTemplateAreas);
    if (value == nullptr) {
        return;
    }
    const style::GridAreas areas = style::parse_grid_areas(*value);
    if (!areas.valid || areas.areas.empty()) {
        return;
    }
    // The area grid is part of the explicit grid: tracks past the template list are sized by
    // `grid-auto-columns`/`grid-auto-rows`.
    columns_.explicit_count = std::max(columns_.explicit_count, areas.columns);
    rows_.explicit_count = std::max(rows_.explicit_count, areas.rows);
    columns_.line_names.resize(static_cast<std::size_t>(columns_.explicit_count) + 1);
    rows_.line_names.resize(static_cast<std::size_t>(rows_.explicit_count) + 1);
    for (const style::GridArea& area : areas.areas) {
        add_area_lines(columns_.line_names, area.column_start, area.column_end, area.name);
        add_area_lines(rows_.line_names, area.row_start, area.row_end, area.name);
    }
}

void GridEngine::resolve_named_lines() {
    for (Item& item : items_) {
        resolve_axis(item.column, columns_.line_names, columns_.explicit_count);
        resolve_axis(item.row, rows_.line_names, rows_.explicit_count);
    }
}

} // namespace tessera::ui::layout::detail
