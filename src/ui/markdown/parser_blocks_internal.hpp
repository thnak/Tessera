// SPDX-License-Identifier: MIT

#pragma once

#include "parser_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::markdown::detail {

struct AtxHeading {
    int level = 0;
    std::string_view content;
};

struct Fence {
    char mark = '`';
    std::size_t length = 0;
    std::size_t indent = 0;
    std::string language;
};

struct ListMarker {
    bool ordered = false;
    std::uint64_t start = 1;
    char delimiter = '-'; // bullet char or ordered '.'/')'
    std::size_t base_indent = 0;
    std::size_t content_indent = 0;
    std::size_t content_start = 0;
};

std::size_t leading_spaces(std::string_view text);
bool is_blank(std::string_view text);
std::string_view trim(std::string_view text);
std::optional<AtxHeading> parse_atx(std::string_view line);
bool is_thematic_break(std::string_view line);
std::optional<int> setext_level(std::string_view line);
std::optional<Fence> parse_fence_open(std::string_view line);
bool is_fence_close(std::string_view line, char mark, std::size_t length);
std::optional<std::string_view> strip_blockquote(std::string_view line);
std::optional<ListMarker> parse_list_marker(std::string_view line);
bool same_list_kind(const ListMarker& a, const ListMarker& b);
std::string join_lines(const std::vector<Line>& lines, std::size_t begin, std::size_t end);
bool starts_block_here(std::string_view line);
std::optional<Block> try_table(ParseState& state, const std::vector<Line>& lines, std::size_t i,
                               std::size_t end, std::size_t& next_i);

} // namespace tessera::ui::markdown::detail
