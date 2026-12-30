// SPDX-License-Identifier: MIT

#include "focus_internal.hpp"
#include "tessera/ui/scene/event.hpp"
#include "tessera/ui/scene/focus.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"

#include <algorithm>
#include <cstddef>
#include <vector>

namespace tessera::ui {
namespace {

void dispatch_focus_event(Node& target, EventType type) {
    Event event;
    event.type = type;
    dispatch_event_to(target, event);
}

void collect_focusable(Node& node, std::vector<Node*>& tree_order) {
    if (!node.rendered() || node.presence_exiting()) {
        return;
    }
    if (node.focusable()) {
        tree_order.push_back(&node);
    }
    for (const auto& child : node.live_children()) {
        collect_focusable(*child, tree_order);
    }
}

// The nearest ancestor that is a roving-focus group, or nullptr.
const Node* roving_group_of(const Node& node) {
    for (const Node* current = node.parent(); current != nullptr; current = current->parent()) {
        if (current->focus_group() != Node::FocusGroup::None) {
            return current;
        }
    }
    return nullptr;
}

bool inside(const Node& ancestor, const Node& node) {
    for (const Node* current = &node; current != nullptr; current = current->parent()) {
        if (current == &ancestor) {
            return true;
        }
    }
    return false;
}

// The item a user chose: a selected tab or option, or the checked radio.
bool chosen(const Node& node) {
    return node.aria_selected() || (node.role_kind() == AriaRole::Radio && node.aria_checked());
}

// The one item of `group` that stays in the Tab order. While the focus is in the group that is
// the focused item (`active`); from outside it is the chosen item, as in a browser's radio group
// and the WAI-ARIA tabs and listbox patterns, then the remembered active item, then the first.
const Node* roving_stop(const Node& group, NodeId active, const Node* focused,
                        const std::vector<Node*>& tree_order) {
    const bool holds_focus = focused != nullptr && inside(group, *focused);
    const Node* first = nullptr;
    const Node* remembered = nullptr;
    const Node* selected = nullptr;
    for (const Node* node : tree_order) {
        if (!inside(group, *node) || node == &group) {
            continue;
        }
        if (aria_disabled(*node)) {
            continue;
        }
        if (node->id() == active) {
            remembered = node;
        }
        if (chosen(*node) && (selected == nullptr || node->id() == active)) {
            selected = node; // of several chosen (a multi-select), the remembered one
        }
        if (first == nullptr) {
            first = node;
        }
    }
    if (holds_focus && remembered != nullptr) {
        return remembered;
    }
    return selected != nullptr ? selected : remembered != nullptr ? remembered : first;
}

// Positive tab_index values come first, ascending; equal values keep tree order because the
// candidate list was collected in pre-order and the sort is stable. tab_index == 0 follows in
// tree order. Negative values are intentionally absent: they skip sequential traversal but remain
// valid request_focus targets.
std::vector<Node*> tab_order(Node& root, const std::unordered_map<NodeId, NodeId>& roving,
                             const Node* focused) {
    std::vector<Node*> tree_order;
    collect_focusable(root, tree_order);

    std::vector<Node*> ordered;
    ordered.reserve(tree_order.size());
    for (Node* node : tree_order) {
        if (node->tab_index() > 0) {
            ordered.push_back(node);
        }
    }
    std::stable_sort(ordered.begin(), ordered.end(), [](const Node* lhs, const Node* rhs) {
        return lhs->tab_index() < rhs->tab_index();
    });
    for (Node* node : tree_order) {
        if (node->tab_index() != 0) {
            continue;
        }
        // A roving-focus group is one Tab stop (issue #236); its other items take arrows.
        if (const Node* group = roving_group_of(*node)) {
            const auto active = roving.find(group->id());
            const NodeId remembered = active != roving.end() ? active->second : 0;
            if (roving_stop(*group, remembered, focused, tree_order) != node) {
                continue;
            }
        }
        ordered.push_back(node);
    }
    return ordered;
}

// Sequential navigation from a node that is not itself a Tab stop (`tabIndex={-1}`): the nearest
// stop after (before) it in tree order, as in a browser; nullptr when there is none that way.
Node* neighbour_stop(Node& base, const Node& from, const std::vector<Node*>& order, bool forward) {
    std::vector<Node*> tree_order;
    collect_focusable(base, tree_order);
    const auto at = std::find(tree_order.begin(), tree_order.end(), &from);
    if (at == tree_order.end()) {
        return nullptr;
    }
    std::size_t index = static_cast<std::size_t>(at - tree_order.begin());
    while (forward ? ++index < tree_order.size() : index-- > 0) {
        if (std::find(order.begin(), order.end(), tree_order[index]) != order.end()) {
            return tree_order[index];
        }
    }
    return nullptr;
}

bool visible_chain(const Node& node) {
    for (const Node* current = &node; current != nullptr; current = current->parent()) {
        if (!current->rendered() || current->presence_exiting()) {
            return false;
        }
    }
    return true;
}

bool contains(const Node& ancestor, const Node& node) {
    for (const Node* current = &node; current != nullptr; current = current->parent()) {
        if (current == &ancestor) {
            return true;
        }
    }
    return false;
}

Node* find_node_in(Node& node, NodeId id) {
    if (node.id() == id) {
        return &node;
    }
    for (const auto& child : node.live_children()) {
        if (Node* found = find_node_in(*child, id)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

void FocusManager::set_root(Node& root) {
    root_ = &root;
}

bool FocusManager::is_attached(const Node& node) const {
    if (root_ != nullptr) {
        for (const Node* ancestor = &node; ancestor != nullptr; ancestor = ancestor->parent()) {
            if (ancestor == root_) {
                return true;
            }
        }
        return false;
    }
    return node.parent() != nullptr;
}

bool FocusManager::is_valid(const Node& node) const {
    return node.focusable() && visible_chain(node) && is_attached(node) && is_within_modal(node);
}

Node* FocusManager::find_node(NodeId id) const {
    if (root_ == nullptr) {
        return nullptr;
    }
    return find_node_in(*root_, id);
}

Node* FocusManager::modal_root() const {
    if (modal_root_ == nullptr) {
        return nullptr;
    }
    if (root_ == nullptr) {
        return modal_root_;
    }
    return find_node(modal_root_id_);
}

bool FocusManager::allows_focus(const Node& node) const {
    const Node* trap = modal_root();
    return trap == nullptr || contains(*trap, node);
}

bool FocusManager::is_within_modal(const Node& node) const {
    const Node* trap = modal_root();
    return trap == nullptr || contains(*trap, node);
}

void FocusManager::refresh_state() {
    if (root_ == nullptr) {
        return;
    }
    if (focused_ != nullptr) {
        if (Node* resolved = find_node(focused_id_)) {
            focused_ = resolved;
        } else {
            focused_ = nullptr;
            focused_id_ = 0;
            for (const NodeId id : within_ids_) {
                if (Node* stale = find_node(id)) {
                    stale->set_pseudo_state(style::PseudoState::FocusWithin, false);
                    stale->set_pseudo_state(style::PseudoState::FocusVisibleWithin, false);
                }
            }
            within_ids_.clear();
        }
    }
    if (saved_focus_ != nullptr) {
        if (Node* resolved = find_node(saved_focus_id_)) {
            saved_focus_ = resolved;
        } else {
            saved_focus_ = nullptr;
            saved_focus_id_ = 0;
        }
    }
    if (modal_root_ != nullptr) {
        if (Node* resolved = find_node(modal_root_id_)) {
            modal_root_ = resolved;
        } else {
            release_modal_trap();
        }
    }
}

void FocusManager::move_focus_within(Node* previous, Node* current) {
    for (Node* node = previous; node != nullptr; node = node->parent()) {
        if (current != nullptr && inside(*node, *current)) {
            break; // this node and everything above it still contain the focus
        }
        node->set_pseudo_state(style::PseudoState::FocusWithin, false);
        node->set_pseudo_state(style::PseudoState::FocusVisibleWithin, false);
    }
    within_ids_.clear();
    for (Node* node = current; node != nullptr; node = node->parent()) {
        node->set_pseudo_state(style::PseudoState::FocusWithin, true);
        within_ids_.push_back(node->id());
    }
}

// The ring on `node` and, for `:has(:focus-visible)`, on the chain above it.
void FocusManager::show_ring(Node& node, bool visible) {
    node.set_pseudo_state(style::PseudoState::FocusVisible, visible);
    for (Node* up = node.parent(); up != nullptr; up = up->parent()) {
        up->set_pseudo_state(style::PseudoState::FocusVisibleWithin, visible);
    }
}

void FocusManager::release_modal_trap() {
    Node* restore = saved_focus_;
    const NodeId restore_id = saved_focus_id_;
    modal_root_ = nullptr;
    modal_root_id_ = 0;
    saved_focus_ = nullptr;
    saved_focus_id_ = 0;
    if (restore == nullptr) {
        return;
    }
    if (root_ != nullptr) {
        restore = find_node(restore_id);
    }
    if (restore != nullptr) {
        request_focus(restore);
    }
}

bool FocusManager::focus_first_in_modal() {
    if (modal_root_ == nullptr) {
        return false;
    }
    const std::vector<Node*> order = tab_order(*modal_root_, roving_active_, focused_);
    if (order.empty()) {
        clear_focus();
        return false;
    }
    return request_focus(order.front());
}

bool FocusManager::request_focus(Node* node, bool reveal) {
    refresh_state();
    if (node == nullptr || !is_valid(*node)) {
        return false;
    }
    // The roving group around the node now rests on it.
    for (Node* group = node->parent(); group != nullptr; group = group->parent()) {
        if (group->focus_group() != Node::FocusGroup::None) {
            roving_active_[group->id()] = node->id();
        }
    }
    if (focused_ == node) {
        node->set_pseudo_state(style::PseudoState::Focus, true);
        move_focus_within(node, node);
        // The ring stays as it is: nothing moved. The router clears it for a pointer press.
        // Re-requesting focus also re-reveals the node if the scene scrolled it out of view.
        if (reveal) {
            scroll_into_view(*node);
        }
        return true;
    }

    Node* previous = focused_;
    if (previous != nullptr) {
        previous->set_pseudo_state(style::PseudoState::Focus, false);
        previous->set_pseudo_state(style::PseudoState::FocusVisible, false);
    }
    focused_ = node;
    focused_id_ = node->id();
    move_focus_within(previous, node);
    if (previous != nullptr) {
        dispatch_focus_event(*previous, EventType::Blur);
        // A Blur handler may have moved focus again; do not overwrite that decision.
        if (focused_ != node) {
            return true;
        }
    }

    node->set_pseudo_state(style::PseudoState::Focus, true);
    // Before the Focus event, so its handlers see the ring; the router may still override it.
    show_ring(*node, keyboard_modality_);
    dispatch_focus_event(*node, EventType::Focus);
    // Reveal the node in every scrollable ancestor (innermost to outermost) after the Focus event
    // so handlers that moved or resized it are taken into account. Already-visible nodes change no
    // offset; this runs for programmatic requests and keyboard traversal alike.
    if (reveal) {
        scroll_into_view(*node);
    }
    return true;
}

void FocusManager::set_focus_visible(bool visible) {
    refresh_state();
    if (focused_ != nullptr) {
        show_ring(*focused_, visible);
    }
}

void FocusManager::clear_focus() {
    refresh_state();
    if (focused_ == nullptr) {
        return;
    }

    Node* previous = focused_;
    focused_ = nullptr;
    focused_id_ = 0;
    move_focus_within(previous, nullptr);
    previous->set_pseudo_state(style::PseudoState::Focus, false);
    previous->set_pseudo_state(style::PseudoState::FocusVisible, false);
    dispatch_focus_event(*previous, EventType::Blur);
}

bool FocusManager::set_modal_root(Node* node) {
    refresh_state();
    if (node == nullptr) {
        clear_modal_root();
        return true;
    }
    if (!is_attached(*node) || !visible_chain(*node)) {
        return false;
    }

    if (modal_root_ != nullptr) {
        if (modal_root_ == node) {
            return true;
        }
        // Keep the original pre-modal focus unless the new trap contains it.
        if (saved_focus_ != nullptr && contains(*node, *saved_focus_)) {
            saved_focus_ = nullptr;
            saved_focus_id_ = 0;
        }
    } else if (focused_ != nullptr && !contains(*node, *focused_)) {
        saved_focus_ = focused_;
        saved_focus_id_ = focused_id_;
    } else {
        saved_focus_ = nullptr;
        saved_focus_id_ = 0;
    }

    modal_root_ = node;
    modal_root_id_ = node->id();
    if (focused_ == nullptr || !contains(*node, *focused_)) {
        focus_first_in_modal();
    }
    return true;
}

void FocusManager::clear_modal_root() {
    refresh_state();
    if (modal_root_ == nullptr) {
        return;
    }
    release_modal_trap();
}

void FocusManager::reset() {
    // Forget the trap before clearing focus so refresh_state cannot restore the saved target.
    modal_root_ = nullptr;
    modal_root_id_ = 0;
    saved_focus_ = nullptr;
    saved_focus_id_ = 0;
    clear_focus();
}

bool FocusManager::move_focus(Node& root, bool forward) {
    root_ = &root;
    refresh_state();

    Node* trap = modal_root();
    Node& base = trap != nullptr ? *trap : root;
    const std::vector<Node*> order = tab_order(base, roving_active_, focused_);
    if (order.empty()) {
        return false;
    }

    const auto current = std::find(order.begin(), order.end(), focused_);
    std::size_t index = 0;
    if (current == order.end()) {
        if (focused_ != nullptr) {
            if (Node* stop = neighbour_stop(base, *focused_, order, forward)) {
                return request_focus(stop);
            }
        }
        index = forward ? 0 : order.size() - 1;
    } else {
        const std::size_t position = static_cast<std::size_t>(current - order.begin());
        index =
            forward ? (position + 1) % order.size() : (position + order.size() - 1) % order.size();
    }

    return request_focus(order[index]);
}

bool FocusManager::focus_next(Node& root) {
    return move_focus(root, true);
}

bool FocusManager::focus_previous(Node& root) {
    return move_focus(root, false);
}

bool FocusManager::apply_auto_focus(Node& root) {
    if (focused_ != nullptr) {
        return false;
    }
    std::vector<Node*> candidates;
    collect_focusable(root, candidates);
    for (Node* candidate : candidates) {
        if (candidate->auto_focus() && request_focus(candidate)) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui
