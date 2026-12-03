// SPDX-License-Identifier: MIT
//
// Capturing a scene subtree as selector views (`SceneStyleTree`): the build walk, the per-node view
// fill and the restyle entry points. The resolve side (the cascade over the captured views, the
// memo and the container chains) stays in scene_style.cpp.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/scene_style.hpp"

#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::style {

SceneStyleTree::SceneStyleTree(const Node& root)
    : structure_epoch_(scene_structure_epoch()) {
    build(root, nullptr);
}

// Fills `entry`'s selector view from the scene node. Run again on a node whose style inputs changed
// (`restyle_subtree`), so it must leave nothing from the previous contents behind.
void SceneStyleTree::fill_view(Entry& entry, const Node& node, StyleNode* parent) {
    entry.node = &node;
    StyleNode& view = entry.view;
    // A component instance host is typed by its component name, so the host side of `::part()`
    // can name it (`Button::part(label)`, stylesheet-v1 section 6.3).
    const std::string_view component = node.component_name();
    view.component_host = !component.empty();
    view.tag = view.component_host ? component : node.element_kind();
    view.alias_tag = node.element_tag();
    view.id = node.element_id();
    view.part = node.part();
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
    view.attributes.clear();
    const bool has_role = !node.role().empty();
    const auto& aria_attributes = node.aria_attributes();
    if (const std::size_t count = (has_role ? 1U : 0U) + aria_attributes.size(); count != 0) {
        view.attributes.reserve(count);
    }
    if (has_role) {
        view.attributes.push_back(AttributeView{"role", node.role()});
    }
    for (const Node::AriaAttribute& aria : aria_attributes) {
        view.attributes.push_back(AttributeView{aria.name, aria.value});
    }

    // The class views point into this entry's own copy of the class string, one string for all the
    // tokens (a token per `std::string` plus a vector of them was most of the allocations of
    // capturing a node). The entry sits in a deque, so it never moves and the views stay valid, and
    // the copy is complete before any view is taken. Two passes over the string - count, then
    // slice - size `classes` exactly instead of growing it token by token.
    entry.class_storage.assign(node.class_name());
    const std::string_view classes_text = entry.class_storage;
    const auto is_space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    std::size_t token_count = 0;
    for (std::size_t i = 0; i < classes_text.size();) {
        while (i < classes_text.size() && is_space(classes_text[i])) {
            ++i;
        }
        if (i == classes_text.size()) {
            break;
        }
        ++token_count;
        while (i < classes_text.size() && !is_space(classes_text[i])) {
            ++i;
        }
    }
    view.classes.clear();
    view.classes.reserve(token_count);
    for (std::size_t i = 0; i < classes_text.size();) {
        while (i < classes_text.size() && is_space(classes_text[i])) {
            ++i;
        }
        const std::size_t begin = i;
        while (i < classes_text.size() && !is_space(classes_text[i])) {
            ++i;
        }
        if (i > begin) {
            view.classes.push_back(classes_text.substr(begin, i - begin));
        }
    }
    view.parent = parent;
}

void SceneStyleTree::build(const Node& node, StyleNode* parent) {
    build_node(node, parent, kNoSlot);
}

std::size_t SceneStyleTree::add_slot(const Node& node, StyleNode* parent, std::size_t parent_slot) {
    entries_.emplace_back();
    Entry& stored = entries_.back();
    const std::size_t slot = entries_.size() - 1;
    slot_nodes_.push_back(&node);
    parent_slot_.push_back(parent_slot);
    slot_serial_.push_back(node.serial());
    live_.push_back(1);
    child_slots_.emplace_back();
    mark_.push_back(0);
    // The memo is a dense array parallel to `entries_` (issue #735, slice G), and `resolve` hands
    // out references into it, so it must never move an element: a `StableVector` appends without
    // doing so, which is also what lets `reconcile` add slots to a tree that has already resolved.
    memo_.emplace_back();
    memoised_.push_back(0);
    if (index_built_) {
        index_[&node] = slot;
    }
    fill_view(stored, node, parent);
    return slot;
}

