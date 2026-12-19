// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>

namespace tessera::ui::animation {
namespace {

std::string format_value(double value) {
    char buffer[64] = {};
    std::snprintf(buffer, sizeof(buffer), "%.6g", value);
    return buffer;
}

bool is_keyword(std::string_view value) {
    value = tessera::detail::trim(value);
    return !value.empty() && std::all_of(value.begin(), value.end(), [](char c) {
        return std::isalpha(static_cast<unsigned char>(c)) != 0 || c == '-';
    });
}

bool is_intrinsic_keyword(std::string_view value) {
    value = tessera::detail::trim(value);
    return value == "auto" || value == "content" || value == "min-content" ||
           value == "max-content" || value == "fit-content";
}

// A change CSS calls discrete: the two values cannot be interpolated, so `transition-behavior:
// normal` gives it no transition. Only the unambiguous shapes count, a keyword to another keyword
// that is not a colour pair (`display`, `pointer-events`, `cursor`) and an intrinsic sizing keyword
// to a length (`height: auto` to `100px`, which needs `interpolate-size`, not implemented). A
// value the interpolator merely does not handle yet (a filter list, a multi-value shorthand) is not
// listed here and keeps its old 50 percent flip.
bool is_discrete_change(std::string_view from, std::string_view to) {
    if (tessera::detail::lower(from) == "currentcolor" ||
        tessera::detail::lower(to) == "currentcolor") {
        return false;
    }
    if (is_keyword(from) && is_keyword(to)) {
        return !(style::parse_color(from).ok && style::parse_color(to).ok);
    }
    return (is_intrinsic_keyword(from) && !is_keyword(to)) ||
           (is_intrinsic_keyword(to) && !is_keyword(from));
}

} // namespace

const TransitionSpec* find_transition(const std::vector<TransitionSpec>& transitions,
                                      std::string_view property) {
    const TransitionSpec* exact = nullptr;
    const TransitionSpec* fallback = nullptr;
    for (const TransitionSpec& transition : transitions) {
        if (transition.property == property) {
            exact = &transition;
        } else if (transition.property == "all") {
            fallback = &transition;
        }
    }
    return exact != nullptr ? exact : fallback;
}

AnimationId start_transition_values(AnimationRuntime& runtime, std::uint64_t target,
                                    const TransitionSpec& transition, std::string property,
                                    std::string from, std::string to,
                                    AnimationCallback on_complete) {
    if (from.empty() || to.empty() || transition.duration < 0.0f ||
        !std::isfinite(transition.duration) || !std::isfinite(transition.delay)) {
        return 0;
    }
    if (property.empty()) {
        property = transition.property;
    }

    style::KeyframeBlock keyframes;
    keyframes.name = "transition";
    keyframes.steps.push_back(
        style::KeyframeStep{0.0, {style::Declaration{property, std::move(from), false, 0}}});
    keyframes.steps.push_back(
        style::KeyframeStep{100.0, {style::Declaration{property, std::move(to), false, 0}}});

    KeyframeTiming timing;
    timing.duration = transition.duration;
    timing.delay = transition.delay;
    timing.iterations = 1.0;
    timing.fill = FillMode::Forwards;
    timing.easing = transition.easing;

    AnimationInput input;
    input.target = target;
    input.keyframes = std::move(keyframes);
    input.timing = timing;
    input.on_complete = std::move(on_complete);
    input.property = property;
    input.kind = AnimationKind::Transition;
    runtime.stop_target_property(target, property);
    return runtime.start(std::move(input));
}

AnimationId start_transition(AnimationRuntime& runtime, std::uint64_t target,
                             const TransitionSpec& transition, std::string property, double from,
                             double to, AnimationCallback on_complete) {
    if (!std::isfinite(from) || !std::isfinite(to) || transition.duration < 0.0f ||
        !std::isfinite(transition.duration) || !std::isfinite(transition.delay)) {
        return 0;
    }
    return start_transition_values(runtime, target, transition, std::move(property),
                                   format_value(from), format_value(to), std::move(on_complete));
}

std::vector<AnimationId> start_style_transitions(AnimationRuntime& runtime, std::uint64_t target,
                                                 const std::vector<TransitionSpec>& transitions,
                                                 const style::ComputedStyle& before,
                                                 const style::ComputedStyle& after,
                                                 AnimationCallback on_complete) {
    std::vector<AnimationId> ids;
    // A property that was at its default before and is set now is in after's delta; one reverted
    // to its default is in before's delta. Iterating the two deltas covers every effective change
    // without building the full derived text view of either style (ADR-085 slice 7e).
    std::vector<std::string_view> properties;
    for (const auto& [property, value] : before.raw_delta()) {
        (void)value;
        if (!property.starts_with("--")) {
            properties.push_back(property);
        }
    }
    for (const style::ComputedValue& typed : before.typed_delta()) {
        properties.push_back(property_name(typed.id));
    }
    for (const auto& [property, value] : before.custom_delta()) {
        (void)value;
        properties.push_back(property);
    }
    for (const auto& [property, value] : after.raw_delta()) {
        (void)value;
        if (!property.starts_with("--")) {
            properties.push_back(property);
        }
    }
    for (const style::ComputedValue& typed : after.typed_delta()) {
        properties.push_back(property_name(typed.id));
    }
    for (const auto& [property, value] : after.custom_delta()) {
        (void)value;
        properties.push_back(property);
    }
    std::sort(properties.begin(), properties.end());
    properties.erase(std::unique(properties.begin(), properties.end()), properties.end());
    for (const std::string_view property : properties) {
        const style::PropertyId id = style::property_id(property);
        std::string to;
        std::string from;
        if (id == style::PropertyId::Count) {
            if (!property.starts_with("--")) {
                continue;
            }
            if (const style::StyleValue value = after.find(property); value != nullptr) {
                to.assign(*value);
            }
            if (const style::StyleValue value = before.find(property); value != nullptr) {
                from.assign(*value);
            }
        } else {
            to = after.value_text(id);
            from = before.value_text(id);
        }
        if (from.empty() || to.empty() || from == to) {
            continue;
        }
        const TransitionSpec* transition = find_transition(transitions, property);
        if (transition == nullptr ||
            (!transition->allow_discrete && is_discrete_change(from, to))) {
            continue;
        }
        const AnimationId animation_id = start_transition_values(
            runtime, target, *transition, std::string(property), from, to, on_complete);
        if (animation_id != 0) {
            ids.push_back(animation_id);
        }
    }
    return ids;
}

} // namespace tessera::ui::animation
