// SPDX-License-Identifier: MIT

#include "markdown_internal.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::markdown::detail {
void render_block(RenderContext& context, ui::Node& parent, const Block& block, int depth);

namespace {

// One process-wide id range for Markdown-built nodes, below the capsule (1 << 61) and overlay
// (1 << 62) ranges. The UI thread is the only builder, like generated components.
ui::NodeId g_next_node_id = ui::NodeId{1} << 60;

constexpr std::string_view kHeadingClasses[] = {"thd thd-1", "thd thd-2", "thd thd-3",
                                                "thd thd-4", "thd thd-5", "thd thd-6"};
constexpr std::string_view kHeadingLevels[] = {"1", "2", "3", "4", "5", "6"};

ui::Node& add_node(ui::Node& parent, std::string_view kind, std::string_view classes) {
    auto node = std::make_unique<ui::Node>(next_markdown_node_id());
    node->set_element_kind(kind);
    if (!classes.empty()) {
        node->set_class_name(classes);
    }
    return parent.add_child(std::move(node));
}

ui::Node& add_text(ui::Node& parent, std::string text, std::string_view classes) {
    ui::Node& node = add_node(parent, "Text", classes);
    ui::PaintData paint;
    paint.kind = ui::PaintKind::Text;
    paint.wrap = ui::PaintWrap::NoWrap;
    paint.text = std::move(text);
    node.set_paint_data(std::move(paint));
    return node;
}

void set_hidden(ui::Node& node) {
    node.set_role("presentation");
    node.set_aria("aria-hidden", "true");
}

void render_code_block(RenderContext& context, ui::Node& parent, const Block& block) {
    (void)context;
    ui::Node& root = add_node(parent, "View", "tcbk");
    root.set_role("region");
    const std::string_view label =
        block.language.empty() ? std::string_view("Code") : std::string_view(block.language);
    root.set_aria("aria-label", label);
    ui::Node& header = add_node(root, "View", "tcbk-header");
    (void)add_text(header, block.language, "tcbk-language");
    ui::Node& body = add_node(root, "View", "tcbk-body tcbk-nonums");
    body.set_role("group");
    body.set_aria("aria-label", label);
    if (block.text.empty()) {
        return;
    }
    std::size_t begin = 0;
    while (begin <= block.text.size()) {
        const std::size_t end = block.text.find('\n', begin);
        const std::size_t stop = end == std::string::npos ? block.text.size() : end;
        std::string line = block.text.substr(begin, stop - begin);
        if (line.empty()) {
            line = " ";
        }
        ui::Node& row = add_node(body, "View", "tcbk-row tcbk-plain");
        (void)add_text(row, std::move(line), "tcbk-line");
        if (end == std::string::npos) {
            break;
        }
        begin = end + 1;
    }
}

void render_blockquote(RenderContext& context, ui::Node& parent, const Block& block, int depth) {
    ui::Node& root = add_node(parent, "View", "tbq");
    root.set_role("group");
    root.set_aria("aria-label", "Quotation");
    ui::Node& rule = add_node(root, "View", "tbq-rule");
    set_hidden(rule);
    ui::Node& body = add_node(root, "View", "tbq-body");
    ui::Node& quote = add_node(body, "View", "tbq-quote");
    for (const Block& child : block.children) {
        render_block(context, quote, child, depth + 1);
    }
}

void render_list(RenderContext& context, ui::Node& parent, const Block& block, int depth) {
    const bool ordered = block.list_kind == ListKind::Ordered;
    ui::Node& root = add_node(
        parent, "View", ordered ? "tmd-list tmd-list-ordered" : "tmd-list tmd-list-unordered");
    root.set_role("list");
    for (std::size_t index = 0; index < block.items.size(); ++index) {
        ui::Node& item = add_node(root, "View", "tmd-list-item");
        item.set_role("listitem");
        std::string marker = ordered ? std::to_string(block.start + index) + "." : "\xE2\x80\xA2";
        ui::Node& marker_node = add_text(item, std::move(marker), "tmd-marker");
        marker_node.set_aria("aria-hidden", "true");
        ui::Node& body = add_node(item, "View", "tmd-list-body");
        for (const Block& child : block.items[index]) {
            render_block(context, body, child, depth + 1);
        }
    }
}

std::string_view cell_align_class(TableAlign align, bool header) {
    switch (align) {
    case TableAlign::Start:
        return header ? std::string_view("ttbl-cell ttbl-hcell ttbl-cell-start")
                      : std::string_view("ttbl-cell ttbl-cell-start");
    case TableAlign::Center:
        return header ? std::string_view("ttbl-cell ttbl-hcell ttbl-cell-center")
                      : std::string_view("ttbl-cell ttbl-cell-center");
    case TableAlign::End:
        return header ? std::string_view("ttbl-cell ttbl-hcell ttbl-cell-end")
                      : std::string_view("ttbl-cell ttbl-cell-end");
    }
    return "ttbl-cell ttbl-cell-start";
}

void render_table(RenderContext& context, ui::Node& parent, const Block& block) {
    ui::Node& root = add_node(parent, "View", "ttbl");
    root.set_role("table");
    for (std::size_t row_index = 0; row_index < block.rows.size(); ++row_index) {
        const bool header = row_index == 0;
        const TableRow& row = block.rows[row_index];
        ui::Node& row_node =
            add_node(root, "View",
                     header ? "ttbl-row ttbl-row-head ttbl-row-plain ttbl-row-off"
                            : "ttbl-row ttbl-row-body ttbl-row-plain ttbl-row-off");
        row_node.set_role("row");
        for (std::size_t cell = 0; cell < row.cells.size(); ++cell) {
            const TableAlign align =
                cell < block.align.size() ? block.align[cell] : TableAlign::Start;
            ui::Node& cell_node = add_node(row_node, "View", cell_align_class(align, header));
            cell_node.set_role(header ? "columnheader" : "cell");
            render_inlines_into(context, cell_node, row.cells[cell].inlines, {}, false);
        }
    }
}

void render_headings(RenderContext& context, ui::Node& parent, const Block& block) {
    const int level = std::clamp(block.level, 1, 6);
    ui::Node& heading = add_node(parent, "View", kHeadingClasses[level - 1]);
    heading.set_role("heading");
    heading.set_aria("aria-level", kHeadingLevels[level - 1]);
    render_inlines_into(context, heading, block.inlines, {}, false);
}

} // namespace

