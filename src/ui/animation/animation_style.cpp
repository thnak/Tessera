// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/composition.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace tessera::ui::animation {
namespace {

AnimationParseResult parse_animations_uncached(const style::ComputedStyle& style);
TransitionParseResult parse_transitions_uncached(const style::ComputedStyle& style);

// The canonical value text of one property, or empty when the style leaves it at an empty initial.
// Reads one property without building the full derived text delta.
std::string value(const style::ComputedStyle& style, const char* property) {
    const style::PropertyId id = style::property_id(property);
    return id == style::PropertyId::Count ? std::string{} : style.value_text(id);
}

// True when the style's own delta declares `id`, even with an empty value (an explicit
// `animation-name: ""` still shadows the shorthand). Registry defaults live outside the delta.
bool declared(const style::ComputedStyle& style, style::PropertyId id) {
    if (id == style::PropertyId::Count) {
        return false;
    }
    const std::string_view name = style::property_name(id);
    for (const auto& entry : style.raw_delta()) {
        if (entry.first == name) {
            return true;
        }
    }
    for (const style::ComputedValue& entry : style.typed_delta()) {
        if (entry.id == id) {
            return true;
        }
    }
    return false;
}

} // namespace

AnimationParseResult parse_style_animations(const style::ComputedStyle& style) {
    // One parse per shared style (the Transitions precedent): a tree of thousands of nodes shares
    // a handful of styles, and the style bridge asks on every style stage. `build` must depend on
    // the style's effective content only, which this parse does.
    return style.derived<AnimationParseResult>(
        style::ComputedStyle::DerivedSlot::Animations,
        [](const style::ComputedStyle& source) { return parse_animations_uncached(source); });
}

namespace {
AnimationParseResult parse_animations_uncached(const style::ComputedStyle& style) {
    AnimationParseResult result;
    const std::string names = value(style, "animation-name");
    if (!names.empty() || declared(style, style::PropertyId::AnimationName)) {
        result = parse_animation_longhands(
            names, value(style, "animation-duration"), value(style, "animation-timing-function"),
            value(style, "animation-delay"), value(style, "animation-iteration-count"),
            value(style, "animation-direction"), value(style, "animation-fill-mode"),
            value(style, "animation-play-state"), value(style, "animation-timeline"),
            value(style, "animation-range"));
    } else {
        const std::string shorthand = value(style, "animation");
        if (shorthand.empty()) {
            return {};
        }
        result = parse_animation_list(shorthand);
        // The shorthand carries no timeline or range, so the longhands apply on top: the usual CSS
        // is `animation: …; animation-timeline: …`. Declaration order is not tracked here, so a
        // longhand written before the shorthand also applies (CSS would reset it).
        if (result.ok &&
            !apply_animation_timelines(result.animations, value(style, "animation-timeline"),
                                       value(style, "animation-range"))) {
            result = AnimationParseResult{{}, false};
        }
    }
    // `animation-composition` is not part of the shorthand parse; the list applies on top.
    const std::string composition = value(style, "animation-composition");
    if (!composition.empty() && !apply_animation_compositions(result.animations, composition)) {
        result.ok = false;
    }
    return result;
}
} // namespace

TransitionParseResult parse_style_transitions(const style::ComputedStyle& style) {
    // The parse is pure in the style, and a tree of thousands of nodes shares a handful of styles,
    // so it runs once per shared style.
    return style.derived<TransitionParseResult>(
        style::ComputedStyle::DerivedSlot::Transitions,
        [](const style::ComputedStyle& source) { return parse_transitions_uncached(source); });
}

namespace {
TransitionParseResult parse_transitions_uncached(const style::ComputedStyle& style) {
    // The longhands win when `transition-property` is present, matching CSS and
    // `parse_style_animations`: a stylesheet that sets both forms keeps the longhands
    // authoritative.
    TransitionParseResult result;
    const std::string properties = value(style, "transition-property");
    if (!properties.empty() || declared(style, style::PropertyId::TransitionProperty)) {
        result = parse_transition_longhands(properties, value(style, "transition-duration"),
                                            value(style, "transition-delay"),
                                            value(style, "transition-timing-function"));
    } else {
        const std::string shorthand = value(style, "transition");
        if (shorthand.empty()) {
            return {};
        }
        result = parse_transition_list(shorthand);
    }
    // The longhand wins over a `allow-discrete` word in the shorthand, as a later declaration
    // would in CSS (the usual form is `transition: display 1s; transition-behavior:
    // allow-discrete`).
    const std::string behavior = value(style, "transition-behavior");
    if (!behavior.empty() && !apply_transition_behaviors(result.transitions, behavior)) {
        result.ok = false;
    }
    return result;
}
} // namespace

std::vector<AnimationId> start_style_animations(AnimationRuntime& runtime, std::uint64_t target,
                                                const style::ComputedStyle& style,
                                                const std::vector<style::KeyframeBlock>& keyframes,
                                                AnimationCallback on_complete,
                                                TimelineBinding timelines) {
    const AnimationParseResult parsed = parse_style_animations(style);
    if (!parsed.ok) {
        return {};
    }
    return start_animations(runtime, target, parsed.animations, keyframes, std::move(on_complete),
                            &style, timelines);
}

