// SPDX-License-Identifier: MIT

#include "tessera/ui/layout/apply_layout.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll_anchor.hpp"

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <vector>

namespace tessera::ui::layout {
namespace {

// A subtree with no boxes this pass keeps its previous bounds, so it must not keep previous
// text-fit facts either: paint would trust a measurement of a box the node no longer has. Clears
// the hint on `node` and every descendant and returns the size of the subtree, which is the missing
// count the caller reports.
std::size_t clear_text_fit_subtree(Node& node) {
    node.set_text_fits_box(false);
    std::size_t count = 1;
    for (const auto& child : node.live_children()) {
        count += clear_text_fit_subtree(*child);
    }
    return count;
}

// The result's boxes in one flat open-addressing table keyed by id, so a node resolves with one
// probe instead of a binary search over a sorted copy, and the matched ids need no `std::set`
// (issue #735, slice H).
//
// `LayoutResult::boxes` is in layout order, which a CSS `order` permutation, a grid item or a
// subtree relayout patch can make differ from the scene's tree order, and ids are only normally
// assigned in tree order (a list that grows later hands out larger ids to earlier positions). A
// sorted array therefore had to be sorted again every frame on such a scene - about 10 percent of
// the incremental frame at 12k nodes - while a table is built in one pass whatever the order.
class BoxIndex {
public:
    // `ordered`: the boxes are exactly the scene's tree order, one per node, so each lookup is the
    // next box and nothing is hashed. Otherwise the table is built once, whatever the order.
    BoxIndex(const std::vector<LayoutBox>& boxes, bool ordered)
        : boxes_(boxes),
          ordered_(ordered) {
        if (!ordered_) {
            build();
        }
    }

    [[nodiscard]] const LayoutBox* next_in_order(NodeId id) {
        if (ordered_) {
            ++matched_;
            return &boxes_[cursor_++];
        }
        return find(id);
    }

    // The box for `id`, or nullptr when the result has none. One id counts once however many boxes
    // carry it: `extra` is the box count minus the number of distinct ids a node claimed, exactly
    // what the matched-id set reported.
    [[nodiscard]] const LayoutBox* find(NodeId id) {
        Slot& slot = slot_for(id);
        if (slot.box == nullptr) {
            return nullptr;
        }
        if (!slot.counted) {
            slot.counted = true;
            ++matched_;
        }
        return slot.box;
    }

    // Distinct ids a node in the tree claimed.
    [[nodiscard]] std::size_t matched() const {
        return matched_;
    }

private:
    void build() {
        std::size_t capacity = 16;
        while (capacity < boxes_.size() * 2) {
            capacity <<= 1;
        }
        slots_.resize(capacity);
        mask_ = capacity - 1;
        for (const LayoutBox& box : boxes_) {
            Slot& slot = slot_for(box.id);
            slot.id = box.id;
            slot.box = &box; // a duplicate id keeps the last box, like the map this replaced
        }
    }

    struct Slot {
        NodeId id = 0;
        const LayoutBox* box = nullptr; // null marks an empty slot
        bool counted = false;
    };

    // The slot holding `id`, or the empty slot it would be inserted into. The table is at most half
    // full, so a probe sequence always ends.
    Slot& slot_for(NodeId id) {
        std::size_t index = static_cast<std::size_t>(id * 0x9E3779B97F4A7C15ULL >> 32) & mask_;
        while (slots_[index].box != nullptr && slots_[index].id != id) {
            index = (index + 1) & mask_;
        }
        return slots_[index];
    }

