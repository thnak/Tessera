// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/animation/transition_runtime.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <optional>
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

// The intrinsic sizing keyword `value` names, or nullopt. Bare keywords and the identity form of
// `calc-size(<keyword>, size)` resolve; any other `calc-size()` calculation uses `size` in
// arithmetic this engine cannot evaluate at computed-value time, so it stays uninterpolated.
std::optional<std::string_view> intrinsic_basis(std::string_view value) {
    value = tessera::detail::trim(value);
    if (is_intrinsic_keyword(value)) {
        return value;
    }
    constexpr std::string_view kStart = "calc-size(";
    if (value.size() <= kStart.size() + 1 || !value.starts_with(kStart) || !value.ends_with(')')) {
        return std::nullopt;
    }
    const std::string_view inner = value.substr(kStart.size(), value.size() - kStart.size() - 1);
    const std::size_t comma = inner.find(',');
    if (comma == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view basis = tessera::detail::trim(inner.substr(0, comma));
    const std::string_view calculation = tessera::detail::trim(inner.substr(comma + 1));
    if (is_intrinsic_keyword(basis) && calculation == "size") {
        return basis;
    }
    return std::nullopt;
}

bool has_calc_size(std::string_view value) {
    return tessera::detail::lower(tessera::detail::trim(value)).find("calc-size(") !=
           std::string::npos;
}

// A length this interpolation can add to the used px size: a px value or a bare zero. Percentages
// and font-relative units are left alone (they need the layout context the used size came from, and
// silently mixing them with px would be wrong), so such a pair stays discrete.
bool is_px_length(std::string_view value) {
    value = tessera::detail::trim(value);
    if (value == "0") {
        return true;
    }
    if (value.size() <= 2 || !value.ends_with("px")) {
        return false;
    }
    const std::string number(value.substr(0, value.size() - 2));
    char* end = nullptr;
    const double parsed = std::strtod(number.c_str(), &end);
    return end == number.c_str() + number.size() && std::isfinite(parsed);
}

bool is_border_box(const style::ComputedStyle& style) {
    const style::StyleValue value = style.find(style::PropertyId::BoxSizing);
    return value != nullptr &&
           tessera::detail::lower(tessera::detail::trim(*value)) == "border-box";
}

// `interpolate-size` is inherited; the after-change style carries the effective value.
bool allows_keywords(const style::ComputedStyle& style) {
    const style::StyleValue value = style.find(style::PropertyId::InterpolateSize);
    return value != nullptr &&
           tessera::detail::lower(tessera::detail::trim(*value)) == "allow-keywords";
}

// The used value of `width` (horizontal) or `height` (vertical) for one endpoint: the content box
// under the default `box-sizing: content-box`, the border box under `border-box`.
double used_length(const UsedBoxSize& size, const style::ComputedStyle& style, bool vertical) {
    const bool border = is_border_box(style);
    const float value = vertical ? (border ? size.border_height : size.content_height)
                                 : (border ? size.border_width : size.content_width);
    return value > 0.0f ? static_cast<double>(value) : 0.0;
}

std::string format_length(double value) {
    return format_value(value) + "px";
}

// A change CSS calls discrete: the two values cannot be interpolated, so `transition-behavior:
// normal` gives it no transition. Only the unambiguous shapes count, a keyword to another keyword
// that is not a colour pair (`display`, `pointer-events`, `cursor`) and an intrinsic sizing keyword
// to a length (`height: auto` to `100px`). The latter becomes interpolable when the after-change
// style resolves `interpolate-size` to `allow-keywords` and the caller measured both used boxes,
// which `start_style_transitions` checks before calling this. A value the interpolator merely does
// not handle yet (a filter list, a multi-value shorthand) is not listed here and keeps its old
// 50 percent flip.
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

bool is_modern_color(const style::ComputedStyle& style, style::PropertyId id) {
    const std::optional<style::ComputedValue> typed = style.find_typed(id);
    return typed && typed->unit == style::Unit::ModernColor;
}

// A computed colour prints as `rgb()`, which reads as legacy. When either end was authored in a
// modern syntax, the endpoints are rewritten as `color(srgb ...)` so the sampler blends them in
// oklab (CSS Color 4 section 12).
void keep_modern_colors(std::string& from, std::string& to) {
    const style::ColorParseResult start = style::parse_color(from);
    const style::ColorParseResult end = style::parse_color(to);
    if (!start.ok || !end.ok) {
        return;
    }
    const auto modern = [](const style::ColorRgba& color) {
        char buffer[128] = {};
        std::snprintf(buffer, sizeof(buffer), "color(srgb %.6g %.6g %.6g / %.6g)",
                      static_cast<double>(color.r), static_cast<double>(color.g),
                      static_cast<double>(color.b), static_cast<double>(color.a));
        return std::string(buffer);
    };
    from = modern(start.color);
    to = modern(end.color);
}

} // namespace

struct ShorthandName {
    std::string_view longhand;
    std::array<std::string_view, 3> shorthands; // unused slots are empty
};

