// SPDX-License-Identifier: MIT
//
// Capturing a scene subtree as selector views (`SceneStyleTree`): the build walk, the per-node view
// fill and the restyle entry points. The resolve side (the cascade over the captured views, the
// memo and the container chains) stays in scene_style.cpp.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::style {
namespace {

// Element kinds are a small closed id space (the builtins plus the bounded dynamic table), so the
// symbol each kind's name interns to is cached by id once. Capture then reads a four-byte symbol
// instead of hashing the kind name for every node on every build or restyle (ADR-086 slice 86b).
constexpr std::size_t kElementKindSymbols = kBuiltinElementKinds + ElementKind::kMaxDynamic + 1;
std::array<std::atomic<Symbol>, kElementKindSymbols> g_element_kind_symbols{};

// The selector attribute names are a closed vocabulary (role, the known aria-* keys, plus any
// custom aria-* name), so their symbols are cached once: capture copies four bytes per attribute
// instead of hashing the name for every node on every build or restyle (ADR-086 slice 86e).
constexpr std::size_t kAriaKeySymbols = static_cast<std::size_t>(AriaKey::kCount);
std::array<std::atomic<Symbol>, kAriaKeySymbols> g_aria_key_symbols{};
std::atomic<Symbol> g_role_attribute_symbol{};

Symbol cached_symbol(std::atomic<Symbol>& slot, std::string_view name) noexcept {
    if (const Symbol cached = slot.load(std::memory_order_acquire); cached != Symbol::None) {
        return cached;
    }
    const Symbol symbol = symbols().intern(name);
    if (symbol != Symbol::None) {
        slot.store(symbol, std::memory_order_release);
    }
    return symbol;
}

Symbol role_attribute_symbol() noexcept {
    static constexpr std::string_view kName = "role";
    return cached_symbol(g_role_attribute_symbol, kName);
}

Symbol aria_attribute_symbol(std::string_view name) noexcept {
    const AriaKey key = aria_key_from_name(name);
    if (key != AriaKey::Unknown) {
        const auto index = static_cast<std::size_t>(key);
        if (index < g_aria_key_symbols.size()) {
            return cached_symbol(g_aria_key_symbols[index], aria_key_name(key));
        }
    }
    return symbols().intern(name);
}

Symbol element_kind_symbol(ElementKind kind) noexcept {
    const auto id = static_cast<std::size_t>(kind.id());
    if (id >= kElementKindSymbols) {
        return Symbol::None;
    }
    if (const Symbol cached = g_element_kind_symbols[id].load(std::memory_order_acquire);
        cached != Symbol::None) {
        return cached;
    }
    const Symbol symbol = symbols().intern(kind.name());
    if (symbol != Symbol::None) {
        g_element_kind_symbols[id].store(symbol, std::memory_order_release);
    }
    return symbol;
}

} // namespace

SceneStyleTree::SceneStyleTree(const Node& root)
    : structure_epoch_(scene_structure_epoch()) {
    build(root, nullptr);
}

