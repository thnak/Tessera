// SPDX-License-Identifier: MIT
//
// Item placement for the CSS Grid subset (docs/specs/grid-v1.md section 3). `grid-auto-flow` picks
// the cursor direction; `dense` restarts the cursor at the first cell for every auto-placed item so
// it backfills holes, and sparse packing never moves the cursor backwards.

#include "grid_engine.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <utility>
#include <vector>

namespace tessera::ui::layout::detail {
namespace {

// The implicit grid is capped at the same track count a template may declare (1000,
// docs/specs/grid-v1.md section 3.3). Placement clamps every span to this before touching the
// occupancy grid, so a hostile `span 100000` costs at most a 1000x1000 grid, never 10^10 bytes.
constexpr int kMaxImplicitTracks = 1000;

// Sparse occupancy grid over the implicit grid. 1-based rows/columns keep the placement code
// aligned with CSS line numbers.
class Occupancy {
public:
    [[nodiscard]] bool is_free(int row, int column, int row_span, int column_span) const {
        if (row < 1 || column < 1 || row_span < 1 || column_span < 1) {
            return false;
        }
        // Cells past the marked extent are free, but a span that starts inside it can still overlap
        // a marked cell, so only the part beyond the extent is skipped. (Dense packing revisits
        // earlier cells, which makes this matter.)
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
            return; // refused an unbounded allocation; nothing is marked rather than writing OOB
        }
        for (int r = row; r < row + row_span; ++r) {
            for (int c = column; c < column + column_span; ++c) {
                cells_[static_cast<std::size_t>(r - 1) * static_cast<std::size_t>(columns_) +
                       static_cast<std::size_t>(c - 1)] = 1;
            }
        }
    }

private:
    // Grows the grid to cover `rows` x `columns`. Both callers clamp to `kMaxImplicitTracks` first,
    // so no `rows * columns` product can overflow `size_t`; the checked multiply is the last line
    // of defence against a future caller that forgets. Returns false when the product would
    // overflow, leaving the grid at its current extent (the caller then marks nothing).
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

} // namespace

int resolve_grid_line(int line, int explicit_count) {
    if (line > 0) {
        return line;
    }
    if (line < 0) {
        return std::max(1, explicit_count + 2 + line);
    }
    return 0;
}

void GridEngine::place_items() {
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

    // The cap on any one row/column extent, so a hostile line number (`grid-column: 100000`) cannot
    // index the pre-placement loops below past the documented implicit-grid bound.
    const auto clamp_line = [](int& line, int span) {
        if (line < 1) {
            line = 1;
        }
        line = std::min(line, std::max(1, kMaxImplicitTracks - span + 1));
    };
    for (Item& item : items_) {
        // A span longer than the whole implicit grid is clamped before it can be marked or
        // searched: CSS caps an auto-placed item's span at the explicit grid, and the cap here
        // keeps the occupancy grid bounded for a pinned item too.
        item.column_span = std::min(item.column_span, kMaxImplicitTracks);
        item.row_span = std::min(item.row_span, kMaxImplicitTracks);
        if (!item.column_auto) {
            clamp_line(item.column_start, item.column_span);
        }
        if (!item.row_auto) {
            clamp_line(item.row_start, item.row_span);
        }
    }

    // 1. Items pinned on both axes, marked before any cursor placement so the cursor sees them.
    for (Item& item : items_) {
        if (!item.column_auto && !item.row_auto) {
            occupied.mark(item.row_start, item.column_start, item.row_span, item.column_span);
        }
    }

    // 2. Items whose line on the *cross* axis of the flow is definite (CSS Grid 1, 8.5 step 2: a
    // row definite item in a `row` flow, a column definite item in a `column` flow) fill the first
    // free position on the other axis before any cursor placement. An item definite only on the
    // flow's own axis is not pre-placed: it is placed in document order by the cursor pass below,
    // so `grid-column: 1 / 3` on a later item no longer jumps ahead of the items before it.
    // A locked item searches only within the capped grid: past `last_start` every position would
    // reach past the cap, so it takes the last in-grid position and overflows there. That bounds
    // the search and the grid's extent for a hostile span.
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

    // 3. Implicit grid size known before the cursor pass. The definite lines were clamped above, so
    // the implicit grid never exceeds `kMaxImplicitTracks` on either axis (docs/specs/grid-v1.md
    // section 3.3); a hostile `grid-column: 1 / span 100000` therefore spans at most the whole
    // grid.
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

    // Every auto-placed item's span is capped at the track count it packs against (CSS Grid 1, 8.5:
    // an auto-placed item does not extend the grid). Doing it here, before the cursor pass, means
    // the loop below never sees a span it cannot satisfy.
    for (Item& item : items_) {
        if (item.column_auto && item.column_span > column_count) {
            item.column_span = column_count;
        }
        if (item.row_auto && item.row_span > row_count) {
            item.row_span = row_count;
        }
    }

    // 4. Auto-placement cursor. Sparse packing: the cursor never moves backwards. Dense packing
    // (CSS Grid 1, 8.5 step 4) restarts it at the first cell before every item, so an item takes
    // the first hole it fits in, which can move it ahead of items before it in document order.
    int cursor_row = 1;
    int cursor_column = 1;
    for (Item& item : items_) {
        if (item.column_auto == false && item.row_auto == false) {
            continue; // already placed (both axes definite, or pre-placed above)
        }
        if (dense_) {
            cursor_row = 1;
            cursor_column = 1;
        }
        if (column_flow_ && !item.row_auto) {
            // Definite row, auto column (CSS Grid 1, 8.5 step 4): the cursor takes the item's row;
            // a row before the cursor's starts the next column.
            if (item.row_start < cursor_row) {
                ++cursor_column;
            }
            cursor_row = item.row_start;
            while (!occupied.is_free(cursor_row, cursor_column, item.row_span, item.column_span)) {
                ++cursor_column;
            }
            item.column_start = cursor_column;
        } else if (!column_flow_ && !item.column_auto) {
            // Definite column, auto row: the cursor takes the item's column; a column before the
            // cursor's starts the next row.
            if (item.column_start < cursor_column) {
                ++cursor_row;
            }
            cursor_column = item.column_start;
            while (!occupied.is_free(cursor_row, cursor_column, item.row_span, item.column_span)) {
                ++cursor_row;
            }
            item.row_start = cursor_row;
        } else if (column_flow_) {
            // The exit condition does not trust `row_count` to be satisfiable: an item whose span
            // still exceeds it is pinned to the first free row of the current column rather than
            // wrapping forever. (The clamp above normally makes this unreachable.)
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
            // Same guarantee on the row-flow axis: an unsatisfiable span breaks out, clamped to the
            // current row's first column.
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

    // 5. Final implicit grid size, capped like the pre-pass. Every start was clamped above, so this
    // only caps the explicit count itself; the track-sizing arrays stay bounded
    // (docs/specs/grid-v1.md section 3.3).
    columns_.count = std::max(explicit_columns, 1);
    rows_.count = std::max(explicit_rows, 1);
    for (const Item& item : items_) {
        columns_.count = std::max(columns_.count, item.column_start + item.column_span - 1);
        rows_.count = std::max(rows_.count, item.row_start + item.row_span - 1);
    }
    columns_.count = std::min(columns_.count, kMaxImplicitTracks);
    rows_.count = std::min(rows_.count, kMaxImplicitTracks);
}

} // namespace tessera::ui::layout::detail