// The shorthands an app writes in `transition-property` for the values that interpolate. A table of
// its own: the animation runtime does not depend on the cascade's property registry.
constexpr ShorthandName kShorthandNames[] = {
    {"background-color", {"background"}},
    {"border-top-color", {"border", "border-color", "border-top"}},
    {"border-right-color", {"border", "border-color", "border-right"}},
    {"border-bottom-color", {"border", "border-color", "border-bottom"}},
    {"border-left-color", {"border", "border-color", "border-left"}},
    {"border-top-width", {"border", "border-width", "border-top"}},
    {"border-right-width", {"border", "border-width", "border-right"}},
    {"border-bottom-width", {"border", "border-width", "border-bottom"}},
    {"border-left-width", {"border", "border-width", "border-left"}},
    {"outline-color", {"outline"}},
    {"outline-width", {"outline"}},
    {"margin-top", {"margin"}},
    {"margin-right", {"margin"}},
    {"margin-bottom", {"margin"}},
    {"margin-left", {"margin"}},
    {"padding-top", {"padding"}},
    {"padding-right", {"padding"}},
    {"padding-bottom", {"padding"}},
    {"padding-left", {"padding"}},
};

bool names_property(std::string_view name, std::string_view property) {
    if (name == property) {
        return true;
    }
    for (const ShorthandName& entry : kShorthandNames) {
        if (entry.longhand == property) {
            return !name.empty() && std::find(entry.shorthands.begin(), entry.shorthands.end(),
                                              name) != entry.shorthands.end();
        }
    }
    return false;
}

const TransitionSpec* find_transition(const std::vector<TransitionSpec>& transitions,
                                      std::string_view property) {
    const TransitionSpec* named = nullptr;
    const TransitionSpec* fallback = nullptr;
    for (const TransitionSpec& transition : transitions) {
        if (transition.property == "all") {
            fallback = &transition;
        } else if (names_property(transition.property, property)) {
            named = &transition;
        }
    }
    return named != nullptr ? named : fallback;
}

AnimationId start_transition_values(AnimationRuntime& runtime, std::uint64_t target,
                                    const TransitionSpec& transition, std::string property,
                                    std::string from, std::string to, AnimationCallback on_complete,
                                    bool silent) {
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
    // Both: CSS shows the before-change value for the whole delay, then holds the end value.
    timing.fill = FillMode::Both;
    timing.easing = transition.easing;

    AnimationInput input;
    input.target = target;
    input.keyframes = std::move(keyframes);
    input.timing = timing;
    input.on_complete = std::move(on_complete);
    input.property = property;
    input.kind = AnimationKind::Transition;
    input.silent = silent;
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
                                                 AnimationCallback on_complete,
                                                 TransitionEndpoints endpoints, bool silent) {
    std::vector<AnimationId> ids;
    // The style bridge calls this for every transitioning node each time it is restyled, nearly
    // always with nothing changed. Equal styles cannot start anything, and finding that out
    // property by property formats and compares every value.
    if (before.equals(after)) {
        return ids;
    }
    // `interpolate-size: allow-keywords` lets width/height interpolate against an intrinsic sizing
    // keyword by resolving it to the used box. Only a caller that measured both endpoints (the
    // style bridge, once per style change) can offer that; otherwise the keyword stays discrete.
    const bool keywords = endpoints.used_sizes && allows_keywords(after);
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
        // Intrinsic sizing keyword endpoints (issue #1313). Only `width`/`height` map to the used
        // box we measure; an intrinsic keyword on both sides resolves each end, and a keyword
        // against a px length resolves the keyword end. A percentage or font-relative length other
        // end is left discrete: adding it to a px used value needs the layout context.
        bool resolved_intrinsic = false;
        if (keywords && (property == "width" || property == "height")) {
            const bool vertical = property == "height";
            const std::optional<std::string_view> from_basis = intrinsic_basis(from);
            const std::optional<std::string_view> to_basis = intrinsic_basis(to);
            const bool from_alone = from_basis && is_px_length(to);
            const bool to_alone = to_basis && is_px_length(from);
            if (from_basis && to_basis) {
                from = format_length(used_length(endpoints.before, before, vertical));
                to = format_length(used_length(endpoints.after, after, vertical));
                resolved_intrinsic = true;
            } else if (from_alone) {
                from = format_length(used_length(endpoints.before, before, vertical));
                resolved_intrinsic = true;
            } else if (to_alone) {
                to = format_length(used_length(endpoints.after, after, vertical));
                resolved_intrinsic = true;
            }
            if (resolved_intrinsic && from == to) {
                continue;
            }
        }
        const TransitionSpec* transition = find_transition(transitions, property);
        if (transition == nullptr) {
            continue;
        }
        if (!resolved_intrinsic) {
            // A `calc-size()` whose calculation is not the identity form needs the `size` keyword
            // evaluated at used-value time, which this engine does not model. It applies at once
            // under `normal`; `allow-discrete` still flips it at 50%.
            if (has_calc_size(from) || has_calc_size(to)) {
                if (!transition->allow_discrete) {
                    continue;
                }
            } else if (!transition->allow_discrete && property != "visibility" &&
                       is_discrete_change(from, to)) {
                // `visibility` is exempt: CSS interpolates it (visible for the whole run when
                // either end is), so it needs no `allow-discrete`.
                continue;
            }
        }
        if (id != style::PropertyId::Count &&
            (is_modern_color(before, id) || is_modern_color(after, id))) {
            keep_modern_colors(from, to);
        }
        const AnimationId animation_id = start_transition_values(
            runtime, target, *transition, std::string(property), from, to, on_complete, silent);
        if (animation_id != 0) {
            ids.push_back(animation_id);
        }
    }
    return ids;
}

} // namespace tessera::ui::animation