    const std::vector<LayoutBox>& boxes_;
    std::size_t cursor_ = 0;
    bool ordered_ = false;
    std::vector<Slot> slots_;
    std::size_t mask_ = 0;
    std::size_t matched_ = 0;
};

// Layout-produced scroll content size (scroll-and-gestures-v1 section 2): a scroll container's
// content is the extent of its children's boxes, in its own content space. Only the `Scroll`
// element gets it: a VirtualList/VirtualGrid owns its content size (its total extent, which its
// rows do not fill), and a node whose caller declared a size (the harness fixtures) keeps it.
void produce_scroll_content(Node& node) {
    if (!node.scrollable_x() && !node.scrollable_y()) {
        return;
    }
    if (node.element_kind() != ElementKind::Scroll) {
        return;
    }
    float width = 0.0f;
    float height = 0.0f;
    for (const auto& child : node.live_children()) {
        const rhi::Rect& box = child->bounds();
        width = std::max(width, box.x + box.width);
        height = std::max(height, box.y + box.height);
    }
    node.set_content_size(width, height);
}

// The used content-box size (issue #1313): the border box, inset by the padding and border layout
// applied. Transitions to/from intrinsic sizing keywords resolve against it; a negative result from
// rounding clamps to 0. Both apply paths write it, so an incremental box update does not leave a
// stale measurement behind.
void write_used_content_size(Node& node, const LayoutBox& box) {
    node.set_used_content_size(
        std::max(0.0f, box.bounds.width - box.content_insets.left - box.content_insets.right),
        std::max(0.0f, box.bounds.height - box.content_insets.top - box.content_insets.bottom));
}

void apply_node(Node& node, BoxIndex& boxes, float parent_x, float parent_y,
                LayoutApplyResult& result, std::vector<const Node*>* resized,
                bool ancestor_resized) {
    const LayoutBox* box = boxes.next_in_order(node.id());
    if (box == nullptr) {
        result.missing += clear_text_fit_subtree(node);
        return;
    }

    bool size_changed = false;
    if (resized != nullptr) {
        const rhi::Rect& old_bounds = node.bounds();
        size_changed =
            old_bounds.width != box->bounds.width || old_bounds.height != box->bounds.height;
        if (size_changed && !ancestor_resized) {
            resized->push_back(&node);
        }
    }
    node.set_bounds(rhi::Rect{box->bounds.x - parent_x, box->bounds.y - parent_y, box->bounds.width,
                              box->bounds.height});
    write_used_content_size(node, *box);
    // The text-fit fact is rewritten on every pass, `Unknown` included, so a node whose box no
    // longer proves a fit stops being cullable in the same frame (issue #490).
    node.set_text_fits_box(box->text_fit == TextFit::Fits);
    ++result.applied;

    // `overflow-anchor` (issue #1861): read the anchor from the children's *old* boxes before this
    // pass writes their new ones, then restore its visual position after the content size is set.
    const ScrollAnchor anchor = probe_scroll_anchor(node);
    for (const auto& child : node.live_children()) {
        apply_node(*child, boxes, box->bounds.x, box->bounds.y, result, resized,
                   ancestor_resized || size_changed);
    }
    produce_scroll_content(node);
    apply_scroll_anchor(node, anchor);
}

} // namespace

namespace {

// True when the scene's tree order is exactly the box order, every box claimed once. A node id is
// unique in the tree, so no box can then be a duplicate or a leftover and the cursor walk below
// resolves each node without hashing.
bool boxes_follow_tree(const Node& node, const std::vector<LayoutBox>& boxes, std::size_t& cursor) {
    if (cursor >= boxes.size() || boxes[cursor].id != node.id()) {
        return false;
    }
    ++cursor;
    for (const auto& child : node.live_children()) {
        if (!boxes_follow_tree(*child, boxes, cursor)) {
            return false;
        }
    }
    return true;
}

LayoutApplyResult apply_impl(const LayoutResult& result, Node& root,
                             std::vector<const Node*>* resized) {
    std::size_t cursor = 0;
    const bool ordered =
        boxes_follow_tree(root, result.boxes, cursor) && cursor == result.boxes.size();
    BoxIndex boxes(result.boxes, ordered);
    LayoutApplyResult applied;
    apply_node(root, boxes, 0.0f, 0.0f, applied, resized, false);
    if (result.boxes.size() > boxes.matched()) {
        applied.extra = result.boxes.size() - boxes.matched();
    }
    return applied;
}

} // namespace

namespace {

// The incremental apply: walks only the scene paths that lead to a changed box.
struct ChangeWalk {
    const LayoutResult& result;
    std::vector<const Node*>& resized;
    LayoutApplyResult applied;
    std::size_t next = 0; // the next unconsumed entry of result.changed
    bool ok = true;
};

void apply_changes_node(Node& node, ChangeWalk& walk, std::size_t index, float parent_x,
                        float parent_y, bool ancestor_resized) {
    const std::vector<LayoutBox>& boxes = walk.result.boxes;
    const std::vector<std::uint32_t>& changed = walk.result.changed;
    if (index >= boxes.size() || boxes[index].id != node.id()) {
        walk.ok = false; // the scene is not the tree these boxes were built for
        return;
    }
    const LayoutBox& box = boxes[index];
    bool size_changed = false;
    if (walk.next < changed.size() && changed[walk.next] == index) {
        ++walk.next;
        const rhi::Rect& old_bounds = node.bounds();
        size_changed =
            old_bounds.width != box.bounds.width || old_bounds.height != box.bounds.height;
        if (size_changed && !ancestor_resized) {
            walk.resized.push_back(&node);
        }
        node.set_bounds(rhi::Rect{box.bounds.x - parent_x, box.bounds.y - parent_y,
                                  box.bounds.width, box.bounds.height});
        write_used_content_size(node, box);
        node.set_text_fits_box(box.text_fit == TextFit::Fits);
        ++walk.applied.applied;
    } else if (walk.next < changed.size() && changed[walk.next] < index) {
        walk.ok = false; // an entry the walk stepped past: the list does not match this tree
        return;
    }
    const std::size_t end = index + walk.result.subtree_boxes[index];
    if (walk.next >= changed.size() || changed[walk.next] >= end) {
        return; // nothing below changed: the subtree keeps what the last apply wrote
    }
    if (end > boxes.size()) {
        walk.ok = false;
        return;
    }
    const ScrollAnchor anchor = probe_scroll_anchor(node);
    std::size_t child_index = index + 1;
    for (const auto& child : node.live_children()) {
        if (child_index >= end) {
            walk.ok = false;
            return;
        }
        apply_changes_node(*child, walk, child_index, box.bounds.x, box.bounds.y,
                           ancestor_resized || size_changed);
        if (!walk.ok) {
            return;
        }
        child_index += walk.result.subtree_boxes[child_index];
    }
    produce_scroll_content(node);
    apply_scroll_anchor(node, anchor);
}

} // namespace

LayoutApplyResult apply_layout(const LayoutResult& result, Node& root) {
    return apply_impl(result, root, nullptr);
}

LayoutApplyResult apply_layout_changes(const LayoutResult& result, Node& root,
                                       std::vector<const Node*>& resized, bool base_valid) {
    if (!base_valid || result.changed_all || result.subtree_boxes.size() != result.boxes.size() ||
        result.boxes.empty()) {
        return apply_layout(result, root, resized);
    }
    resized.clear();
    ChangeWalk walk{result, resized, {}, 0, true};
    apply_changes_node(root, walk, 0, 0.0f, 0.0f, false);
    if (!walk.ok || walk.next != result.changed.size()) {
        return apply_layout(result, root, resized); // the full apply heals whatever was missed
    }
    return walk.applied;
}

bool structure_changes_covered(const LayoutResult& result, std::uint64_t since,
                               StructureCoverScratch& scratch) {
    // Past this many changed boxes building the id set costs about what the full apply does.
    constexpr std::size_t kMaxChangedChecked = 4096;
    if (result.changed_all || result.subtree_boxes.size() != result.boxes.size() ||
        result.changed.size() > kMaxChangedChecked) {
        return false;
    }
    if (!scene_structure_journal().read_since(since, scratch.changes)) {
        return false;
    }
    scratch.ids.clear();
    for (const StructureChange& change : scratch.changes) {
        if (change.op == StructureOp::Insert) {
            scratch.ids.push_back(change.child);
        }
    }
    if (scratch.ids.empty()) {
        return true; // removals only
    }
    std::vector<std::uint64_t>& listed = scratch.listed;
    listed.clear();
    listed.reserve(result.changed.size());
    for (std::uint32_t index : result.changed) {
        if (index >= result.boxes.size()) {
            return false;
        }
        listed.push_back(result.boxes[index].id);
    }
    std::sort(listed.begin(), listed.end());
    return std::all_of(scratch.ids.begin(), scratch.ids.end(), [&listed](std::uint64_t id) {
        return std::binary_search(listed.begin(), listed.end(), id);
    });
}

LayoutApplyResult apply_layout(const LayoutResult& result, Node& root,
                               std::vector<const Node*>& resized) {
    resized.clear();
    return apply_impl(result, root, &resized);
}

} // namespace tessera::ui::layout
