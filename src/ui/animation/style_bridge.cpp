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

// True when the declaration list actually animates something. CSS runs a transition only when
// duration plus delay is positive; a delayed zero-duration one (`visibility 0s 200ms`) switches
// after the delay.
bool has_duration(const std::vector<TransitionSpec>& transitions) {
    return std::any_of(transitions.begin(), transitions.end(), [](const TransitionSpec& spec) {
        return spec.duration + spec.delay > 0.0f;
    });
}

// `display: none` takes a node out of CSS transitions; `visibility: hidden` does not.
bool is_display_none(const style::ComputedStyle& style) {
    const style::StyleValue value = style.find(style::PropertyId::Display);
    return value != nullptr && *value == "none";
}

// True when one of the style's animations is bound to a `view()` timeline (one parse per shared
// style).
bool reads_view_timeline(const style::ComputedStyle& style) {
    const AnimationParseResult parsed = parse_style_animations(style);
    return parsed.ok && std::any_of(parsed.animations.begin(), parsed.animations.end(),
                                    [](const AnimationSpec& spec) {
                                        return spec.timeline_kind == TimelineKind::View;
                                    });
}

} // namespace

void StyleBridge::end_subtree(AnimationRuntime& runtime, const Node& node,
                              StyleBridgeResult& result) {
    if (runtime.empty() && runtime.settled() == 0) {
        return;
    }
    targets_.clear();
    for (const AnimationEntry& entry : runtime.entries()) {
        targets_.push_back(entry.target);
    }
    for (const AnimationEntry& entry : runtime.settled_entries()) {
        targets_.push_back(entry.target);
    }
    std::sort(targets_.begin(), targets_.end());
    // `children()`, not `live_children()`: a parked subtree under a hidden one ends as well.
    const auto walk = [&](const Node& current, const auto& self) -> void {
        if (std::binary_search(targets_.begin(), targets_.end(), current.id())) {
            result.animations_stopped += runtime.stop_target(current.id());
        }
        for (const auto& child : current.children()) {
            self(*child, self);
        }
    };
    walk(node, walk);
}

