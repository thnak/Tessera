// SPDX-License-Identifier: MIT
//
// Runtime Markdown parser (docs/specs/components/Markdown.md section 4): deterministic block and
// inline structure, the conservative CommonMark subset, bounded inputs and diagnostics.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/markdown/parser.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace md = tessera::ui::markdown;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

bool has_code(const md::ParseResult& result, md::DiagnosticCode code) {
    for (const md::Diagnostic& diag : result.diagnostics) {
        if (diag.code == code) {
            return true;
        }
    }
    return false;
}

std::string plain_text(const std::vector<md::Inline>& inlines) {
    std::string out;
    for (const md::Inline& inline_node : inlines) {
        if (inline_node.kind == md::InlineKind::Text || inline_node.kind == md::InlineKind::Code) {
            out += inline_node.text;
        } else if (inline_node.kind == md::InlineKind::SoftBreak) {
            out += ' ';
        } else if (inline_node.kind == md::InlineKind::HardBreak) {
            out += '\n';
        } else {
            out += plain_text(inline_node.children);
        }
    }
    return out;
}

void test_headings_and_paragraphs() {
    const md::ParseResult result = md::parse_markdown(
        "# One\n\n### Three ###\n\nParagraph with **bold** and *em* and `code`.\n\n"
        "Setext\n===\n");
    check(result.diagnostics.empty(), "ordinary headings/paragraphs report no diagnostics");
    check(result.document.blocks.size() == 4, "four blocks");
    if (result.document.blocks.size() != 4) {
        return;
    }
    check(result.document.blocks[0].kind == md::BlockKind::Heading &&
              result.document.blocks[0].level == 1,
          "H1");
    check(plain_text(result.document.blocks[0].inlines) == "One", "H1 text");
    check(result.document.blocks[1].level == 3 &&
              plain_text(result.document.blocks[1].inlines) == "Three",
          "closing hashes are stripped");
    const auto& inlines = result.document.blocks[2].inlines;
    check(plain_text(inlines) == "Paragraph with bold and em and code.", "inline plain text");
    bool strong = false;
    bool em = false;
    bool code = false;
    for (const md::Inline& node : inlines) {
        strong = strong || node.kind == md::InlineKind::Strong;
        em = em || node.kind == md::InlineKind::Emphasis;
        code = code || (node.kind == md::InlineKind::Code && node.text == "code");
    }
    check(strong && em && code, "strong, emphasis and code nodes");
    check(result.document.blocks[3].kind == md::BlockKind::Heading &&
              result.document.blocks[3].level == 1,
          "setext heading");
}

void test_code_fence_and_quote_and_rule() {
    const md::ParseResult result = md::parse_markdown(
        "```cpp\nint x = 1;\n\nreturn x;\n```\n\n> quoted **text**\n> second line\n\n---\n");
    check(result.diagnostics.empty(), "fence/quote/rule report no diagnostics");
    check(result.document.blocks.size() == 3, "fence, quote, rule");
    if (result.document.blocks.size() != 3) {
        return;
    }
    const md::Block& code = result.document.blocks[0];
    check(code.kind == md::BlockKind::CodeBlock && code.language == "cpp",
          "fenced block keeps its language");
    check(code.text == "int x = 1;\n\nreturn x;", "code body preserves blank lines");
    const md::Block& quote = result.document.blocks[1];
    check(quote.kind == md::BlockKind::BlockQuote && quote.children.size() == 1,
          "blockquote has one paragraph");
    if (!quote.children.empty()) {
        check(plain_text(quote.children[0].inlines) == "quoted text second line",
              "blockquote text");
    }
    check(result.document.blocks[2].kind == md::BlockKind::ThematicBreak, "thematic break");

    const md::ParseResult unclosed = md::parse_markdown("~~~\ncode\n");
    check(unclosed.document.blocks.size() == 1 && unclosed.document.blocks[0].text == "code",
          "unclosed fence still renders its body");
    check(has_code(unclosed, md::DiagnosticCode::UnclosedFence), "unclosed fence diagnostic");

    const md::ParseResult raw = md::parse_markdown("<script>alert(1)</script>\n");
    check(raw.document.blocks.size() == 1 &&
              plain_text(raw.document.blocks[0].inlines) == "<script>alert(1)</script>",
          "raw HTML stays literal text");
}

void test_lists() {
    const md::ParseResult result =
        md::parse_markdown("- one\n- two\n  - nested\n\n3. first\n4. second\n");
    check(result.diagnostics.empty(), "lists report no diagnostics");
    check(result.document.blocks.size() == 2, "unordered and ordered lists");
    if (result.document.blocks.size() != 2) {
        return;
    }
    const md::Block& unordered = result.document.blocks[0];
    check(unordered.kind == md::BlockKind::List && unordered.list_kind == md::ListKind::Unordered &&
              unordered.items.size() == 2,
          "unordered list items");
    if (unordered.items.size() == 2) {
        check(unordered.items[0].size() == 1 && plain_text(unordered.items[0][0].inlines) == "one",
              "first unordered item");
        check(unordered.items[1].size() == 2 && unordered.items[1][1].kind == md::BlockKind::List,
              "nested list inside second item");
    }
    const md::Block& ordered = result.document.blocks[1];
    check(ordered.list_kind == md::ListKind::Ordered && ordered.start == 3 &&
              ordered.items.size() == 2,
          "ordered list keeps its start number");
}

