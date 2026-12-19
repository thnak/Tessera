// SPDX-License-Identifier: MIT

// Pointer capture, hover and active tracking of the InputRouter. Targets are resolved by id so a
// node removed from the scene is never dereferenced through a stale raw pointer.

#include "hover_dispatch.hpp"
#include "node_lookup.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"
#include "tessera/ui/style/selector/pseudo_state.hpp"

namespace tessera::ui {

bool InputRouter::set_pointer_capture(Node* node, std::uint32_t pointer_id) {
    if (node == nullptr) {
        return false;
    }
    for (std::size_t i = 0; i < capture_count_; ++i) {
        if (captures_[i].pointer_id == pointer_id) {
            captures_[i].node = node;
            captures_[i].node_id = node->id();
            return true;
        }
    }
    if (capture_count_ == kMaxPointerCaptures) {
        return false;
    }
    captures_[capture_count_++] = CaptureEntry{pointer_id, node->id(), node};
    return true;
}

void InputRouter::release_pointer_capture(std::uint32_t pointer_id) {
    remove_capture(pointer_id);
}

Node* InputRouter::captured(std::uint32_t pointer_id) const {
    for (std::size_t i = 0; i < capture_count_; ++i) {
        if (captures_[i].pointer_id == pointer_id) {
            return resolve(captures_[i]);
        }
    }
    return nullptr;
}

Node* InputRouter::resolve(const CaptureEntry& entry) const {
    if (entry.node == nullptr) {
        return nullptr;
    }
    // Before the router has seen a scene root there is nothing to resolve against; the caller owns
    // the node's lifetime in that window.
    if (root_ == nullptr) {
        return entry.node;
    }
    Node* found = find_node_in(*root_, entry.node_id);
    // A different node means the id was reused; treat the stored pointer as stale rather than
    // risking a dereference of the old node.
    return found == entry.node ? found : nullptr;
}

Node* InputRouter::take_capture_target(std::uint32_t pointer_id) {
    for (std::size_t i = 0; i < capture_count_; ++i) {
        if (captures_[i].pointer_id != pointer_id) {
            continue;
        }
        Node* target = resolve(captures_[i]);
        if (target == nullptr) {
            remove_capture(pointer_id);
        }
        return target;
    }
    return nullptr;
}

void InputRouter::remove_capture(std::uint32_t pointer_id) {
    for (std::size_t i = 0; i < capture_count_; ++i) {
        if (captures_[i].pointer_id != pointer_id) {
            continue;
        }
        for (std::size_t j = i + 1; j < capture_count_; ++j) {
            captures_[j - 1] = captures_[j];
        }
        --capture_count_;
        captures_[capture_count_] = CaptureEntry{};
        return;
    }
}

void InputRouter::clear_captures() {
    captures_ = {};
    capture_count_ = 0;
}

void InputRouter::promote_primary_after(std::uint32_t pointer_id) {
    if (pointer_id != primary_pointer_id_) {
        return;
    }
    // Insertion order keeps the hand-off deterministic; pointer 0 is the default mouse id used
    // before any press.
    primary_pointer_id_ = capture_count_ > 0 ? captures_[0].pointer_id : 0;
}

Node* InputRouter::hovered() const {
    if (hovered_ == nullptr || hovered_epoch_ == scene_identity_epoch()) {
        return hovered_;
    }
    if (root_ == nullptr || find_node_in(*root_, hovered_id_) != hovered_) {
        return nullptr;
    }
    hovered_epoch_ = scene_identity_epoch();
    return hovered_;
}

Node* InputRouter::active() const {
    if (active_ == nullptr || active_epoch_ == scene_identity_epoch()) {
        return active_;
    }
    if (root_ == nullptr || find_node_in(*root_, active_id_) != active_) {
        return nullptr;
    }
    active_epoch_ = scene_identity_epoch();
    return active_;
}

void InputRouter::note_pointer_sample(const InputEvent& input) {
    if (input.pointer_kind == PointerKind::Touch) {
        return;
    }
    pointer_sample_.x = input.x;
    pointer_sample_.y = input.y;
    pointer_sample_.timestamp_s = input.timestamp_s;
    ++pointer_sample_.sequence;
    if (pointer_sample_.sequence == 0) {
        pointer_sample_.sequence = 1; // 0 is the "no sample" sequence
    }
    pointer_sample_.valid = true;
}

void InputRouter::set_hover(Node* target, const InputEvent& input) {
    if (target == hovered_ && (target == nullptr || target->id() == hovered_id_)) {
        return;
    }
    // Resolve the previous target before clearing so a removed node is never dereferenced; only a
    // still-attached node is cleared and receives out/leave.
    Node* previous = nullptr;
    if (hovered_ != nullptr && root_ != nullptr) {
        // No node was added or removed since the target was recorded, so it is still the live
        // node it was: the id search below visits every node of the scene (48,000 for a
        // 3,000-row table) and ran for each pointer move that changed the hovered element.
        if (hovered_epoch_ == scene_identity_epoch() ||
            find_node_in(*root_, hovered_id_) == hovered_) {
            previous = hovered_;
        }
    }
    hovered_ = target;
    hovered_id_ = target != nullptr ? target->id() : 0;
    hovered_epoch_ = scene_identity_epoch();
    // `:hover` matches the hovered element and its ancestors (Selectors 4), like `:active`: a
    // Button whose label is under the pointer is hovered too. Only the part of the old chain that
    // the new one does not share is cleared, so a shared ancestor is not restyled on every move.
    const auto in_chain = [](const Node* node, const Node* leaf) {
        for (; leaf != nullptr; leaf = leaf->parent()) {
            if (leaf == node) {
                return true;
            }
        }
        return false;
    };
    for (Node* node = previous; node != nullptr && !in_chain(node, target); node = node->parent()) {
        node->set_pseudo_state(style::PseudoState::Hover, false);
    }
    for (Node* node = target; node != nullptr; node = node->parent()) {
        node->set_pseudo_state(style::PseudoState::Hover, true);
    }
    dispatch_hover_transition(previous, target, input);
}

void InputRouter::clear_hover(bool emit_events, const InputEvent& input) {
    if (hovered_ == nullptr) {
        return;
    }
    Node* previous = nullptr;
    if (root_ != nullptr && (hovered_epoch_ == scene_identity_epoch() ||
                             find_node_in(*root_, hovered_id_) == hovered_)) {
        previous = hovered_;
    }
    hovered_ = nullptr;
    hovered_id_ = 0;
    if (previous != nullptr) {
        for (Node* node = previous; node != nullptr; node = node->parent()) {
            node->set_pseudo_state(style::PseudoState::Hover, false);
        }
        if (emit_events) {
            dispatch_hover_transition(previous, nullptr, input);
        }
    }
}

void InputRouter::set_active(Node* target) {
    if (target == active_ && (target == nullptr || target->id() == active_id_)) {
        return;
    }
    clear_active();
    if (target == nullptr) {
        return;
    }
    active_ = target;
    active_id_ = target->id();
    active_epoch_ = scene_identity_epoch();
    // `:active` matches the pressed element and its ancestors (Selectors 4), so a Button whose
    // label is under the pointer is `:active` as well.
    for (Node* node = target; node != nullptr; node = node->parent()) {
        node->set_pseudo_state(style::PseudoState::Active, true);
    }
}

void InputRouter::clear_active() {
    if (active_ != nullptr) {
        Node* live = nullptr;
        if (root_ != nullptr) {
            live = active_epoch_ == scene_identity_epoch() ? active_
                                                           : find_node_in(*root_, active_id_);
        }
        if (live == active_) {
            for (Node* node = live; node != nullptr; node = node->parent()) {
                node->set_pseudo_state(style::PseudoState::Active, false);
            }
        }
    }
    active_ = nullptr;
    active_id_ = 0;
}

} // namespace tessera::ui
