// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/style_bridge.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::animation {
namespace {

// The value a running transition on `property` currently displays, or an empty string when nothing
// is running for it. This is the "from" side of an interrupted transition: retargeting a property
// mid-flight continues from what is on screen instead of snapping back to the value the previous
// transition started from (animation-runtime/ section 9).
std::string displayed_value(const AnimationRuntime& runtime, std::uint64_t target,
                            std::string_view property) {
    for (const AnimationEntry& entry : runtime.entries()) {
        if (entry.target != target || entry.property != property) {
            continue;
        }
        const std::vector<style::Declaration> sampled = sample_keyframes(
            entry.keyframes, entry.timing, entry.elapsed, runtime.property_registrations());
        for (const style::Declaration& declaration : sampled) {
            if (declaration.property == property) {
                return declaration.value;
            }
        }
    }
    return {};
}

// True when either style's effective value text differs (views, no per-node string copies).
bool value_changed(const style::ComputedStyle& before, const style::ComputedStyle& after,
                   style::PropertyId id) {
    const style::StyleValue lhs = before.find(id);
    const style::StyleValue rhs = after.find(id);
    if ((lhs == nullptr) != (rhs == nullptr)) {
        return true;
    }
    return lhs != nullptr && *lhs != *rhs;
}

// The node's used box for intrinsic-size interpolation (issue #1313): the content box the layout
// apply step stored plus the border box it just wrote. Read after this frame's layout, so it is the
// after-change used size; the tracked snapshot keeps the previous frame's measurement.
UsedBoxSize used_box_size(const Node& node) {
    const rendering::rhi::Rect& bounds = node.bounds();
    return UsedBoxSize{node.used_content_width(), node.used_content_height(), bounds.width,
                       bounds.height};
}

// True when the declaration list actually animates something. A zero duration completes on the same
// tick, so the new computed value already applies and starting an entry would only leave a settled
// fill behind; CSS gives a zero-duration transition no run either.
bool has_duration(const std::vector<TransitionSpec>& transitions) {
    return std::any_of(transitions.begin(), transitions.end(),
                       [](const TransitionSpec& spec) { return spec.duration > 0.0f; });
}

} // namespace

void StyleBridge::sync_node(AnimationRuntime& runtime, const Node& node, StyleBridgeFn compute,
                            void* context, const std::vector<style::KeyframeBlock>& keyframes,
                            const AnimationCallback& on_complete, std::uint64_t generation,
                            StyleBridgeResult& result, TimelineBinding timelines,
                            ViewTimelineFn resolve_view, void* view_context, bool suppress_presence,
                            StartingStyleFn starting_style, void* starting_context) {
    if (!node.rendered()) {
        // A node outside the rendered tree is not animated: leaving or entering it re-establishes
        // the baseline rather than animating the change, which is what CSS does for `display: none`
        // and matches the paint / hit-test / a11y gate.
        return;
    }
    // A node entering the rendered tree has no before-change style: CSS Transitions 2 uses its
    // starting style (the after-change style with `@starting-style` rules applied in addition) as
    // the "from" side of a transition (issue #1313). A node that was already rendered keeps a real
    // before-change style even when it declared no transition at that time.
    bool first_render = false;
    if (starting_style != nullptr) {
        const auto [entry, inserted] = rendered_.try_emplace(node.id(), generation);
        first_render = inserted;
        if (!inserted) {
            entry->second = generation;
        }
    }

    const style::ComputedStyle& current = compute(context, node);
    ++result.nodes;
    // A presence change made inside a view transition's update function must not also start its
    // :entering/:exiting style transitions or keyframe animations (element-transitions-v1
    // section 7): the view transition draws the change. The node keeps its presentation state.
    const bool presence_suppressed =
        suppress_presence && (has_state(node.pseudo_state(), style::PseudoState::Entering) ||
                              has_state(node.pseudo_state(), style::PseudoState::Exiting));

    const bool idle = !previous_.contains(node.id()) && idle_memo_.hit(node.id(), current);
    if (!idle) {
        const TransitionParseResult parsed = parse_style_transitions(current);
        const bool declares_transition = parsed.ok && has_duration(parsed.transitions);
        const bool transitions = !presence_suppressed && declares_transition;

        const auto found = previous_.find(node.id());
        if (found == previous_.end()) {
            // First observed style for this node. It is the baseline, not a change, so nothing
            // starts: the initial style never transitions. A snapshot is retained only for a node
            // that declares a transition, so a large static tree does not pay a full
            // `ComputedStyle` per node. A suppressed presence change still establishes the
            // baseline so a later change outside the view transition diffs against this value.
            if (declares_transition) {
                if (!presence_suppressed && first_render && starting_style != nullptr) {
                    if (const std::optional<style::ComputedStyle> starting =
                            starting_style(starting_context, node)) {
                        const std::vector<AnimationId> ids =
                            start_style_transitions(runtime, node.id(), parsed.transitions,
                                                    *starting, current, on_complete);
                        result.transitions_started += ids.size();
                        result.ids.insert(result.ids.end(), ids.begin(), ids.end());
                    }
                }
                previous_.emplace(node.id(),
                                  TrackedStyle{current, generation, used_box_size(node)});
            }
        } else {
            if (transitions) {
                // The "from" side: a property with a running transition continues from the value it
                // is displaying; every other property uses its previous computed value. The stored
                // snapshot stays the computed style, so the next diff still compares computed
                // values.
                style::ComputedStyle before = found->second.style;
                for (const TransitionSpec& spec : parsed.transitions) {
                    // Only a property whose computed value changed is retargeted. A running
                    // transition whose target did not move must be left alone: continuing "from
                    // what is shown to the unchanged target" restarts it on every style stage, and
                    // a transition then converges geometrically (about 63 percent of the way after
                    // the first 200 ms of a 200 ms transition, still short of the end after twice
                    // that) instead of finishing.
                    const style::PropertyId id = style::property_id(spec.property);
                    const bool changed = id != style::PropertyId::Count &&
                                         value_changed(found->second.style, current, id);
                    if (!changed) {
                        continue;
                    }
                    const std::string shown = displayed_value(runtime, node.id(), spec.property);
                    if (!shown.empty()) {
                        before.set(spec.property, shown);
                    }
                }
                // The measured endpoints: the snapshot's used box is the before-change style's
                // (the previous frame's layout), the node's is the after-change style's.
                TransitionEndpoints endpoints;
                endpoints.used_sizes = true;
                endpoints.before = found->second.used;
                endpoints.after = used_box_size(node);
                const std::vector<AnimationId> ids =
                    start_style_transitions(runtime, node.id(), parsed.transitions, before, current,
                                            on_complete, endpoints);
                result.transitions_started += ids.size();
                result.ids.insert(result.ids.end(), ids.begin(), ids.end());
            }
            if (declares_transition) {
                // A suppressed presence change has no transition run, but the snapshot must move
                // to the new computed value: the baseline is not dropped by a suppression. The
                // used box moves with it, so the next change measures from this frame's layout.
                found->second.style = current;
                found->second.generation = generation;
                found->second.used = used_box_size(node);
            } else {
                // The transition declaration went away; drop the snapshot so the node stops being
                // tracked until it declares one again.
                previous_.erase(found);
            }
        }

        // The animation half of the bridge. `sync_style_animations` is idempotent, so it runs for
        // every rendered node on every style stage and stops the names the current style no longer
        // declares. `animation-name` has an empty registry initial value, so a node without a
        // declaration parses to an empty desired list and this is a no-op in the common case.
        if (!keyframes.empty() && !presence_suppressed) {
            TimelineBinding binding = timelines;
            if (binding.view.x == nullptr && binding.view.y == nullptr && resolve_view != nullptr) {
                // The per-node owner answers this node's axis pair (creating it on first ask, so
                // the borrowed `ScrollTimeline*` an entry keeps is stable); with no resolver the
                // pair stays null and `view()` specs stay clock-driven.
                binding.view = resolve_view(view_context, node.id());
            }
            const StyleAnimationSync sync =
                sync_style_animations(runtime, node.id(), current, keyframes, on_complete, binding);
            result.animations_started += sync.started;
            result.animations_stopped += sync.stopped;
            result.ids.insert(result.ids.end(), sync.ids.begin(), sync.ids.end());
        }

        if (!transitions && !previous_.contains(node.id())) {
            const auto animation_name = current.keyword_or_raw(style::PropertyId::AnimationName);
            if (animation_name == nullptr || animation_name->empty() || *animation_name == "none") {
                idle_memo_.put(node.id(), current);
            }
        }
    }

    for (const auto& child : node.live_children()) {
        sync_node(runtime, *child, compute, context, keyframes, on_complete, generation, result,
                  timelines, resolve_view, view_context, suppress_presence, starting_style,
                  starting_context);
    }
}

