// SPDX-License-Identifier: MIT

// Interaction-policy facade of `ui::Node` (docs/architecture/god-type-audit-v1.md section 3.1):
// visibility, hit eligibility, focus reachability, selection policy, the cursor the app reports
// for a hovered node, and the pseudo-class bits the style pass matches on. The values live in
// `NodeInputPolicy`; the bodies here own the frame policy, i.e. which dirty domain each change
// raises.

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/structure_epoch.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>

namespace tessera::ui {

void NodeInteractionApi::set_visible(bool visible) {
    Node& self = node();
    if (self.input_.set_visible(visible)) {
        note_scene_visibility_change();
        self.mark_dirty(Dirty::Layout | Dirty::Paint | Dirty::Render);
    }
}

void NodeInteractionApi::set_style_hidden(bool hidden) {
    Node& self = node();
    if (self.input_.set_style_hidden(hidden)) {
        // Paint and render only: unlike `display: none`, `visibility: hidden` keeps the node's
        // layout box, so the parent must not reflow. Hit testing is not a dirty domain (the next
        // query reads the flag directly), and the accessibility tree is rebuilt on demand.
        self.mark_dirty(Dirty::Paint | Dirty::Render);
    }
}

void NodeInteractionApi::set_focusable(bool focusable) {
    Node& self = node();
    if (self.input_.set_focusable(focusable)) {
        self.mark_dirty(Dirty::Style);
    }
}

void NodeInteractionApi::set_pointer_events(bool enabled) {
    // Hit testing is not a dirty domain: the next input query reads the flag directly, so nothing
    // is repainted and no damage is raised by a stylesheet-only change.
    node().input_.set_pointer_events(enabled);
}

void NodeInteractionApi::set_touch_action(style::TouchAction value) {
    // Input only: the next gesture reads the mask directly, so no pixels or boxes are invalidated.
    node().ident().touch_action = value;
}

style::TouchAction NodeInteractionApi::touch_action() const {
    return node().ident().touch_action;
}

void NodeInteractionApi::set_user_select(UserSelect value) {
    node().input_.set_user_select(value);
}

void NodeInteractionApi::set_cursor(style::CursorKind value) {
    // No dirty domain: a cursor change paints nothing and moves no box. The app reads the hovered
    // node's value after input, so marking the frame dirty here would only cause phantom paints. A
    // no-op when unchanged keeps a steady scene clean.
    node().input_.set_cursor(value);
}

bool NodeInteractionApi::text_selection_allowed() const {
    const Node& self = node();
    // A text field stays selectable even inside a `user-select: none` subtree, as in CSS: `none`
    // suppresses the document's selection gesture, it does not disable an editable control.
    if (self.element_kind() == ElementKind::TextInput ||
        self.element_kind() == ElementKind::TextArea) {
        return true;
    }
    return self.input_.user_select() != UserSelect::None;
}

void NodeInteractionApi::set_tab_index(int tab_index) {
    const auto next = static_cast<std::int16_t>(std::clamp(tab_index, -32767, 32767));
    node().write_slot<NodeDecor>([&](NodeDecor& decor) {
        const bool changed = decor.tab_index != next;
        decor.tab_index = next;
        return changed;
    });
}

void NodeInteractionApi::set_tab_index_text(std::string_view value) {
    int parsed = 0;
    (void)std::from_chars(value.data(), value.data() + value.size(), parsed);
    set_tab_index(parsed);
}

void NodeInteractionApi::set_pseudo_state(style::PseudoState state) {
    Node& self = node();
    if (self.ident().pseudo_state == state) {
        return;
    }
    self.ident().pseudo_state = state;
    self.mark_dirty(Dirty::Style);
}

void NodeInteractionApi::set_pseudo_state(style::PseudoState state, bool enabled) {
    const style::PseudoState current = node().ident().pseudo_state;
    const style::PseudoState next = enabled ? (current | state) : (current & ~state);
    set_pseudo_state(next);
}

void NodeInteractionApi::set_presence_exiting(bool exiting) {
    Node& self = node();
    NodePresence& presence = self.slot<NodePresence>();
    if (presence.exiting() == exiting) {
        return;
    }
    presence.set_exiting(exiting);
    self.mark_dirty(Dirty::Style | Dirty::Paint | Dirty::Render);
}

void NodeInteractionApi::set_presence_out_of_flow(bool out_of_flow) {
    Node& self = node();
    NodePresence& presence = self.slot<NodePresence>();
    if (presence.out_of_flow() == out_of_flow) {
        return;
    }
    presence.set_out_of_flow(out_of_flow);
    // The node leaves or rejoins the parent's layout flow: siblings reflow.
    self.mark_dirty(Dirty::Layout | Dirty::Paint | Dirty::Render);
}

void NodeInteractionApi::set_presence_wait_hidden(bool hidden) {
    Node& self = node();
    NodePresence& presence = self.slot<NodePresence>();
    if (presence.wait_hidden() == hidden) {
        return;
    }
    presence.set_wait_hidden(hidden);
    (void)self.input_.set_style_hidden(hidden);
    // The style pass re-evaluates the node once its wait-hidden style gate flips.
    self.mark_dirty(Dirty::Style | Dirty::Paint | Dirty::Render);
}

void NodeInteractionApi::set_presence_focus_handled(bool handled) {
    Node& self = node();
    NodePresence& presence = self.slot<NodePresence>();
    presence.set_focus_handled(handled);
}

} // namespace tessera::ui
