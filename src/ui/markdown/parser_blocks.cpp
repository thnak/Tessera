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

bool add_block(ParseState& state, std::vector<Block>& blocks, Block block) {
    if (!state.take_block()) {
        return false;
    }
    blocks.push_back(std::move(block));
    return true;
}

Block lower_paragraph(ParseState& state, const std::vector<Line>& lines, std::size_t begin,
                      std::size_t end, std::optional<int> setext) {
    std::string joined = join_lines(lines, begin, end);
    const std::size_t line_number = begin < lines.size() ? lines[begin].number : 1;
    Block block;
    if (setext) {
        block.kind = BlockKind::Heading;
        block.level = *setext;
        block.inlines = parse_inlines(state, joined, line_number, 1, true);
    } else {
        block.kind = BlockKind::Paragraph;
        block.inlines = parse_inlines(state, joined, line_number, 1, true);
    }
    return block;
}

Block lower_quote(ParseState& state, const std::vector<Line>& lines, std::size_t& i,
                  std::size_t end, int depth) {
    std::vector<Line> stripped;
    while (i < end) {
        const std::optional<std::string_view> rest = strip_blockquote(lines[i].text);
        if (!rest) {
            break;
        }
        stripped.push_back(Line{*rest, lines[i].number});
        ++i;
    }
    Block block;
    block.kind = BlockKind::BlockQuote;
    block.children = parse_blocks(state, stripped, depth + 1);
    return block;
}

void lower_list(ParseState& state, const std::vector<Line>& lines, std::size_t& i, std::size_t end,
                int depth, Block& block) {
    auto first = parse_list_marker(lines[i].text);
    if (!first) {
        return;
    }
    block.kind = BlockKind::List;
    block.list_kind = first->ordered ? ListKind::Ordered : ListKind::Unordered;
    block.start = first->ordered ? first->start : 1;
    while (i < end && !state.abort) {
        auto marker = parse_list_marker(lines[i].text);
        if (!marker || !same_list_kind(*first, *marker)) {
            break;
        }
        const std::size_t content_indent = marker->content_indent;
        std::vector<Line> item_lines;
        if (marker->content_start < lines[i].text.size()) {
            item_lines.push_back(
                Line{lines[i].text.substr(marker->content_start), lines[i].number});
        }
        std::size_t j = i + 1;
        while (j < end) {
            if (state.abort) {
                break;
            }
            if (is_blank(lines[j].text)) {
                std::size_t next = j + 1;
                while (next < end && is_blank(lines[next].text)) {
                    ++next;
                }
                if (next >= end) {
                    j = next;
                    break;
                }
                if (leading_spaces(lines[next].text) >= content_indent) {
                    for (std::size_t k = j; k < next; ++k) {
                        item_lines.push_back(Line{std::string_view{}, lines[k].number});
                    }
                    j = next;
                    continue;
                }
                j = next;
                break;
            }
            const auto next_marker = parse_list_marker(lines[j].text);
            if (next_marker && same_list_kind(*first, *next_marker)) {
                break;
            }
            const std::size_t indent = leading_spaces(lines[j].text);
            if (indent >= content_indent) {
                item_lines.push_back(Line{lines[j].text.substr(content_indent), lines[j].number});
                ++j;
                continue;
            }
            if (indent > first->base_indent) {
                item_lines.push_back(Line{lines[j].text.substr(indent), lines[j].number});
                ++j;
                continue;
            }
            break;
        }
        std::vector<Block> item_blocks;
        if (!item_lines.empty()) {
            item_blocks = parse_blocks(state, item_lines, depth + 1);
        }
        if (state.abort) {
            break;
        }
        block.items.push_back(std::move(item_blocks));
        i = j;
        std::size_t next = i;
        while (next < end && is_blank(lines[next].text)) {
            ++next;
        }
        if (next < end) {
            const auto following = parse_list_marker(lines[next].text);
            if (following && same_list_kind(*first, *following)) {
                i = next;
                continue;
            }
        }
        i = next;
        break;
    }
}

Block lower_code_block(ParseState& state, const std::vector<Line>& lines, std::size_t& i,
                       std::size_t end, const Fence& fence) {
    const std::size_t open_line = lines[i].number;
    std::vector<Line> body;
    std::size_t j = i + 1;
    bool closed = false;
    while (j < end) {
        if (is_fence_close(lines[j].text, fence.mark, fence.length)) {
            closed = true;
            ++j;
            break;
        }
        std::string_view text = lines[j].text;
        std::size_t strip = 0;
        while (strip < fence.indent && strip < text.size() && text[strip] == ' ') {
            ++strip;
        }
        body.push_back(Line{text.substr(strip), lines[j].number});
        ++j;
    }
    if (!closed) {
        state.diag(DiagnosticCode::UnclosedFence, open_line, fence.indent + 1,
                   "a fenced code block is not closed before the end of the document");
    }
    Block block;
    block.kind = BlockKind::CodeBlock;
    block.language = fence.language;
    block.text = join_lines(body, 0, body.size());
    i = j;
    return block;
}

} // namespace

