// SPDX-License-Identifier: MIT
//
// The anonymous table wrapper pass; see anonymous_table.hpp.

#include "anonymous_table.hpp"
#include "layout_style.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::layout::detail {
namespace {

bool display_is(const LayoutInput& input, std::string_view keyword) {
    const std::string* display = input.style.find("display");
    return display != nullptr && *display == keyword;
}

// `table-*` parts that need a table around them. `table` itself and `inline-table` do not.
bool is_table_part(const LayoutInput& input) {
    const std::string* display = input.style.find("display");
    if (display == nullptr || display->rfind("table-", 0) != 0) {
        return false;
    }
    return true;
}

// Only a block container wraps. A flex or grid container blockifies its items instead, and a table
// part under another table part is handled by the table engine itself.
bool wraps_table_parts(const LayoutInput& parent) {
    return display_is(parent, "block") || display_is(parent, "flow-root") ||
           display_is(parent, "inline-block") || display_is(parent, "list-item");
}

bool has_stray_child(const LayoutInput& parent) {
    return wraps_table_parts(parent) &&
           std::any_of(parent.children.begin(), parent.children.end(), is_table_part);
}

LayoutInput anonymous_table(std::uint64_t first_child_id) {
    LayoutInput table;
    table.id = kAnonymousTableBit | first_child_id;
    table.style.set("display", "table");
    table.style.set("align-self", std::string(kInlineAlignSelf));
    return table;
}

} // namespace

bool has_stray_table_part(const LayoutInput& root) {
    return has_stray_child(root) ||
           std::any_of(root.children.begin(), root.children.end(), has_stray_table_part);
}

LayoutInput wrap_stray_table_parts(const LayoutInput& root) {
    LayoutInput copy;
    copy.id = root.id;
    copy.style = root.style;
    copy.text = root.text;
    copy.text_wrap = root.text_wrap;
    copy.text_indent_q = root.text_indent_q;
    copy.col_span = root.col_span;
    copy.row_span = root.row_span;
    copy.text_runs = root.text_runs;
    const bool wraps = wraps_table_parts(root);
    copy.children.reserve(root.children.size());
    for (const LayoutInput& child : root.children) {
        if (wraps && is_table_part(child)) {
            // A part joins the open wrapper when the previous sibling was one too.
            const bool joins =
                !copy.children.empty() && (copy.children.back().id & kAnonymousTableBit) != 0;
            if (!joins) {
                copy.children.push_back(anonymous_table(child.id));
            }
            copy.children.back().children.push_back(wrap_stray_table_parts(child));
        } else {
            copy.children.push_back(wrap_stray_table_parts(child));
        }
    }
    return copy;
}

void drop_anonymous_boxes(LayoutResult& result) {
    std::erase_if(result.boxes,
                  [](const LayoutBox& box) { return (box.id & kAnonymousTableBit) != 0; });
}

} // namespace tessera::ui::layout::detail
