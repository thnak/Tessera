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
    // The memo is a dense array parallel to `entries_` (issue #735, slice G), and `resolve` hands
    // out references into it. Sizing it here, once, is what keeps those references valid for the
    // tree's lifetime: a `std::vector` that grew later would move every element it already holds.
    // `build_node` has just filled `entries_`, so this is the one moment the node count is known.
    // Nothing resolves during the build, so growing the arrays while it ran would have been safe
    // too - but reserving once is what makes the "reference stays valid" contract provable.
    memo_.resize(entries_.size());
    memoised_.assign(entries_.size(), std::uint8_t{0});
}

void SceneStyleTree::build_node(const Node& node, StyleNode* parent, std::size_t parent_slot) {
    entries_.emplace_back();
    Entry& stored = entries_.back();
    const std::size_t slot = entries_.size() - 1;
    slot_nodes_.push_back(&node);
    parent_slot_.push_back(parent_slot);
    fill_view(stored, node, parent);
    for (const auto& child : node.children()) {
        build_node(*child, &stored.view, slot);
    }
}

std::size_t SceneStyleTree::find_slot(const Node* node) const {
    if (!index_built_) {
        index_.reserve(slot_nodes_.size());
        for (std::size_t slot = 0; slot < slot_nodes_.size(); ++slot) {
            index_.emplace(slot_nodes_[slot], slot);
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

void SceneStyleTree::refresh(const Node& node, StyleNode* parent) {
    const std::size_t slot = find_slot(&node);
    if (slot == kNoSlot) {
        return;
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
    for (const auto& child : node.children()) {
        refresh(*child, &entry.view);
    }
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