bool starts_block_here(std::string_view line) {
    return parse_atx(line).has_value() || parse_fence_open(line).has_value() ||
           is_thematic_break(line) || strip_blockquote(line).has_value() ||
           parse_list_marker(line).has_value();
}

std::vector<Block> parse_blocks(ParseState& state, const std::vector<Line>& lines, int depth) {
    std::vector<Block> blocks;
    if (depth >= static_cast<int>(kMaxMarkdownBlockNesting)) {
        if (!lines.empty()) {
            state.nesting_limit(lines.front().number, 1);
        }
        return blocks;
    }
    std::size_t i = 0;
    const std::size_t end = lines.size();
    while (i < end && !state.abort) {
        if (is_blank(lines[i].text)) {
            ++i;
            continue;
        }
        const std::size_t line_start = i;
        if (const auto atx = parse_atx(lines[i].text)) {
            Block block;
            block.kind = BlockKind::Heading;
            block.level = atx->level;
            block.inlines = parse_inlines(state, atx->content, lines[i].number, 1, true);
            ++i;
            if (!add_block(state, blocks, std::move(block))) {
                break;
            }
            continue;
        }
        if (const auto fence = parse_fence_open(lines[i].text)) {
            Block block = lower_code_block(state, lines, i, end, *fence);
            if (!add_block(state, blocks, std::move(block))) {
                break;
            }
            continue;
        }
        if (is_thematic_break(lines[i].text)) {
            Block block;
            block.kind = BlockKind::ThematicBreak;
            ++i;
            if (!add_block(state, blocks, std::move(block))) {
                break;
            }
            continue;
        }
        if (strip_blockquote(lines[i].text)) {
            Block block = lower_quote(state, lines, i, end, depth);
            if (state.abort) {
                break;
            }
            if (!add_block(state, blocks, std::move(block))) {
                break;
            }
            continue;
        }
        if (parse_list_marker(lines[i].text)) {
            Block block;
            lower_list(state, lines, i, end, depth, block);
            if (state.abort) {
                break;
            }
            if (!block.items.empty() && !add_block(state, blocks, std::move(block))) {
                break;
            }
            if (i == line_start) {
                ++i; // no progress guard for a malformed list shape
            }
            continue;
        }
        if (auto table = try_table(state, lines, i, end, i)) {
            if (!add_block(state, blocks, std::move(*table))) {
                break;
            }
            continue;
        }
        // Paragraph (and setext heading): consume until blank, block start or a setext underline.
        const std::size_t para_start = i;
        std::optional<int> setext;
        while (i < end) {
            if (is_blank(lines[i].text)) {
                break;
            }
            if (i > para_start) {
                if (const std::optional<int> level = setext_level(lines[i].text)) {
                    setext = *level;
                    ++i;
                    break;
                }
                if (starts_block_here(lines[i].text)) {
                    break;
                }
            }
            ++i;
        }
        if (i == para_start) {
            ++i;
            continue;
        }
        Block block = lower_paragraph(state, lines, para_start, setext ? i - 1 : i, setext);
        if (!add_block(state, blocks, std::move(block))) {
            break;
        }
    }
    return blocks;
}

} // namespace tessera::ui::markdown::detail

namespace tessera::ui::markdown {

std::string_view to_string(DiagnosticCode code) noexcept {
    switch (code) {
    case DiagnosticCode::InputTooLarge:
        return "input_too_large";
    case DiagnosticCode::BlockLimit:
        return "block_limit";
    case DiagnosticCode::NestingLimit:
        return "nesting_limit";
    case DiagnosticCode::InlineLimit:
        return "inline_limit";
    case DiagnosticCode::InlineNestingLimit:
        return "inline_nesting_limit";
    case DiagnosticCode::UnclosedFence:
        return "unclosed_fence";
    case DiagnosticCode::MalformedLink:
        return "malformed_link";
    case DiagnosticCode::MalformedImage:
        return "malformed_image";
    case DiagnosticCode::MalformedTable:
        return "malformed_table";
    case DiagnosticCode::TableLimit:
        return "table_limit";
    }
    return "unknown";
}

ParseResult parse_markdown(std::string_view source) {
    ParseResult result;
    detail::ParseState state;
    std::string_view input = source;
    if (source.size() > kMaxMarkdownSourceBytes) {
        std::size_t limit = kMaxMarkdownSourceBytes;
        const auto byte_at = [&](std::size_t index) {
            return static_cast<unsigned char>(source[index]);
        };
        if (limit < source.size() && (byte_at(limit) & 0xC0U) == 0x80U) {
            while (limit > 0 && (byte_at(limit) & 0xC0U) == 0x80U) {
                --limit;
            }
        }
        state.truncated = true;
        state.diag(DiagnosticCode::InputTooLarge, 1, 1,
                   "the Markdown source exceeds " + std::to_string(kMaxMarkdownSourceBytes) +
                       " bytes; the remainder is ignored");
        input = source.substr(0, limit);
    }
    const std::vector<detail::Line> lines = detail::split_lines(input);
    result.document.blocks = detail::parse_blocks(state, lines, 0);
    result.diagnostics = std::move(state.diagnostics);
    result.truncated = state.truncated;
    return result;
}

} // namespace tessera::ui::markdown
