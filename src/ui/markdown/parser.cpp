// SPDX-License-Identifier: MIT

#include "parser_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::markdown::detail {

void ParseState::diag(DiagnosticCode code, std::size_t line, std::size_t column,
                      std::string message) {
    diagnostics.push_back(Diagnostic{code, line, column, std::move(message)});
}

bool ParseState::take_block() {
    if (block_count >= kMaxMarkdownBlocks) {
        if (!block_limit_reported) {
            block_limit_reported = true;
            truncated = true;
            abort = true;
            diag(DiagnosticCode::BlockLimit, 1, 1,
                 "the document exceeds " + std::to_string(kMaxMarkdownBlocks) +
                     " blocks; the remainder is not parsed");
        }
        return false;
    }
    ++block_count;
    return true;
}

bool ParseState::take_inline() {
    if (inline_count >= kMaxMarkdownInlines) {
        if (!inline_limit_reported) {
            inline_limit_reported = true;
            truncated = true;
            diag(DiagnosticCode::InlineLimit, 1, 1,
                 "inline content exceeds " + std::to_string(kMaxMarkdownInlines) +
                     " nodes; the remainder of the paragraph is rendered as plain text");
        }
        return false;
    }
    ++inline_count;
    return true;
}

void ParseState::nesting_limit(std::size_t line, std::size_t column) {
    truncated = true;
    abort = true;
    if (!nesting_reported) {
        nesting_reported = true;
        diag(DiagnosticCode::NestingLimit, line, column,
             "block nesting exceeds " + std::to_string(kMaxMarkdownBlockNesting) + " levels");
    }
}

bool split_table_row(std::string_view line, std::vector<std::string_view>& cells) {
    cells.clear();
    std::size_t begin = 0;
    std::size_t end = line.size();
    while (begin < end && (line[begin] == ' ' || line[begin] == '\t')) {
        ++begin;
    }
    while (end > begin && (line[end - 1] == ' ' || line[end - 1] == '\t')) {
        --end;
    }
    if (begin >= end) {
        return false;
    }
    std::size_t scan = begin;
    bool saw_pipe = false;
    bool escaped = false;
    std::size_t code_run = 0;
    std::vector<std::size_t> cuts;
    for (std::size_t i = begin; i < end; ++i) {
        const char c = line[i];
        if (escaped) {
            escaped = false;
            continue;
        }
        if (c == '\\') {
            escaped = true;
            continue;
        }
        if (c == '`') {
            std::size_t run = 1;
            while (i + run < end && line[i + run] == '`') {
                ++run;
            }
            if (code_run == 0) {
                code_run = run;
            } else if (code_run == run) {
                code_run = 0;
            }
            i += run - 1;
            continue;
        }
        if (c == '|' && code_run == 0) {
            saw_pipe = true;
            cuts.push_back(i);
        }
    }
    if (!saw_pipe) {
        return false;
    }
    std::size_t start = begin;
    // Optional leading and trailing pipes are delimiters, not empty cells.
    std::vector<std::size_t> positions = cuts;
    if (!positions.empty() && positions.front() == start) {
        start = positions.front() + 1;
        positions.erase(positions.begin());
    }
    std::size_t stop = end;
    if (!positions.empty() && positions.back() == stop - 1) {
        stop = positions.back();
        positions.pop_back();
    }
    (void)scan;
    for (const std::size_t cut : positions) {
        std::string_view cell = line.substr(start, cut - start);
        while (!cell.empty() && (cell.front() == ' ' || cell.front() == '\t')) {
            cell.remove_prefix(1);
        }
        while (!cell.empty() && (cell.back() == ' ' || cell.back() == '\t')) {
            cell.remove_suffix(1);
        }
        cells.push_back(cell);
        start = cut + 1;
    }
    std::string_view last = line.substr(start, stop - start);
    while (!last.empty() && (last.front() == ' ' || last.front() == '\t')) {
        last.remove_prefix(1);
    }
    while (!last.empty() && (last.back() == ' ' || last.back() == '\t')) {
        last.remove_suffix(1);
    }
    cells.push_back(last);
    return true;
}

std::vector<Line> split_lines(std::string_view source) {
    std::vector<Line> lines;
    std::size_t line_number = 1;
    std::size_t begin = 0;
    while (begin < source.size()) {
        std::size_t end = begin;
        while (end < source.size() && source[end] != '\n' && source[end] != '\r') {
            ++end;
        }
        lines.push_back(Line{source.substr(begin, end - begin), line_number});
        if (end >= source.size()) {
            break;
        }
        if (source[end] == '\r' && end + 1 < source.size() && source[end + 1] == '\n') {
            begin = end + 2;
        } else {
            begin = end + 1;
        }
        ++line_number;
    }
    return lines;
}

} // namespace tessera::ui::markdown::detail