void StyleBridge::sync_node(AnimationRuntime& runtime, const Node& node, StyleBridgeFn compute,
                            void* context, const std::vector<style::KeyframeBlock>& keyframes,
                            const AnimationCallback& on_complete, std::uint64_t generation,
                            StyleBridgeResult& result, TimelineBinding timelines,
                            ViewTimelineFn resolve_view, void* view_context, bool suppress_presence,
                            StartingStyleFn starting_style, void* starting_context, bool hidden,
                            const ColorInheritance& inherited) {
    // A program-hidden or `display: none` subtree is not animated: what was running in it ends (CSS
    // ends animations and transitions under `display: none`, and showing it starts them anew), and
    // leaving or entering it re-establishes the baseline rather than animating the change. A
    // `visibility: hidden` one is still in CSS's rendered tree, so it keeps its baseline and runs
    // transitions, which is what lets it fade in when it is shown again (issue #1313). Keyframe
    // animations stay off there.
    if (!node.visible()) {
        end_subtree(runtime, node, result);
        return;
    }
    hidden = hidden || node.style_hidden();
    if (node.style_hidden() && is_display_none(compute(context, node))) {
        end_subtree(runtime, node, result);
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

    // Under a color transition the walk keeps a before-change style for every node, so an
    // inherited change can be told apart from the node's own.
    ColorInheritance below{inherited.watched, nullptr};
    std::optional<ColorRun> own_run;
    const bool idle =
        !inherited.watched && !previous_.contains(node.id()) && idle_memo_.hit(node.id(), current);
    if (!idle) {
        const TransitionParseResult parsed = parse_style_transitions(current);
        const bool declares_transition = parsed.ok && has_duration(parsed.transitions);
        const bool transitions = !presence_suppressed && declares_transition;
        const TransitionSpec* const color_spec =
            declares_transition ? find_transition(parsed.transitions, "color") : nullptr;
        below.watched = below.watched || color_spec != nullptr;

        const auto found = previous_.find(node.id());
        if (found == previous_.end()) {
            // First observed style for this node. It is the baseline, not a change, so nothing
            // starts: the initial style never transitions. A snapshot is retained only for a node
            // that declares a transition, so a large static tree does not pay a full
            // `ComputedStyle` per node. A suppressed presence change still establishes the
            // baseline so a later change outside the view transition diffs against this value.
            if (declares_transition || inherited.watched) {
                if (declares_transition && !presence_suppressed && first_render &&
                    starting_style != nullptr) {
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
            const bool color_changed =
                value_changed(found->second.style, current, style::PropertyId::Color);
            if (color_spec == nullptr) {
                if (color_changed &&
                    follow_inherited_color(runtime, node.id(), found->second.style, current,
                                           presence_suppressed ? nullptr : inherited.run, result)) {
                    below.run = inherited.run;
                }
            } else if (color_changed && transitions &&
                       color_spec->duration + color_spec->delay > 0.0f) {
                // Read before the retarget below supersedes what is running.
                ColorRun run{found->second.style.value_text(style::PropertyId::Color),
                             current.value_text(style::PropertyId::Color),
                             displayed_value(runtime, node.id(), "color"), *color_spec};
                if (run.shown.empty()) {
                    run.shown = run.from;
                }
                own_run = std::move(run);
                below.run = &*own_run;
            }
            if (transitions) {
                // Running transitions whose new target is the value on screen: nothing to run.
                std::vector<std::string> arrived;
                // The "from" side: a property with a running transition continues from the value it
                // is displaying; every other property uses its previous computed value. The stored
                // snapshot stays the computed style, so the next diff still compares computed
                // values.
                style::ComputedStyle before = found->second.style;
                // The running entries rather than the declared specs, so a `transition: all`
                // retargets from what is on screen too.
                for (const AnimationEntry& entry : runtime.entries()) {
                    if (entry.target != node.id() || entry.kind != AnimationKind::Transition) {
                        continue;
                    }
                    // Only a property whose computed value changed is retargeted. A running
                    // transition whose target did not move must be left alone: continuing "from
                    // what is shown to the unchanged target" restarts it on every style stage, and
                    // a transition then converges geometrically (about 63 percent of the way after
                    // the first 200 ms of a 200 ms transition, still short of the end after twice
                    // that) instead of finishing.
                    const style::PropertyId id = style::property_id(entry.property);
                    if (id == style::PropertyId::Count ||
                        !value_changed(found->second.style, current, id)) {
                        continue;
                    }
                    const std::string shown = displayed_value(runtime, node.id(), entry.property);
                    if (shown.empty()) {
                        continue;
                    }
                    if (shown == current.value_text(id)) {
                        arrived.push_back(entry.property);
                    } else {
                        before.set(entry.property, shown);
                    }
                }
                for (const std::string& property : arrived) {
                    runtime.stop_target_property(node.id(), property);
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
            if (declares_transition || inherited.watched) {
                // A suppressed presence change has no transition run, but the snapshot must move
                // to the new computed value: the baseline is not dropped by a suppression. The
                // used box moves with it, so the next change measures from this frame's layout.
                found->second.style = current;
                found->second.generation = generation;
                found->second.used = used_box_size(node);
            } else {
                // The transition declaration went away; drop the snapshot so the node stops being
                // tracked until it declares one again, and with it any inherited end value.
                stop_inherited_color(runtime, node.id());
                previous_.erase(found);
            }
        }

        // The animation half of the bridge. `sync_style_animations` is idempotent, so it runs for
        // every rendered node on every style stage and stops the names the current style no longer
        // declares. `animation-name` has an empty registry initial value, so a node without a
        // declaration parses to an empty desired list and this is a no-op in the common case.
        if (!keyframes.empty() && !presence_suppressed && !hidden) {
            TimelineBinding binding = timelines;
            // Only a node whose own animations read a `view()` timeline gets a pair: every pair is
            // synced on every frame, so one per rendered node makes each frame O(nodes * depth).
            if (binding.view.x == nullptr && binding.view.y == nullptr && resolve_view != nullptr &&
                reads_view_timeline(current)) {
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
                  starting_context, hidden, below);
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
        bool hidden = false;
        for (const Node* parent = root->parent(); parent != nullptr; parent = parent->parent()) {
            if (!parent->visible() ||
                (parent->style_hidden() && is_display_none(compute(context, *parent)))) {
                reachable = false;
                break;
            }
            hidden = hidden || parent->style_hidden();
        }
        if (reachable) {
            sync_node(runtime, *root, compute, context, keyframes, on_complete, generation, result,
                      timelines, resolve_view, view_context, suppress_presence, starting_style,
                      starting_context, hidden,
                      {color_watched_above(*root, compute, context), nullptr});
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
    // the rendered tree (removed, `display: none`) is dropped afterwards
    // instead of being diffed against a stale style when it comes back.
    const std::uint64_t generation = ++generation_;
    idle_memo_.begin();
    sync_node(runtime, root, compute, context, keyframes, on_complete, generation, result,
              timelines, resolve_view, view_context, suppress_presence, starting_style,
              starting_context, false, {});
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
