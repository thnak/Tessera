// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::ui::style {

// Pseudo-state bits used by selector matching. The input layer owns the interaction states
// (`Hover`, `Active`, `Focus`, `FocusVisible`, `FocusWithin`); component state owns the rest.
// Keeping the bits in one small header lets the scene graph expose state without depending on the
// stylesheet engine's parsing and cascade code.
enum class PseudoState : std::uint16_t {
    None = 0,
    Hover = 1u << 0,
    Active = 1u << 1,
    Focus = 1u << 2,
    FocusVisible = 1u << 3,
    Disabled = 1u << 4,
    Checked = 1u << 5,
    Required = 1u << 6,
    // Set by `FocusManager` on the focused node and every ancestor (`:focus-within`).
    FocusWithin = 1u << 7,
    // `AnimatePresence` presence states (element-transitions-v1 section 3.3): set on the
    // presence-controlled node for the duration of its enter / exit; selectors match them on the
    // node and its descendants.
    Entering = 1u << 8,
    Exiting = 1u << 9,
    // Set by `FocusManager` on every ancestor of the node that shows the focus ring. It answers
    // `:has(:focus-visible)` without walking the subtree.
    FocusVisibleWithin = 1u << 10,
};

constexpr PseudoState operator|(PseudoState lhs, PseudoState rhs) {
    return static_cast<PseudoState>(static_cast<std::uint16_t>(static_cast<std::uint16_t>(lhs) |
                                                               static_cast<std::uint16_t>(rhs)));
}

constexpr PseudoState operator&(PseudoState lhs, PseudoState rhs) {
    return static_cast<PseudoState>(static_cast<std::uint16_t>(static_cast<std::uint16_t>(lhs) &
                                                               static_cast<std::uint16_t>(rhs)));
}

constexpr PseudoState operator~(PseudoState value) {
    return static_cast<PseudoState>(static_cast<std::uint16_t>(~static_cast<std::uint16_t>(value)));
}

constexpr PseudoState& operator|=(PseudoState& lhs, PseudoState rhs) {
    lhs = lhs | rhs;
    return lhs;
}

constexpr PseudoState& operator&=(PseudoState& lhs, PseudoState rhs) {
    lhs = lhs & rhs;
    return lhs;
}

constexpr bool has_state(PseudoState value, PseudoState flag) {
    return (value & flag) != PseudoState::None;
}

} // namespace tessera::ui::style
