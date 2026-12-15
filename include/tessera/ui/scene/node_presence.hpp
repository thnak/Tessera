// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

// Presence-related scene state of one node (ADR-139, element-transitions-v1.md sections 3.4 and
// 3.6). Kept in its own on-demand NodeParts slot: almost every node is not presence-controlled, so
// the common node pays no byte for it. The flags are read by the whole-scene passes that must skip
// an exiting node (hit testing, accessibility, focus and automation) and by the generated presence
// state machine through the NodeInteractionApi facade.
namespace tessera::ui {

class NodePresence {
public:
    // The node is in the Exiting phase of AnimatePresence: it still paints, but is not hit-tested,
    // not in the accessibility tree and not focusable.
    [[nodiscard]] bool exiting() const noexcept {
        return test(kExiting);
    }
    void set_exiting(bool on) noexcept {
        assign(kExiting, on);
    }

    // layout="pop": the node left layout flow at the exit commit and keeps its last bounds until
    // removal. The layout input skips it while set.
    [[nodiscard]] bool out_of_flow() const noexcept {
        return test(kOutOfFlow);
    }
    void set_out_of_flow(bool on) noexcept {
        assign(kOutOfFlow, on);
    }

    // mode="wait": the newly created alternative is hidden until the exiting sibling finishes.
    // The NodeInteractionApi setter also flips `style_hidden`, so paint, hit testing, focus and
    // accessibility treat it as hidden while the flag is set.
    [[nodiscard]] bool wait_hidden() const noexcept {
        return test(kWaitHidden);
    }
    void set_wait_hidden(bool on) noexcept {
        assign(kWaitHidden, on);
    }

    // The host's focus recovery already moved focus out of this exiting subtree at its commit.
    [[nodiscard]] bool focus_handled() const noexcept {
        return test(kFocusHandled);
    }
    void set_focus_handled(bool on) noexcept {
        assign(kFocusHandled, on);
    }

private:
    enum Bit : std::uint8_t {
        kExiting = 1u << 0,
        kOutOfFlow = 1u << 1,
        kWaitHidden = 1u << 2,
        kFocusHandled = 1u << 3,
    };
    [[nodiscard]] bool test(Bit bit) const noexcept {
        return (flags_ & bit) != 0;
    }
    void assign(Bit bit, bool on) noexcept {
        flags_ = static_cast<std::uint8_t>(on ? (flags_ | bit) : (flags_ & ~bit));
    }

    std::uint8_t flags_ = 0;
};

static_assert(sizeof(NodePresence) <= 64, "NodePresence fits one cache-line slot");

} // namespace tessera::ui
