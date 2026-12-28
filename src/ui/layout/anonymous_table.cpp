// SPDX-License-Identifier: MIT
//
// The anonymous table wrapper pass; see anonymous_table.hpp.

#include "anonymous_table.hpp"
#include "layout_style.hpp"
#include "tessera/foundation/value/keyword.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/typed_print.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::layout::detail {
namespace {

// `table-*` parts that need a table around them. `table` itself and `inline-table` do not.
bool display_is_table_part(style::Keyword display) {
    using style::Keyword;
    switch (display) {
    case Keyword::TableCaption:
    case Keyword::TableCell:
    case Keyword::TableColumn:
    case Keyword::TableColumnGroup:
    case Keyword::TableFooterGroup:
    case Keyword::TableHeaderGroup:
    case Keyword::TableRow:
    case Keyword::TableRowGroup:
        return true;
    default:
        return false;
    }
}

bool is_table_part(const LayoutInput& input) {
    return display_is_table_part(input.style.keyword(style::PropertyId::Display));
}

// Only a block container wraps. A flex or grid container blockifies its items instead, and a table
// part under another table part is handled by the table engine itself.
// One `display` lookup, not one per keyword: this runs for every container of the tree on every
// layout (see has_stray_child).
bool display_wraps_table_parts(style::Keyword display) {
    using style::Keyword;
    return display == Keyword::Block || display == Keyword::FlowRoot ||
           display == Keyword::InlineBlock || display == Keyword::ListItem;
}

bool wraps_table_parts(const LayoutInput& parent) {
    return display_wraps_table_parts(parent.style.keyword(style::PropertyId::Display));
}

// `has_stray_table_part` walks the whole tree on every layout, so the test order matters: a leaf
// (most nodes of a real scene: text, icons) has nothing to wrap and costs no style lookup, and a
// container pays one lookup before its children are looked at. Measured on the 12k-node scene this
// walk was 55% of a one-text-change frame (docs/design/performance-findings.md).
bool has_stray_child(const LayoutInput& parent) {
    return !parent.children.empty() && wraps_table_parts(parent) &&
           std::any_of(parent.children.begin(), parent.children.end(), is_table_part);
}

LayoutInput anonymous_table(std::uint64_t id) {
    LayoutInput table;
    table.id = id;
    // Typed writes: `ComputedStyle::set` parses text and lives in the cascade side, which layout
    // does not link.
    table.style.set_typed(style::PropertyId::Display, style::inline_keyword_value("table"));
    table.style.set_typed(style::PropertyId::AlignSelf,
                          style::inline_keyword_value(kInlineAlignSelf));
    return table;
}

} // namespace

std::uint64_t anonymous_table_id(std::uint64_t first_child_id) {
    // SplitMix64 finalizer over the id and a salt: a bijection, so two wrappers never share an id.
    std::uint64_t value = first_child_id + 0x9e3779b97f4a7c15ull;
    value = (value ^ (value >> 30)) * 0xbf58476d1ce4e5b9ull;
    value = (value ^ (value >> 27)) * 0x94d049bb133111ebull;
    return value ^ (value >> 31);
}

TableRole table_role(const LayoutInput& input) {
    const style::Keyword display = input.style.keyword(style::PropertyId::Display);
    return TableRole{display_wraps_table_parts(display), display_is_table_part(display)};
}

bool has_stray_table_part(const LayoutInput& root) {
    // A signed tree carries the answer: the builder folded it in bottom-up (layout_signature.cpp),
    // so a steady frame skips a walk that was a seventh of a one-text-change frame at 12k nodes.
    if (root.subtree_signature != 0) {
        return (root.subtree_signature & kSignatureStrayBit) != 0;
    }
    return has_stray_child(root) ||
           std::any_of(root.children.begin(), root.children.end(), has_stray_table_part);
}

LayoutInput wrap_stray_table_parts(const LayoutInput& root, std::vector<std::uint64_t>& anonymous) {
    LayoutInput copy;
    copy.id = root.id;
    copy.style = root.style;
    copy.set_text(root.text());
    copy.set_text_wrap(root.text_wrap());
    copy.set_text_indent_q(root.text_indent_q());
    copy.set_col_span(root.col_span());
    copy.set_row_span(root.row_span());
    copy.set_text_runs(root.text_runs());
    copy.set_text_feature_runs(root.text_feature_runs());
    if (root.has_text_features()) {
        copy.set_text_features(root.text_features());
    }
    const bool wraps = wraps_table_parts(root);
    copy.children.reserve(root.children.size());
    bool open = false; // the last child of `copy` is a wrapper that the next part joins
    for (const LayoutInput& child : root.children) {
        if (wraps && is_table_part(child)) {
            if (!open) {
                const std::uint64_t id = anonymous_table_id(child.id);
                anonymous.push_back(id);
                copy.children.push_back(anonymous_table(id));
                open = true;
            }
            copy.children.back().children.push_back(wrap_stray_table_parts(child, anonymous));
        } else {
            copy.children.push_back(wrap_stray_table_parts(child, anonymous));
            open = false;
        }
    }
    return copy;
}

void drop_anonymous_boxes(LayoutResult& result, std::vector<std::uint64_t> anonymous) {
    std::sort(anonymous.begin(), anonymous.end());
    std::erase_if(result.boxes, [&anonymous](const LayoutBox& box) {
        return std::binary_search(anonymous.begin(), anonymous.end(), box.id);
    });
}

} // namespace tessera::ui::layout::detail