void test_links_images_and_escapes() {
    const md::ParseResult result = md::parse_markdown(
        "[site](https://example.test/a \"Title\") and ![alt text](assets/a.png)\n\n"
        "escaped \\*star\\* and hard  \nbreak and `a b`\n");
    check(result.diagnostics.empty(), "links/images/escapes report no diagnostics");
    check(result.document.blocks.size() == 2, "two paragraphs");
    if (result.document.blocks.size() != 2) {
        return;
    }
    const auto& inlines = result.document.blocks[0].inlines;
    bool link = false;
    bool image = false;
    for (const md::Inline& node : inlines) {
        if (node.kind == md::InlineKind::Link) {
            link = node.url == "https://example.test/a" && node.title == "Title" &&
                   plain_text(node.children) == "site";
        }
        if (node.kind == md::InlineKind::Image) {
            image = node.url == "assets/a.png" && node.text == "alt text";
        }
    }
    check(link, "link destination, title and label");
    check(image, "image destination and alt");
    check(plain_text(result.document.blocks[1].inlines) == "escaped *star* and hard\nbreak and a b",
          "escapes, hard break and inline code");
    bool hard = false;
    for (const md::Inline& node : result.document.blocks[1].inlines) {
        hard = hard || node.kind == md::InlineKind::HardBreak;
    }
    check(hard, "hard-break node");
}

void test_table() {
    const md::ParseResult result =
        md::parse_markdown("| Name | Count |\n| :--- | ---: |\n| alpha | 1 |\n| beta | 2 |\n");
    check(result.diagnostics.empty(), "a valid pipe table reports no diagnostics");
    check(result.document.blocks.size() == 1 &&
              result.document.blocks[0].kind == md::BlockKind::Table,
          "table block");
    if (result.document.blocks.size() == 1) {
        const md::Block& table = result.document.blocks[0];
        check(table.align.size() == 2 && table.align[0] == md::TableAlign::Start &&
                  table.align[1] == md::TableAlign::End,
              "column alignment");
        check(table.rows.size() == 3, "header plus two body rows");
        if (table.rows.size() == 3) {
            check(table.rows[0].cells.size() == 2 &&
                      plain_text(table.rows[0].cells[0].inlines) == "Name" &&
                      plain_text(table.rows[2].cells[1].inlines) == "2",
                  "cell text");
        }
    }
    const md::ParseResult malformed = md::parse_markdown("| a | b |\n| --- |\n");
    check(has_code(malformed, md::DiagnosticCode::MalformedTable), "mismatched table diagnostic");
}

void test_malformed_links_and_bounds() {
    const md::ParseResult malformed = md::parse_markdown("[bad](unclosed\n![bad](unclosed\n");
    check(has_code(malformed, md::DiagnosticCode::MalformedLink), "malformed link diagnostic");
    check(has_code(malformed, md::DiagnosticCode::MalformedImage), "malformed image diagnostic");
    check(!malformed.document.blocks.empty(), "malformed syntax degrades to text");

    std::string huge(md::kMaxMarkdownSourceBytes + 8, 'a');
    const md::ParseResult too_large = md::parse_markdown(huge);
    check(too_large.truncated && has_code(too_large, md::DiagnosticCode::InputTooLarge),
          "oversized input is truncated loudly");

    std::string many_blocks;
    for (std::size_t i = 0; i < md::kMaxMarkdownBlocks + 2; ++i) {
        many_blocks += "para\n\n";
    }
    const md::ParseResult limited = md::parse_markdown(many_blocks);
    check(limited.truncated && has_code(limited, md::DiagnosticCode::BlockLimit) &&
              limited.document.blocks.size() == md::kMaxMarkdownBlocks,
          "block limit stops at the cap");

    std::string nested;
    for (std::size_t i = 0; i < md::kMaxMarkdownBlockNesting + 2; ++i) {
        nested += "> ";
    }
    nested += "deep\n";
    const md::ParseResult deep = md::parse_markdown(nested);
    check(deep.truncated && has_code(deep, md::DiagnosticCode::NestingLimit),
          "block nesting is capped loudly");

    std::string many_stars;
    for (std::size_t i = 0; i < md::kMaxMarkdownInlines + 5; ++i) {
        many_stars += "*a* ";
    }
    const md::ParseResult inline_limited = md::parse_markdown(many_stars);
    check(inline_limited.truncated && has_code(inline_limited, md::DiagnosticCode::InlineLimit),
          "inline token limit is reported");
    std::string nested_images;
    for (std::size_t i = 0; i < md::kMaxMarkdownInlineNesting + 4; ++i) {
        nested_images += "![";
    }
    nested_images += "deep";
    for (std::size_t i = 0; i < md::kMaxMarkdownInlineNesting + 4; ++i) {
        nested_images += "](a.png)";
    }
    const md::ParseResult deep_inline = md::parse_markdown(nested_images);
    check(deep_inline.truncated && has_code(deep_inline, md::DiagnosticCode::InlineNestingLimit),
          "nested link/image labels are capped loudly");
}

void test_determinism() {
    const std::string source = "# Title\n\n- a\n- **b**\n\n> q `x`\n";
    const md::ParseResult first = md::parse_markdown(source);
    const md::ParseResult second = md::parse_markdown(source);
    check(plain_text(first.document.blocks[1].items[1][0].inlines) == "b",
          "deterministic list text");
    check(second.document.blocks.size() == first.document.blocks.size(),
          "deterministic block count");
}

} // namespace

int main() {
    test_headings_and_paragraphs();
    test_code_fence_and_quote_and_rule();
    test_lists();
    test_links_images_and_escapes();
    test_table();
    test_malformed_links_and_bounds();
    test_determinism();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    return 0;
}
