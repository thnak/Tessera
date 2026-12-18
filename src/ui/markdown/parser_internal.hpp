// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/markdown/document.hpp"
#include "tessera/ui/markdown/parser.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::markdown::detail {

struct ParseState {
    std::vector<Diagnostic> diagnostics;
    bool truncated = false;
    bool abort = false;
    bool block_limit_reported = false;
    bool nesting_reported = false;
    bool inline_limit_reported = false;
    bool inline_nesting_reported = false;
    bool table_limit_reported = false;
    std::size_t block_count = 0;
    std::size_t inline_count = 0;
    std::size_t inline_depth = 0;

    void diag(DiagnosticCode code, std::size_t line, std::size_t column, std::string message);
    // Reserves one block slot; reports BlockLimit once and aborts the parse at the cap.
    bool take_block();
    // Reserves one inline node slot; reports InlineLimit once without aborting further parsing.
    bool take_inline();
    void nesting_limit(std::size_t line, std::size_t column);
};

struct Line {
    std::string_view text;
    std::size_t number = 1; // 1-based source line
};

// Parses the inline content of one text block (paragraph/heading/table cell). The joined text uses
// '\n' between source lines; `start_line`/`start_column` locate the first byte for diagnostics.
std::vector<Inline> parse_inlines(ParseState& state, std::string_view text, std::size_t start_line,
                                  std::size_t start_column, bool allow_links);

// Block parsing over a vector of lines (indent-stripped views into the source). `depth` is the
// current block nesting level.
std::vector<Block> parse_blocks(ParseState& state, const std::vector<Line>& lines, int depth);

// Splits a Markdown source into normalized lines (CR/LF/CRLF handled; the trailing empty line after
// a final newline is kept only as a blank line when meaningful).
std::vector<Line> split_lines(std::string_view source);

// A table row split on unescaped pipes outside code spans; empty optional when no pipe is present.
bool split_table_row(std::string_view line, std::vector<std::string_view>& cells);

} // namespace tessera::ui::markdown::detail
