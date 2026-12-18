// SPDX-License-Identifier: MIT

#include "parser_blocks_internal.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::markdown::detail {
namespace {

bool table_delimiter_cell(std::string_view cell, TableAlign& align) {
    cell = trim(cell);
    bool left = false;
    bool right = false;
    if (!cell.empty() && cell.front() == ':') {
        left = true;
        cell.remove_prefix(1);
    }
    if (!cell.empty() && cell.back() == ':') {
        right = true;
        cell.remove_suffix(1);
    }
    if (cell.empty()) {
        return false;
    }
    for (char c : cell) {
        if (c != '-') {
            return false;
        }
    }
    align = left && right ? TableAlign::Center
            : left        ? TableAlign::Start
            : right       ? TableAlign::End
                          : TableAlign::Start;
    return true;
}

} // namespace

std::optional<Block> try_table(ParseState& state, const std::vector<Line>& lines, std::size_t i,
                               std::size_t end, std::size_t& next_i) {
    if (i + 1 >= end) {
        return std::nullopt;
    }
    std::vector<std::string_view> header;
    std::vector<std::string_view> delimiter;
    if (!split_table_row(lines[i].text, header) || !split_table_row(lines[i + 1].text, delimiter)) {
        return std::nullopt;
    }
    if (header.empty() || header.size() != delimiter.size()) {
        if (split_table_row(lines[i + 1].text, delimiter)) {
            state.diag(DiagnosticCode::MalformedTable, lines[i].number, 1,
                       "a table header and delimiter row must have the same number of cells");
        }
        return std::nullopt;
    }
    if (header.size() > kMaxMarkdownTableColumns) {
        state.truncated = true;
        state.diag(DiagnosticCode::TableLimit, lines[i].number, 1,
                   "a table may have at most " + std::to_string(kMaxMarkdownTableColumns) +
                       " columns");
        return std::nullopt;
    }
    Block block;
    block.kind = BlockKind::Table;
    block.align.reserve(header.size());
    for (const std::string_view cell : delimiter) {
        TableAlign align = TableAlign::Start;
        if (!table_delimiter_cell(cell, align)) {
            state.diag(DiagnosticCode::MalformedTable, lines[i + 1].number, 1,
                       "a table delimiter cell must be `---`, `:--`, `--:` or `:-:`");
            return std::nullopt;
        }
        block.align.push_back(align);
    }
    const auto fill_row = [&](std::size_t row_line, const std::vector<std::string_view>& cells,
                              TableRow& row) {
        row.cells.resize(header.size());
        for (std::size_t c = 0; c < header.size(); ++c) {
            const std::string_view text = c < cells.size() ? cells[c] : std::string_view{};
            row.cells[c].inlines = parse_inlines(state, text, lines[row_line].number, 1, true);
        }
    };
    TableRow header_row;
    fill_row(i, header, header_row);
    block.rows.push_back(std::move(header_row));
    std::size_t row = i + 2;
    while (row < end) {
        if (is_blank(lines[row].text) || starts_block_here(lines[row].text)) {
            break;
        }
        std::vector<std::string_view> cells;
        if (!split_table_row(lines[row].text, cells)) {
            break;
        }
        if (block.rows.size() >= kMaxMarkdownTableRows) {
            state.truncated = true;
            if (!state.table_limit_reported) {
                state.table_limit_reported = true;
                state.diag(DiagnosticCode::TableLimit, lines[row].number, 1,
                           "a table may have at most " + std::to_string(kMaxMarkdownTableRows) +
                               " rows");
            }
            break;
        }
        TableRow table_row;
        fill_row(row, cells, table_row);
        block.rows.push_back(std::move(table_row));
        ++row;
    }
    next_i = row;
    return block;
}

} // namespace tessera::ui::markdown::detail