void SceneStyleTree::build_node(const Node& node, StyleNode* parent, std::size_t parent_slot) {
    const std::size_t slot = add_slot(node, parent, parent_slot);
    StyleNode* view = &entries_[slot].view;
    if (parent != nullptr) {
        parent->children.push_back(view);
    }
    if (parent_slot != kNoSlot) {
        child_slots_[parent_slot].push_back(static_cast<std::uint32_t>(slot));
    }
    view->children.reserve(node.children().size());
    child_slots_[slot].reserve(node.children().size());
    for (const auto& child : node.children()) {
        build_node(*child, view, slot);
    }
}

std::size_t SceneStyleTree::append_subtree(const Node& node, StyleNode* parent,
                                           std::size_t parent_slot) {
    const std::size_t slot = add_slot(node, parent, parent_slot);
    StyleNode* view = &entries_[slot].view;
    view->children.reserve(node.children().size());
    child_slots_[slot].reserve(node.children().size());
    for (const auto& child : node.children()) {
        const std::size_t child_slot = append_subtree(*child, view, slot);
        view->children.push_back(&entries_[child_slot].view);
        child_slots_[slot].push_back(static_cast<std::uint32_t>(child_slot));
    }
    return slot;
}

void SceneStyleTree::drop_style(std::size_t slot) {
    memo_[slot] = ComputedStyle{};
    memoised_[slot] = 0;
}

void SceneStyleTree::retire_subtree(std::size_t slot) {
    std::vector<std::size_t> pending{slot};
    while (!pending.empty()) {
        const std::size_t current = pending.back();
        pending.pop_back();
        if (live_[current] == 0) {
            continue;
        }
        live_[current] = 0;
        ++dead_slots_;
        if (index_built_) {
            const auto found = index_.find(slot_nodes_[current]);
            if (found != index_.end() && found->second == current) {
                index_.erase(found);
            }
        }
        slot_nodes_[current] = nullptr;
        drop_style(current);
        if (current < containers_.size()) {
            containers_[current].clear();
        }
        entries_[current].view.children.clear();
        for (const std::uint32_t child : child_slots_[current]) {
            // A child already adopted by another parent (moved out, then its old parent removed in
            // the same frame) is no longer this slot's to retire.
            if (parent_slot_[child] == current) {
                pending.push_back(child);
            }
        }
        child_slots_[current].clear();
    }
}

bool SceneStyleTree::reconcile(const Node& root) {
    if (needs_rebuild() || !reconcile_below(root)) {
        return false;
    }
    structure_epoch_ = scene_structure_epoch();
    return true;
}

bool SceneStyleTree::reconcile_below(const Node& node) {
    if (!has_flag(node.subtree_dirty(), Dirty::Children)) {
        return true;
    }
    if (has_flag(node.dirty(), Dirty::Children) && !reconcile_parent(node)) {
        return false;
    }
    for (const auto& child : node.children()) {
        if (!reconcile_below(*child)) {
            return false;
        }
    }
    return true;
}

