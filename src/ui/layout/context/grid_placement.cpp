// SPDX-License-Identifier: MIT
//
// Placement, named lines, `grid-template-areas` and `repeat(auto-fill|auto-fit, ...)` for the grid
// context (ADR-143 slice 5; ports of `grid_placement.cpp`, `grid_lines.cpp` and
// `grid_auto_repeat.cpp`). Placement never reads an item's size, so it is the same as the
// yoga-backed subset.

#include "context/grid_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::layout::ctx::grid_detail {

namespace {

constexpr int kMaxImplicitTracks = 1000;

class Occupancy {
public:
    [[nodiscard]] bool is_free(int row, int column, int row_span, int column_span) const {
        if (row < 1 || column < 1 || row_span < 1 || column_span < 1) {
            return false;
        }
        const int last_row = std::min(row + row_span - 1, rows_);
        const int last_column = std::min(column + column_span - 1, columns_);
        for (int r = row; r <= last_row; ++r) {
            for (int c = column; c <= last_column; ++c) {
                if (cells_[static_cast<std::size_t>(r - 1) * static_cast<std::size_t>(columns_) +
                           static_cast<std::size_t>(c - 1)] != 0) {
                    return false;
                }
            }
        }
        return true;
    }

    void mark(int row, int column, int row_span, int column_span) {
        if (!ensure(row + row_span - 1, column + column_span - 1)) {
            return;
        }
        for (int r = row; r < row + row_span; ++r) {
            for (int c = column; c < column + column_span; ++c) {
                cells_[static_cast<std::size_t>(r - 1) * static_cast<std::size_t>(columns_) +
                       static_cast<std::size_t>(c - 1)] = 1;
            }
        }
    }

private:
    [[nodiscard]] bool ensure(int rows, int columns) {
        if (rows <= rows_ && columns <= columns_) {
            return true;
        }
        const int next_rows = std::max(rows, rows_);
        const int next_columns = std::max(columns, columns_);
        const std::size_t row_count = static_cast<std::size_t>(next_rows);
        const std::size_t column_count = static_cast<std::size_t>(next_columns);
        if (row_count != 0 && column_count > std::numeric_limits<std::size_t>::max() / row_count) {
            return false;
        }
        std::vector<std::uint8_t> next(row_count * column_count, 0);
        for (int row = 0; row < rows_; ++row) {
            for (int column = 0; column < columns_; ++column) {
                next[static_cast<std::size_t>(row) * column_count +
                     static_cast<std::size_t>(column)] =
                    cells_[static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_) +
                           static_cast<std::size_t>(column)];
            }
        }
        cells_ = std::move(next);
        rows_ = next_rows;
        columns_ = next_columns;
        return true;
    }

    std::vector<std::uint8_t> cells_;
    int rows_ = 0;
    int columns_ = 0;
};

int resolve_grid_line(int line, int explicit_count) {
    if (line > 0) {
        return line;
    }
    if (line < 0) {
        return std::max(1, explicit_count + 2 + line);
    }
    return 0;
}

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

void GridLayout::read_areas() {
    columns_.explicit_count = static_cast<int>(columns_.explicit_tracks.size());
    rows_.explicit_count = static_cast<int>(rows_.explicit_tracks.size());
    const style::GridAreas& areas = parsed().areas;
    if (!areas.valid || areas.areas.empty()) {
        return;
    }
    columns_.explicit_count = std::max(columns_.explicit_count, areas.columns);
    rows_.explicit_count = std::max(rows_.explicit_count, areas.rows);
    columns_.line_names.resize(static_cast<std::size_t>(columns_.explicit_count) + 1);
    rows_.line_names.resize(static_cast<std::size_t>(rows_.explicit_count) + 1);
    for (const style::GridArea& area : areas.areas) {
        add_area_lines(columns_.line_names, area.column_start, area.column_end, area.name);
        add_area_lines(rows_.line_names, area.row_start, area.row_end, area.name);
    }
}

void GridLayout::resolve_named_lines() {
    for (Item& item : items_) {
        resolve_axis(item.column, columns_.line_names, columns_.explicit_count);
        resolve_axis(item.row, rows_.line_names, rows_.explicit_count);
    }
}

void GridLayout::place_items() {
    resolve_named_lines();
    const int explicit_columns = columns_.explicit_count;
    const int explicit_rows = rows_.explicit_count;

    for (Item& item : items_) {
        item.column_span = std::max(1, item.column.span);
        item.row_span = std::max(1, item.row.span);

        const int column_start = resolve_grid_line(item.column.start, explicit_columns);
        const int column_end = resolve_grid_line(item.column.end, explicit_columns);
        if (column_start > 0) {
            item.column_start = column_start;
            item.column_auto = false;
            if (column_end > column_start) {
                item.column_span = column_end - column_start;
            }
        } else if (column_end > 0) {
            item.column_start = std::max(1, column_end - item.column_span);
            item.column_auto = false;
        }

        const int row_start = resolve_grid_line(item.row.start, explicit_rows);
        const int row_end = resolve_grid_line(item.row.end, explicit_rows);
        if (row_start > 0) {
            item.row_start = row_start;
            item.row_auto = false;
            if (row_end > row_start) {
                item.row_span = row_end - row_start;
            }
        } else if (row_end > 0) {
            item.row_start = std::max(1, row_end - item.row_span);
            item.row_auto = false;
        }
    }

    Occupancy occupied;

    const auto clamp_line = [](int& line, int span) {
        if (line < 1) {
            line = 1;
        }
        line = std::min(line, std::max(1, kMaxImplicitTracks - span + 1));
    };
    for (Item& item : items_) {
        item.column_span = std::min(item.column_span, kMaxImplicitTracks);
        item.row_span = std::min(item.row_span, kMaxImplicitTracks);
        if (!item.column_auto) {
            clamp_line(item.column_start, item.column_span);
        }
        if (!item.row_auto) {
            clamp_line(item.row_start, item.row_span);
        }
    }

    for (Item& item : items_) {
        if (!item.column_auto && !item.row_auto) {
            occupied.mark(item.row_start, item.column_start, item.row_span, item.column_span);
        }
    }

    const auto place_locked_to_row = [&occupied](Item& item) {
        const int last_start = std::max(1, kMaxImplicitTracks - item.column_span + 1);
        int column = 1;
        while (column < last_start &&
               !occupied.is_free(item.row_start, column, item.row_span, item.column_span)) {
            ++column;
        }
        item.column_start = column;
        item.column_auto = false;
        occupied.mark(item.row_start, item.column_start, item.row_span, item.column_span);
    };
    const auto place_locked_to_column = [&occupied](Item& item) {
        const int last_start = std::max(1, kMaxImplicitTracks - item.row_span + 1);
        int row = 1;
        while (row < last_start &&
               !occupied.is_free(row, item.column_start, item.row_span, item.column_span)) {
            ++row;
        }
        item.row_start = row;
        item.row_auto = false;
        occupied.mark(item.row_start, item.column_start, item.row_span, item.column_span);
    };
    for (Item& item : items_) {
        if (column_flow_ && !item.column_auto && item.row_auto) {
            place_locked_to_column(item);
        } else if (!column_flow_ && item.column_auto && !item.row_auto) {
            place_locked_to_row(item);
        }
    }

    int column_count = std::max(explicit_columns, 1);
    int row_count = std::max(explicit_rows, 1);
    for (const Item& item : items_) {
        if (!item.column_auto) {
            column_count = std::max(column_count, item.column_start + item.column_span - 1);
        }
        if (!item.row_auto) {
            row_count = std::max(row_count, item.row_start + item.row_span - 1);
        }
    }
    column_count = std::min(column_count, kMaxImplicitTracks);
    row_count = std::min(row_count, kMaxImplicitTracks);

    for (Item& item : items_) {
        if (item.column_auto && item.column_span > column_count) {
            item.column_span = column_count;
        }
        if (item.row_auto && item.row_span > row_count) {
            item.row_span = row_count;
        }
    }

    int cursor_row = 1;
    int cursor_column = 1;
    for (Item& item : items_) {
        if (item.column_auto == false && item.row_auto == false) {
            continue;
        }
        if (dense_) {
            cursor_row = 1;
            cursor_column = 1;
        }
        if (column_flow_ && !item.row_auto) {
            if (item.row_start < cursor_row) {
                ++cursor_column;
            }
            cursor_row = item.row_start;
            while (!occupied.is_free(cursor_row, cursor_column, item.row_span, item.column_span)) {
                ++cursor_column;
            }
            item.column_start = cursor_column;
        } else if (!column_flow_ && !item.column_auto) {
            if (item.column_start < cursor_column) {
                ++cursor_row;
            }
            cursor_column = item.column_start;
            while (!occupied.is_free(cursor_row, cursor_column, item.row_span, item.column_span)) {
                ++cursor_row;
            }
            item.row_start = cursor_row;
        } else if (column_flow_) {
            while (true) {
                if (item.row_span > row_count) {
                    cursor_row = std::min(cursor_row, row_count);
                    break;
                }
                if (cursor_row + item.row_span - 1 > row_count) {
                    ++cursor_column;
                    cursor_row = 1;
                    continue;
                }
                if (occupied.is_free(cursor_row, cursor_column, item.row_span, item.column_span)) {
                    break;
                }
                ++cursor_row;
            }
            item.row_start = cursor_row;
            item.column_start = cursor_column;
            cursor_row += item.row_span;
        } else {
            while (true) {
                if (item.column_span > column_count) {
                    cursor_column = 1;
                    break;
                }
                if (cursor_column + item.column_span - 1 > column_count) {
                    ++cursor_row;
                    cursor_column = 1;
                    continue;
                }
                if (occupied.is_free(cursor_row, cursor_column, item.row_span, item.column_span)) {
                    break;
                }
                ++cursor_column;
            }
            item.row_start = cursor_row;
            item.column_start = cursor_column;
            cursor_column += item.column_span;
        }
        item.row_auto = false;
        item.column_auto = false;
        occupied.mark(item.row_start, item.column_start, item.row_span, item.column_span);
    }

    columns_.count = std::max(explicit_columns, 1);
    rows_.count = std::max(explicit_rows, 1);
    for (const Item& item : items_) {
        columns_.count = std::max(columns_.count, item.column_start + item.column_span - 1);
        rows_.count = std::max(rows_.count, item.row_start + item.row_span - 1);
    }
    columns_.count = std::min(columns_.count, kMaxImplicitTracks);
    rows_.count = std::min(rows_.count, kMaxImplicitTracks);
}

} // namespace tessera::ui::layout::ctx::grid_detail