std::vector<AnimationId> ensure_style_animations(AnimationRuntime& runtime, std::uint64_t target,
                                                 const style::ComputedStyle& style,
                                                 const std::vector<style::KeyframeBlock>& keyframes,
                                                 AnimationCallback on_complete,
                                                 TimelineBinding timelines) {
    const AnimationParseResult parsed = parse_style_animations(style);
    if (!parsed.ok) {
        return {};
    }
    std::vector<AnimationId> ids;
    for (const AnimationSpec& spec : parsed.animations) {
        if (spec.name.empty() || spec.name == "none") {
            continue;
        }
        const AnimationNameState state = runtime.target_name_state(target, spec.name);
        if (state.active > 0) {
            // The timeline rebind rule (issue #1721 slice 2): a running entry whose timeline
            // binding no longer matches the spec (bound vs unbound, a different axis, or a
            // different timeline object) is stopped and started fresh, so the new run samples
            // from the new source on the next tick instead of silently keeping the old one. The
            // stop lands before the start below, and `sync_style_animations` counts it through the
            // active-count delta it already reports.
            const AnimationEntry* running = nullptr;
            for (const AnimationEntry& entry : runtime.entries()) {
                if (entry.target == target && entry.keyframes.name == spec.name) {
                    running = &entry;
                    break;
                }
            }
            const ScrollTimeline* expected_timeline = nullptr;
            if (spec.timeline_kind == TimelineKind::Scroll) {
                expected_timeline = timeline_for_axis(timelines.scroll, spec.timeline_axis);
            } else if (spec.timeline_kind == TimelineKind::View) {
                if (const ViewTimeline* view = view_for_axis(timelines.view, spec.timeline_axis)) {
                    expected_timeline = view->timeline();
                }
            }
            const bool timeline_matches =
                running != nullptr && running->timeline == expected_timeline &&
                (expected_timeline == nullptr || running->range == spec.range);
            if (running != nullptr && !timeline_matches) {
                (void)runtime.stop(running->id);
            } else {
                if (spec.play_state == PlayState::Paused) {
                    (void)runtime.pause_target_name(target, spec.name);
                } else {
                    (void)runtime.resume_target_name(target, spec.name);
                }
                if (running != nullptr) {
                    ids.push_back(running->id);
                }
                continue;
            }
        }
        if (state.active == 0 && state.settled > 0) {
            continue;
        }
        const style::KeyframeBlock* block = find_keyframes(keyframes, spec.name);
        if (block == nullptr) {
            continue;
        }
        const AnimationId id =
            start_animation(runtime, target, spec, *block, on_complete, &style, timelines);
        if (id != 0) {
            ids.push_back(id);
        }
    }
    return ids;
}

std::size_t apply_style_play_state(AnimationRuntime& runtime, std::uint64_t target,
                                   const style::ComputedStyle& style) {
    const AnimationParseResult parsed = parse_style_animations(style);
    if (!parsed.ok) {
        return 0;
    }
    std::size_t changed = 0;
    for (const AnimationEntry& entry : runtime.entries()) {
        if (entry.target != target || entry.kind != AnimationKind::Animation ||
            entry.keyframes.name.empty()) {
            continue;
        }
        const AnimationSpec* matched = nullptr;
        for (const AnimationSpec& spec : parsed.animations) {
            if (spec.name == entry.keyframes.name) {
                matched = &spec;
                break;
            }
        }
        if (matched == nullptr) {
            continue;
        }
        const bool paused = matched->play_state == PlayState::Paused;
        if (paused == entry.paused) {
            continue;
        }
        if (paused) {
            (void)runtime.pause(entry.id);
        } else {
            (void)runtime.resume(entry.id);
        }
        ++changed;
    }
    return changed;
}

StyleAnimationSync sync_style_animations(AnimationRuntime& runtime, std::uint64_t target,
                                         const style::ComputedStyle& style,
                                         const std::vector<style::KeyframeBlock>& keyframes,
                                         AnimationCallback on_complete, TimelineBinding timelines) {
    StyleAnimationSync result;
    const AnimationParseResult parsed = parse_style_animations(style);
    if (!parsed.ok) {
        return result;
    }
    result.ok = true;

    std::vector<std::string> desired;
    for (const AnimationSpec& spec : parsed.animations) {
        if (!spec.name.empty() && spec.name != "none") {
            desired.push_back(spec.name);
        }
    }
    const auto wanted = [&](const std::string& name) {
        return std::find(desired.begin(), desired.end(), name) != desired.end();
    };

    std::vector<AnimationId> obsolete;
    for (const AnimationEntry& entry : runtime.entries()) {
        if (entry.target == target && entry.kind == AnimationKind::Animation &&
            !entry.keyframes.name.empty() && !wanted(entry.keyframes.name)) {
            obsolete.push_back(entry.id);
        }
    }
    for (const AnimationId id : obsolete) {
        if (runtime.stop(id)) {
            ++result.stopped;
        }
    }

    obsolete.clear();
    for (const AnimationEntry& entry : runtime.settled_entries()) {
        if (entry.target == target && entry.kind == AnimationKind::Animation &&
            !entry.keyframes.name.empty() && !wanted(entry.keyframes.name)) {
            obsolete.push_back(entry.id);
        }
    }
    for (const AnimationId id : obsolete) {
        if (runtime.stop(id)) {
            ++result.stopped;
        }
    }

    const std::size_t before = runtime.active();
    result.ids = ensure_style_animations(runtime, target, style, keyframes, on_complete, timelines);
    result.started = runtime.active() - before;
    return result;
}

} // namespace tessera::ui::animation
