// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/node.hpp"

#include <cstdint>

// The ADR-139 `AnimatePresence` state-machine vocabulary shared by generated components and the
// scene (element-transitions-v1.md sections 3.2-3.6). Generated code owns one PresenceSlot per
// presence-controlled branch/item and drives the phase; the Node calls below keep the scene-side
// presentation flags (`:entering`/`:exiting`, pointer/hit/a11y/focus gate, layout="pop" flow
// membership and mode="wait" hiding) in one place.
namespace tessera::ui {

enum class PresencePhase : std::uint8_t { Absent, Entering, Present, Exiting };
enum class PresenceLayout : std::uint8_t { Keep, Pop };

struct PresenceOptions {
    PresenceLayout layout = PresenceLayout::Keep;
    bool initial = false;
    bool wait = false;
};

struct PresenceLimits {
    std::uint32_t exit_timeout_ms = 1000;
    std::uint32_t max_exiting = 32;
};

struct PresenceSlot {
    PresencePhase phase = PresencePhase::Absent;
    double exit_ms = 0.0;
    std::uint64_t exit_order = 0;
    bool await_style = false;
    bool wait_hidden = false;
};

inline void presence_enter(Node& node, bool wait_hidden) {
    node.set_presence_exiting(false);
    node.set_presence_out_of_flow(false);
    node.set_presence_focus_handled(false);
    node.set_pseudo_state(style::PseudoState::Exiting, false);
    if (wait_hidden) {
        node.set_presence_wait_hidden(true);
        node.set_pseudo_state(style::PseudoState::Entering, false);
    } else {
        node.set_presence_wait_hidden(false);
        node.set_pseudo_state(style::PseudoState::Entering, true);
    }
}

inline void presence_activate_enter(Node& node) {
    node.set_presence_wait_hidden(false);
    node.set_pseudo_state(style::PseudoState::Exiting, false);
    node.set_pseudo_state(style::PseudoState::Entering, true);
}

inline void presence_become_present(Node& node) {
    node.set_presence_wait_hidden(false);
    node.set_presence_out_of_flow(false);
    node.set_presence_exiting(false);
    node.set_presence_focus_handled(false);
    node.set_pseudo_state(style::PseudoState::Entering, false);
    node.set_pseudo_state(style::PseudoState::Exiting, false);
}

inline void presence_begin_exit(Node& node, PresenceLayout layout) {
    node.set_presence_wait_hidden(false);
    node.set_presence_exiting(true);
    node.set_presence_focus_handled(false);
    node.set_presence_out_of_flow(layout == PresenceLayout::Pop);
    node.set_pseudo_state(style::PseudoState::Entering, false);
    node.set_pseudo_state(style::PseudoState::Exiting, true);
}

// Exiting -> Present on a reversed condition: the same node returns with no new instance and its
// identity/styles intact.
inline void presence_reverse(Node& node) {
    node.set_presence_wait_hidden(false);
    node.set_presence_out_of_flow(false);
    node.set_presence_exiting(false);
    node.set_presence_focus_handled(false);
    node.set_pseudo_state(style::PseudoState::Entering, false);
    node.set_pseudo_state(style::PseudoState::Exiting, false);
}

// Absent cleanup for a detached branch/item; clears every presence-owned flag and pseudo state.
inline void presence_clear(Node& node) {
    node.set_presence_wait_hidden(false);
    node.set_presence_out_of_flow(false);
    node.set_presence_exiting(false);
    node.set_presence_focus_handled(false);
    node.set_pseudo_state(style::PseudoState::Entering, false);
    node.set_pseudo_state(style::PseudoState::Exiting, false);
}

} // namespace tessera::ui
