// SPDX-License-Identifier: MIT

#pragma once

#include "parser_internal.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::markdown::detail {

bool is_ascii_space(char c);
bool is_ascii_punct(char c);
bool is_escape_punct(char c);
std::pair<std::size_t, std::size_t> offset_position(std::string_view text, std::size_t offset,
                                                    std::size_t start_line,
                                                    std::size_t start_column);
void inline_diag(ParseState& state, std::string_view text, std::size_t offset,
                 std::size_t start_line, std::size_t start_column, DiagnosticCode code,
                 std::string message);
std::string flatten_plain(const std::vector<Inline>& nodes);
std::size_t find_code_span_end(std::string_view text, std::size_t start, std::size_t run);
std::string code_span_text(std::string_view raw);
bool parse_link_or_image(ParseState& state, std::string_view text, std::size_t start, bool image,
                         std::size_t start_line, std::size_t start_column, std::size_t& end,
                         Inline& out);

} // namespace tessera::ui::markdown::detail