bool SceneStyleTree::reconcile_parent(const Node& node) {
    const std::size_t parent = find_slot(&node);
    if (parent == kNoSlot || live_[parent] == 0 || slot_serial_[parent] != node.serial()) {
        return false;
    }
    StyleNode* parent_view = &entries_[parent].view;
    // Take the old list: retiring and appending below both touch the slot tables.
    const std::vector<std::uint32_t> before = child_slots_[parent];
    const std::uint32_t generation = ++mark_generation_;
    std::vector<std::uint32_t> after;
    after.reserve(node.children().size());
    for (const auto& child : node.children()) {
        std::size_t slot = find_slot(child.get());
        if (slot != kNoSlot) {
            if (live_[slot] != 0 && slot_serial_[slot] == child->serial()) {
                if (parent_slot_[slot] != parent) {
                    // Moved here from another parent: its views point at the old parent, and the
                    // nearest component host may differ, so it re-reads like a restyled subtree.
                    parent_slot_[slot] = parent;
                    refresh(*child, parent_view);
                }
                mark_[slot] = generation;
                after.push_back(static_cast<std::uint32_t>(slot));
                continue;
            }
            // The address was reused by a different node, or the slot was retired.
            retire_subtree(slot);
        }
        slot = append_subtree(*child, parent_view, parent);
        mark_[slot] = generation;
        after.push_back(static_cast<std::uint32_t>(slot));
    }
    for (const std::uint32_t old_slot : before) {
        if (live_[old_slot] != 0 && mark_[old_slot] != generation &&
            parent_slot_[old_slot] == parent) {
            retire_subtree(old_slot);
        }
    }
    parent_view->children.clear();
    parent_view->children.reserve(after.size());
    for (const std::uint32_t slot : after) {
        parent_view->children.push_back(&entries_[slot].view);
    }
    child_slots_[parent] = std::move(after);
    return true;
}

std::size_t SceneStyleTree::find_slot(const Node* node) const {
    if (!index_built_) {
        index_.reserve(slot_nodes_.size());
        for (std::size_t slot = 0; slot < slot_nodes_.size(); ++slot) {
            if (live_[slot] != 0) {
                index_.emplace(slot_nodes_[slot], slot);
            }
        }
        index_built_ = true;
    }
    const auto found = index_.find(node);
    return found == index_.end() ? kNoSlot : found->second;
}

void SceneStyleTree::restyle_subtree(const Node& node) {
    if (find_slot(&node) == kNoSlot) {
        return;
    }
    // The topmost restyled node: a node's style depends only on itself and its ancestors, so
    // everything below this one is recomputed and everything outside it kept its style.
    restyled_roots_.push_back(&node);
    const std::size_t parent = node.parent() == nullptr ? kNoSlot : find_slot(node.parent());
    refresh(node, parent == kNoSlot ? nullptr : &entries_[parent].view);
}

void SceneStyleTree::restyle_node(const Node& node) {
    const std::size_t slot = find_slot(&node);
    if (slot == kNoSlot) {
        return;
    }
    restyled_nodes_.push_back(&node);
    const std::size_t parent = node.parent() == nullptr ? kNoSlot : find_slot(node.parent());
    refresh_one(node, parent == kNoSlot ? nullptr : &entries_[parent].view);
}

void SceneStyleTree::refresh(const Node& node, StyleNode* parent) {
    Entry* entry = refresh_one(node, parent);
    if (entry == nullptr) {
        return;
    }
    for (const auto& child : node.children()) {
        refresh(*child, &entry->view);
    }
}

SceneStyleTree::Entry* SceneStyleTree::refresh_one(const Node& node, StyleNode* parent) {
    const std::size_t slot = find_slot(&node);
    if (slot == kNoSlot) {
        return nullptr;
    }
    Entry& entry = entries_[slot];
    fill_view(entry, node, parent);
    // Remember the layout digest this node's style had before the restyle, so the caller can ask
    // whether the restyle moved a box (issue #735, slice A). A node with no memoised style has no
    // "before" to compare against, so it is recorded as changed.
    const bool had_style = memoised_[slot] != 0;
    restyled_.push_back(
        RestyledEntry{&node, had_style ? memo_[slot].cached_digest() : std::uint64_t{0}});
    // Drop the style itself, not just the flag: `memo_.erase` used to release the entry, and a
    // dropped generation should not keep its shared entries alive through a restyle.
    memo_[slot] = ComputedStyle{};
    memoised_[slot] = 0;
    return &entry;
}

StyleNode* SceneStyleTree::mutable_view(const Node& node) {
    const std::size_t slot = slot_of(node);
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
