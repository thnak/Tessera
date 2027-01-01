// SPDX-License-Identifier: MIT
//
// `StyleBridge`'s inherited color (animation-v1 section 1.1). A running transition is a paint
// sample on one node, not a computed value, so a descendant that only inherits `color` would show
// the new value at once. It gets a transition of its own with the ancestor's timing instead: the
// frame then samples and damages it like any other, without restyling anything.

#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/style_bridge.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace tessera::ui::animation {

void StyleBridge::stop_inherited_color(AnimationRuntime& runtime, std::uint64_t target) {
    const auto inherited = [target](const AnimationEntry& entry) {
        return entry.silent && entry.target == target && entry.property == "color";
    };
    const auto& active = runtime.entries();
    const auto& settled = runtime.settled_entries();
    if (std::any_of(active.begin(), active.end(), inherited) ||
        std::any_of(settled.begin(), settled.end(), inherited)) {
        runtime.stop_target_property(target, "color");
    }
}

bool StyleBridge::follow_inherited_color(AnimationRuntime& runtime, std::uint64_t target,
                                         const style::ComputedStyle& before,
                                         const style::ComputedStyle& after, const ColorRun* run,
                                         StyleBridgeResult& result) {
    stop_inherited_color(runtime, target);
    // The style does not say whether a value was inherited, so a node is taken to inherit when its
    // color made exactly the ancestor's change.
    constexpr auto kColor = style::PropertyId::Color;
    if (run == nullptr || before.value_text(kColor) != run->from ||
        after.value_text(kColor) != run->to) {
        return false;
    }
    style::ComputedStyle shown = after;
    shown.set("color", run->shown);
    // Silent: the web fires transition events on the declaring element only.
    const std::vector<AnimationId> ids =
        start_style_transitions(runtime, target, {run->spec}, shown, after, {}, {}, true);
    result.transitions_started += ids.size();
    result.ids.insert(result.ids.end(), ids.begin(), ids.end());
    return true;
}

bool StyleBridge::color_watched_above(const Node& node, StyleBridgeFn compute,
                                      void* context) const {
    for (const Node* parent = node.parent(); parent != nullptr; parent = parent->parent()) {
        // Every node that declares a transition holds a snapshot.
        if (!previous_.contains(parent->id())) {
            continue;
        }
        const TransitionParseResult parsed = parse_style_transitions(compute(context, *parent));
        if (parsed.ok && find_transition(parsed.transitions, "color") != nullptr) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui::animation