// Fills `entry`'s selector view from the scene node. Run again on a node whose style inputs changed
// (`restyle_subtree`), so it must leave nothing from the previous contents behind.
void SceneStyleTree::fill_view(Entry& entry, const Node& node, StyleNode* parent) {
    StyleNode& view = entry.view;
    // A component instance host is typed by its component name, so the host side of `::part()`
    // can name it (`Button::part(label)`, stylesheet-v1 section 6.3).
    const Symbol component = node.component_symbol();
    view.component_host = component != Symbol::None;
    view.tag = view.component_host ? component : element_kind_symbol(node.element_kind());
    view.alias_tag = node.element_tag_symbol();
    view.id = node.element_id_symbol();
    view.part_list = node.part_list();
    view.state = node.pseudo_state();
    // The `::part()` boundary is the nearest ancestor component instance; precomputed so matching
    // never walks ancestors for it.
    view.host = parent == nullptr ? nullptr : (parent->component_host ? parent : parent->host);
    const auto& paint = node.paint_data();
    view.has_text = paint.has_value() && paint->kind == tessera::ui::PaintKind::Text;

    // `role` and `aria-*` are the attributes a selector can name, as in a browser (`[role="list"]`,
    // `[aria-level="2"]`). The user-agent sheet needs them: `h1`-`h6` are all `Text` and differ
    // only by `aria-level` (issue #606). The views point at node-owned storage, which outlives this
    // tree.
    view.clear_links();
    const bool has_role = !node.role().empty();
    const auto& aria_attributes = node.aria_attributes();
    if (const std::size_t count = (has_role ? 1U : 0U) + aria_attributes.size(); count != 0) {
        view.attributes().reserve(count);
    }
    if (has_role) {
        view.attributes().push_back(AttributeView{role_attribute_symbol(), node.role()});
    }
    for (const Node::AriaAttribute& aria : aria_attributes) {
        view.attributes().push_back(AttributeView{aria_attribute_symbol(aria.name), aria.value});
    }

    // The node's class attribute is an interned list whose tokens were split into symbols when the
    // text was first set, so a restyle points at them: no tokenizing, no hashing, no copy.
    view.classes = class_lists().symbols_of(node.class_list());
    view.parent = parent;
    view.scope_root = !attachments_.empty() && is_attachment_root(node);
    view.boundary_root = !attachments_.empty() && is_boundary_root_node(node);
    view.inside_boundary = view.boundary_root || (parent != nullptr && parent->inside_boundary);
    view.slotted = !slotted_.empty() && slotted_.contains(&node);
}

void SceneStyleTree::build(const Node& node, StyleNode* parent) {
    build_node(node, parent, kNoSlot, 0);
}

std::size_t SceneStyleTree::add_slot(const Node& node, StyleNode* parent, std::size_t parent_slot) {
    const std::size_t slot = slots_.add(node, parent_slot);
    if (slot == entries_.size()) {
        entries_.emplace_back();
        // The memo is a dense array parallel to `entries_` (issue #735, slice G), and `resolve`
        // hands out references into it, so it must never move an element: a `StableVector` appends
        // without doing so, which is also what lets `reconcile` add slots to a tree that has
        // already resolved. A reused slot already has its entry and memo cell (both emptied by
        // `retire_subtree`).
        memo_.add_slot();
    }
    Entry& stored = entries_[slot];
    fill_view(stored, node, parent);
    return slot;
}

void SceneStyleTree::build_node(const Node& node, StyleNode* parent, std::size_t parent_slot,
                                std::size_t depth) {
    if (depth > kMaxStyleTreeDepth) {
        return; // refuse a tree deeper than the walk budget rather than overflow the stack
    }
    const std::size_t slot = add_slot(node, parent, parent_slot);
    StyleNode* view = &entries_[slot].view;
    if (parent != nullptr) {
        parent->children().push_back(view);
    }
    if (parent_slot != kNoSlot) {
        slots_.children(parent_slot).push_back(static_cast<std::uint32_t>(slot));
    }
    // Only a node with children reserves: `children()` creates the view's link block on first use,
    // which a leaf (most nodes) never needs.
    if (const std::size_t count = node.live_children().size(); count != 0) {
        view->children().reserve(count);
        slots_.children(slot).reserve(count);
    }
    for (const auto& child : node.live_children()) {
        build_node(*child, view, slot, depth + 1);
    }
}

std::size_t SceneStyleTree::append_subtree(const Node& node, StyleNode* parent,
                                           std::size_t parent_slot, std::size_t depth) {
    const std::size_t slot = add_slot(node, parent, parent_slot);
    StyleNode* view = &entries_[slot].view;
    if (const std::size_t count = node.live_children().size(); count != 0) {
        view->children().reserve(count);
        slots_.children(slot).reserve(count);
    }
    for (const auto& child : node.live_children()) {
        if (depth >= kMaxStyleTreeDepth) {
            break; // refuse subtrees past the walk budget
        }
        const std::size_t child_slot = append_subtree(*child, view, slot, depth + 1);
        view->children().push_back(&entries_[child_slot].view);
        slots_.children(slot).push_back(static_cast<std::uint32_t>(child_slot));
    }
    return slot;
}

