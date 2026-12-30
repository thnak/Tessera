// SPDX-License-Identifier: MIT

#include "scene_session_scroll.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <algorithm>

namespace tessera::compiler::codegen::cli {
namespace {

void collect(const ui::Node& node, std::vector<KeptScroll>& out) {
    if (node.scroll_x() != 0.0F || node.scroll_y() != 0.0F) {
        out.push_back({node.automation_id(), node.scroll_x(), node.scroll_y()});
    }
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

void restore(ui::Node& node, const std::vector<KeptScroll>& kept) {
    if (node.scrollable_x() || node.scrollable_y()) {
        const auto found =
            std::ranges::find(kept, node.automation_id(), &KeptScroll::automation_id);
        if (found != kept.end()) {
            (void)ui::scroll_to(node, found->x, found->y);
        }
    }
    for (const auto& child : node.children()) {
        restore(*child, kept);
    }
}

// The far edges of the rows under `node`, relative to the list. A row may sit inside the boxless
// wrapper of a condition or a component, whose rows are then what counts.
void cover_rows(const ui::Node& node, float x, float y, float& right, float& bottom) {
    for (const auto& child : node.children()) {
        const auto& box = child->bounds();
        if (box.width == 0.0F && box.height == 0.0F) {
            cover_rows(*child, x + box.x, y + box.y, right, bottom);
            continue;
        }
        right = std::max(right, x + box.x + box.width);
        bottom = std::max(bottom, y + box.y + box.height);
    }
}

} // namespace

std::vector<KeptScroll> scroll_offsets(const ui::Node& root) {
    std::vector<KeptScroll> out;
    collect(root, out);
    return out;
}

void size_whole_lists(ui::Node& root) {
    if (root.element_kind() == ui::ElementKind::VirtualList && root.scrollable_y()) {
        float right = 0.0F;
        float bottom = 0.0F;
        cover_rows(root, 0.0F, 0.0F, right, bottom);
        root.set_content_size(right, bottom);
    }
    for (const auto& child : root.children()) {
        size_whole_lists(*child);
    }
}

void restore_scroll_offsets(ui::Node& root, const std::vector<KeptScroll>& kept) {
    if (!kept.empty()) {
        restore(root, kept);
    }
}

} // namespace tessera::compiler::codegen::cli