StyleBridgeResult StyleBridge::sync_scoped(AnimationRuntime& runtime,
                                           std::span<const Node* const> roots,
                                           StyleBridgeFn compute, void* context,
                                           const std::vector<style::KeyframeBlock>& keyframes,
                                           AnimationCallback on_complete, TimelineBinding timelines,
                                           ViewTimelineFn resolve_view, void* view_context,
                                           bool suppress_presence, StartingStyleFn starting_style,
                                           void* starting_context) {
    StyleBridgeResult result;
    if (compute == nullptr) {
        return result;
    }
    const std::uint64_t generation = ++generation_;
    idle_memo_.begin();
    for (const Node* root : roots) {
        bool reachable = true;
        for (const Node* parent = root->parent(); parent != nullptr; parent = parent->parent()) {
            if (!parent->rendered()) {
                reachable = false;
                break;
            }
        }
        if (reachable) {
            sync_node(runtime, *root, compute, context, keyframes, on_complete, generation, result,
                      timelines, resolve_view, view_context, suppress_presence, starting_style,
                      starting_context);
        }
    }
    return result;
}

StyleBridgeResult
StyleBridge::sync(AnimationRuntime& runtime, const Node& root, StyleBridgeFn compute, void* context,
                  const std::vector<style::KeyframeBlock>& keyframes, AnimationCallback on_complete,
                  TimelineBinding timelines, ViewTimelineFn resolve_view, void* view_context,
                  bool suppress_presence, StartingStyleFn starting_style, void* starting_context) {
    StyleBridgeResult result;
    if (compute == nullptr) {
        return result;
    }
    // Each snapshot touched by this walk is stamped with the sync's generation, so a node that left
    // the rendered tree (removed, `display: none`, `visibility: hidden`) is dropped afterwards
    // instead of being diffed against a stale style when it comes back.
    const std::uint64_t generation = ++generation_;
    idle_memo_.begin();
    sync_node(runtime, root, compute, context, keyframes, on_complete, generation, result,
              timelines, resolve_view, view_context, suppress_presence, starting_style,
              starting_context);
    idle_memo_.sweep();
    for (auto it = previous_.begin(); it != previous_.end();) {
        if (it->second.generation != generation) {
            it = previous_.erase(it);
        } else {
            ++it;
        }
    }
    if (starting_style != nullptr) {
        for (auto it = rendered_.begin(); it != rendered_.end();) {
            if (it->second != generation) {
                it = rendered_.erase(it);
            } else {
                ++it;
            }
        }
    }
    return result;
}

} // namespace tessera::ui::animation