void SceneStyleTree::drop_style(std::size_t slot) {
    memo_.drop(slot);
}

void SceneStyleTree::retire_subtree(std::size_t slot) {
    std::vector<std::size_t> pending{slot};
    while (!pending.empty()) {
        const std::size_t current = pending.back();
        pending.pop_back();
        const Node* const node = slots_.node(current);
        if (!slots_.retire(current)) {
            continue;
        }
        if (node != nullptr) {
            slotted_.erase(node);
        }
        drop_style(current);
        memo_.clear_chain(current);
        entries_[current].view.children().clear();
        for (const std::uint32_t child : slots_.children(current)) {
            // A child already adopted by another parent (moved out, then its old parent removed in
            // the same frame) is no longer this slot's to retire.
            if (slots_.parent(child) == current) {
                pending.push_back(child);
            }
        }
        slots_.children(current).clear();
    }
}

bool SceneStyleTree::reconcile(const Node& root) {
    if (needs_rebuild() || !reconcile_below(root, 0)) {
        return false;
    }
    structure_epoch_ = scene_structure_epoch();
    invalidate_counters();
    return true;
}

bool SceneStyleTree::reconcile_below(const Node& node, std::size_t depth) {
    if (depth > kMaxStyleTreeDepth) {
        return true; // stop descending rather than overflow on a pathologically deep tree
    }
    if (!has_flag(node.subtree_dirty(), Dirty::Children)) {
        return true;
    }
    if (has_flag(node.dirty(), Dirty::Children) && !reconcile_parent(node)) {
        return false;
    }
    for (const auto& child : node.live_children()) {
        if (!reconcile_below(*child, depth + 1)) {
            return false;
        }
    }
    return true;
}

bool SceneStyleTree::reconcile_parent(const Node& node) {
    const std::size_t parent = slots_.find(&node);
    if (parent == kNoSlot || !slots_.live(parent) || slots_.serial(parent) != node.serial()) {
        return false;
    }
    StyleNode* parent_view = &entries_[parent].view;
    // Take the old list: retiring and appending below both touch the slot tables.
    // Both lists are members that keep their capacity, so a parent reconciled every frame (a list
    // that filters) allocates nothing for them; `reconcile_parent` is not re-entered while they
    // are live (appending a subtree never reconciles).
    std::vector<std::uint32_t>& before = reconcile_before_;
    before.assign(slots_.children(parent).begin(), slots_.children(parent).end());
    const std::uint32_t generation = slots_.next_generation();
    std::vector<std::uint32_t>& after = reconcile_after_;
    after.clear();
    after.reserve(node.live_children().size());
    for (const auto& child : node.live_children()) {
        std::size_t slot = slots_.find(child.get());
        if (slot != kNoSlot) {
            if (slots_.live(slot) && slots_.serial(slot) == child->serial()) {
                if (slots_.parent(slot) != parent) {
                    // Moved here from another parent: its views point at the old parent, and the
                    // nearest component host may differ, so it re-reads like a restyled subtree.
                    slots_.set_parent(slot, parent);
                    refresh(*child, parent_view, 1);
                }
                slots_.set_mark(slot, generation);
                after.push_back(static_cast<std::uint32_t>(slot));
                continue;
            }
            // The address was reused by a different node, or the slot was retired.
            retire_subtree(slot);
        }
        slot = append_subtree(*child, parent_view, parent, 1);
        slots_.set_mark(slot, generation);
        after.push_back(static_cast<std::uint32_t>(slot));
    }
    for (const std::uint32_t old_slot : before) {
        if (slots_.live(old_slot) && slots_.mark(old_slot) != generation &&
            slots_.parent(old_slot) == parent) {
            retire_subtree(old_slot);
        }
    }
    parent_view->children().clear();
    parent_view->children().reserve(after.size());
    for (const std::uint32_t slot : after) {
        parent_view->children().push_back(&entries_[slot].view);
    }
    slots_.children(parent).swap(after); // `after` keeps the old buffer for the next pass
    return true;
}

