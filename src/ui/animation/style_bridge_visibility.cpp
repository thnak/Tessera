// SPDX-License-Identifier: MIT
//
// The exit half of `visibility` and `display` transitions (issue #1313): the style stage hides a
// node as soon as its computed style says so, which would cut a fade-out before its first frame.

#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/style_bridge.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>

namespace tessera::ui::animation {
namespace {

bool is_hidden_value(const style::ComputedStyle& style, bool display) {
    const style::StyleValue value =
        style.find(display ? style::PropertyId::Display : style::PropertyId::Visibility);
    if (value == nullptr) {
        return false;
    }
    return display ? *value == "none" : *value == "hidden" || *value == "collapse";
}

} // namespace

bool StyleBridge::holds_visibility(const AnimationRuntime& runtime, const Node& node,
                                   const style::ComputedStyle& after,
                                   bool suppress_presence) const {
    const bool display = is_hidden_value(after, true);
    const std::string_view property = display ? "display" : "visibility";
    const auto running = [&runtime, property](NodeId target) {
        return std::any_of(runtime.entries().begin(), runtime.entries().end(),
                           [target, property](const AnimationEntry& entry) {
                               return entry.target == target &&
                                      entry.kind == AnimationKind::Transition &&
                                      entry.property == property;
                           });
    };
    // `visibility` is inherited, so an ancestor's run keeps the node; `display` is not.
    for (const Node* current = &node; current != nullptr;
         current = display ? nullptr : current->parent()) {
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
    if (found == previous_.end() || is_hidden_value(found->second.style, display)) {
        return false;
    }
    const TransitionParseResult parsed = parse_style_transitions(after);
    if (!parsed.ok) {
        return false;
    }
    const TransitionSpec* spec = find_transition(parsed.transitions, property);
    return spec != nullptr && (!display || spec->allow_discrete) &&
           spec->duration + spec->delay > 0.0f;
}

} // namespace tessera::ui::animation
