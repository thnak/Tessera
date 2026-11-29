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
// One `display` lookup, not one per keyword: this runs for every container of the tree on every
// layout (see has_stray_child).
bool wraps_table_parts(const LayoutInput& parent) {
    const std::string* display = parent.style.find("display");
    if (display == nullptr) {
        return false;
    }
    const std::string_view value = *display;
    return value == "block" || value == "flow-root" || value == "inline-block" ||
           value == "list-item";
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
    table.style.set("display", "table");
    table.style.set("align-self", std::string(kInlineAlignSelf));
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

bool has_stray_table_part(const LayoutInput& root) {
    return has_stray_child(root) ||
           std::any_of(root.children.begin(), root.children.end(), has_stray_table_part);
}

LayoutInput wrap_stray_table_parts(const LayoutInput& root, std::vector<std::uint64_t>& anonymous) {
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
