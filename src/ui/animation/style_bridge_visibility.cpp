// SPDX-License-Identifier: MIT
//
// The exit half of `visibility` transitions (issue #1313): the style stage hides a node as soon as
// its computed style says so, which would cut a fade-out before its first frame.

#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/style_bridge.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>

namespace tessera::ui::animation {
namespace {

bool is_hidden_value(const style::ComputedStyle& style) {
    const style::StyleValue value = style.find(style::PropertyId::Visibility);
    return value != nullptr && (*value == "hidden" || *value == "collapse");
}

} // namespace

bool StyleBridge::holds_visibility(const AnimationRuntime& runtime, const Node& node,
                                   const style::ComputedStyle& after,
                                   bool suppress_presence) const {
    const auto running = [&runtime](NodeId target) {
        return std::any_of(runtime.entries().begin(), runtime.entries().end(),
                           [target](const AnimationEntry& entry) {
                               return entry.target == target &&
                                      entry.kind == AnimationKind::Transition &&
                                      entry.property == "visibility";
                           });
    };
    for (const Node* current = &node; current != nullptr; current = current->parent()) {
        if (running(current->id())) {
            return true;
        }
    }
    // About to start: only when the sync that follows will start it, or nothing would ever hide
    // the node again.
    if (suppress_presence && (has_state(node.pseudo_state(), style::PseudoState::Entering) ||
                              has_state(node.pseudo_state(), style::PseudoState::Exiting))) {
        return false;
    }
    const auto found = previous_.find(node.id());
    if (found == previous_.end() || is_hidden_value(found->second.style)) {
        return false;
    }
    const TransitionParseResult parsed = parse_style_transitions(after);
    if (!parsed.ok) {
        return false;
    }
    const TransitionSpec* spec = find_transition(parsed.transitions, "visibility");
    return spec != nullptr && spec->duration + spec->delay > 0.0f;
}

} // namespace tessera::ui::animation