ui::NodeId next_markdown_node_id() noexcept {
    return g_next_node_id++;
}

void render_block(RenderContext& context, ui::Node& parent, const Block& block, int depth) {
    if (depth > static_cast<int>(kMaxMarkdownBlockNesting)) {
        return;
    }
    switch (block.kind) {
    case BlockKind::Paragraph:
        render_inlines_into(context, parent, block.inlines, "tmd-p", true);
        break;
    case BlockKind::Heading:
        render_headings(context, parent, block);
        break;
    case BlockKind::CodeBlock:
        render_code_block(context, parent, block);
        break;
    case BlockKind::BlockQuote:
        render_blockquote(context, parent, block, depth);
        break;
    case BlockKind::List:
        render_list(context, parent, block, depth);
        break;
    case BlockKind::ThematicBreak: {
        ui::Node& rule = add_node(parent, "View", "tdiv tdiv-horizontal");
        set_hidden(rule);
        break;
    }
    case BlockKind::Table:
        render_table(context, parent, block);
        break;
    }
}

void render_document(RenderContext& context) {
    if (context.host == nullptr || context.document == nullptr) {
        return;
    }
    for (const Block& block : context.document->blocks) {
        render_block(context, *context.host, block, 0);
    }
}

} // namespace tessera::ui::markdown::detail
