// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <string>
#include <vector>

// The parsed form of a Markdown document (docs/specs/components/Markdown.md). The runtime parser
// builds this tree once per source change; a MarkdownBinding renders it into scene nodes and reuses
// both the document and the nodes while the source is unchanged.
namespace tessera::ui::markdown {

enum class InlineKind : std::uint8_t {
    Text,
    SoftBreak,
    HardBreak,
    Emphasis,
    Strong,
    Code,
    Link,
    Image,
};

struct Inline {
    InlineKind kind = InlineKind::Text;
    std::string text;             // Text/Code payload, or the plain alt text of an Image
    std::string url;              // Link/Image destination (empty for the other kinds)
    std::string title;            // optional Link/Image title
    std::vector<Inline> children; // Emphasis/Strong/Link content
};

enum class BlockKind : std::uint8_t {
    Paragraph,
    Heading,
    CodeBlock,
    BlockQuote,
    List,
    ThematicBreak,
    Table,
};

enum class ListKind : std::uint8_t { Unordered, Ordered };
enum class TableAlign : std::uint8_t { Start, Center, End };

struct TableCell {
    std::vector<Inline> inlines;
};

struct TableRow {
    std::vector<TableCell> cells;
};

struct Block {
    BlockKind kind = BlockKind::Paragraph;
    int level = 0;               // Heading level 1..6
    std::string text;            // CodeBlock body
    std::string language;        // CodeBlock info-string first word
    std::vector<Inline> inlines; // Paragraph/Heading
    std::vector<Block> children; // BlockQuote
    ListKind list_kind = ListKind::Unordered;
    std::uint64_t start = 1; // Ordered list first number
    // List items: each entry is that item's nested block list.
    std::vector<std::vector<Block>> items;
    std::vector<TableAlign> align;
    std::vector<TableRow> rows; // rows[0] is the header row when present
};

struct Document {
    std::vector<Block> blocks;

    [[nodiscard]] bool empty() const noexcept {
        return blocks.empty();
    }
};

} // namespace tessera::ui::markdown