void SceneStyleTree::restyle_subtree(const Node& node) {
    if (slots_.find(&node) == kNoSlot) {
        return;
    }
    invalidate_counters();
    // The topmost restyled node: a node's style depends only on itself and its ancestors, so
    // everything below this one is recomputed and everything outside it kept its style.
    restyle_log_.record_root(node);
    const std::size_t parent = node.parent() == nullptr ? kNoSlot : slots_.find(node.parent());
    refresh(node, parent == kNoSlot ? nullptr : &entries_[parent].view, 0);
}

void SceneStyleTree::restyle_marked(const std::vector<const Node*>& marked) {
    marked_scratch_.clear();
    for (const Node* node : marked) {
        const std::size_t slot = slots_.find(node);
        if (slot != kNoSlot && slots_.live(slot)) {
            marked_scratch_.push_back(node);
        }
    }
    std::sort(marked_scratch_.begin(), marked_scratch_.end());
    marked_scratch_.erase(std::unique(marked_scratch_.begin(), marked_scratch_.end()),
                          marked_scratch_.end());
    // Topmost only: a marked node restyles its whole subtree, and an ancestor in the set already
    // covers it. Skipped nodes are collected first so the set is not read while it shrinks.
    marked_roots_.clear();
    for (const Node* node : marked_scratch_) {
        bool covered = false;
        for (const Node* up = node->parent(); up != nullptr && !covered; up = up->parent()) {
            covered = std::binary_search(marked_scratch_.begin(), marked_scratch_.end(), up);
        }
        if (!covered) {
            marked_roots_.push_back(node);
        }
    }
    for (const Node* node : marked_roots_) {
        restyle_subtree(*node);
    }
}

void SceneStyleTree::restyle_node(const Node& node) {
    const std::size_t slot = slots_.find(&node);
    if (slot == kNoSlot) {
        return;
    }
    invalidate_counters();
    restyle_log_.record_node(node);
    const std::size_t parent = node.parent() == nullptr ? kNoSlot : slots_.find(node.parent());
    refresh_one(node, parent == kNoSlot ? nullptr : &entries_[parent].view);
}

void SceneStyleTree::refresh(const Node& node, StyleNode* parent, std::size_t depth) {
    if (depth > kMaxStyleTreeDepth) {
        return; // refuse past the walk budget rather than overflow
    }
    Entry* entry = refresh_one(node, parent);
    if (entry == nullptr) {
        return;
    }
    for (const auto& child : node.live_children()) {
        refresh(*child, &entry->view, depth + 1);
    }
}

SceneStyleTree::Entry* SceneStyleTree::refresh_one(const Node& node, StyleNode* parent) {
    const std::size_t slot = slots_.find(&node);
    if (slot == kNoSlot) {
        return nullptr;
    }
    Entry& entry = entries_[slot];
    fill_view(entry, node, parent);
    // Remember the layout digest this node's style had before the restyle, so the caller can ask
    // whether the restyle moved a box (issue #735, slice A). A node with no memoised style has no
    // "before" to compare against, so it is recorded as changed.
    restyle_log_.record_entry(node, memo_.digest(slot));
    // Drop the style itself, not just the flag: `memo_.erase` used to release the entry, and a
    // dropped generation should not keep its shared entries alive through a restyle.
    memo_.drop(slot);
    return &entry;
}

StyleNode* SceneStyleTree::mutable_view(const Node& node) {
    const std::size_t slot = slots_.of(node);
    if (slot == kNoSlot) {
        return nullptr;
    }
    Entry& entry = entries_[slot];
    entry.view.state = node.pseudo_state();
    return &entry.view;
}

const StyleNode* SceneStyleTree::view(const Node& node) {
    return mutable_view(node);
}

} // namespace tessera::ui::style
