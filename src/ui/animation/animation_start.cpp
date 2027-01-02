// SPDX-License-Identifier: MIT

#include "tessera/ui/animation/animation_start.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace tessera::ui::animation {

const style::KeyframeBlock* find_keyframes(const std::vector<style::KeyframeBlock>& keyframes,
                                           std::string_view name) {
    if (name.empty()) {
        return nullptr;
    }
    const style::KeyframeBlock* found = nullptr;
    for (const style::KeyframeBlock& block : keyframes) {
        if (block.name == name) {
            found = &block;
        }
    }
    return found;
}

namespace {

// The value an element has when it is not animating `property`: its computed value, else the
// initial value of the properties whose initial is not in the style.
std::string underlying_value(const style::ComputedStyle& style, std::string_view property) {
    if (const auto found = style.find(property); found != nullptr) {
        return std::string(*found);
    }
    if (property == "opacity") {
        return "1";
    }
    if (property == "transform" || property == "translate" || property == "rotate" ||
        property == "scale") {
        return "none";
    }
    return {};
}

bool declares(const style::KeyframeStep& step, std::string_view property) {
    return std::any_of(step.declarations.begin(), step.declarations.end(),
                       [&](const style::Declaration& held) { return held.property == property; });
}

// CSS Animations 1 section 3: a property with no 0% or 100% keyframe starts or ends at the
// element's own value. Without this the sampler would hold the one authored value for good.
void complete_endpoints(style::KeyframeBlock& keyframes, const style::ComputedStyle& underlying) {
    std::vector<std::string> properties;
    for (const style::KeyframeStep& step : keyframes.steps) {
        for (const style::Declaration& declaration : step.declarations) {
            if (std::find(properties.begin(), properties.end(), declaration.property) ==
                properties.end()) {
                properties.push_back(declaration.property);
            }
        }
    }
    for (const double offset : {0.0, 100.0}) {
        for (const std::string& property : properties) {
            const bool present =
                std::any_of(keyframes.steps.begin(), keyframes.steps.end(),
                            [&](const style::KeyframeStep& step) {
                                return step.offset == offset && declares(step, property);
                            });
            std::string value = present ? std::string() : underlying_value(underlying, property);
            if (value.empty()) {
                continue;
            }
            auto at = std::find_if(
                keyframes.steps.begin(), keyframes.steps.end(),
                [offset](const style::KeyframeStep& step) { return step.offset == offset; });
            if (at == keyframes.steps.end()) {
                at = keyframes.steps.insert(offset == 0.0 ? keyframes.steps.begin()
                                                          : keyframes.steps.end(),
                                            style::KeyframeStep{offset, {}});
            }
            at->declarations.push_back(style::Declaration{property, std::move(value), false, 0});
        }
    }
}

} // namespace

AnimationId start_animation(AnimationRuntime& runtime, std::uint64_t target,
                            const AnimationSpec& spec, const style::KeyframeBlock& keyframes,
                            AnimationCallback on_complete, const style::ComputedStyle* underlying,
                            TimelineBinding timelines) {
    if (spec.name.empty() || spec.name == "none" || keyframes.steps.empty() ||
        !std::isfinite(spec.duration) || spec.duration < 0.0f || !std::isfinite(spec.delay) ||
        std::isnan(spec.iterations) || spec.iterations <= 0.0) {
        return 0;
    }
    if (!keyframes.name.empty() && keyframes.name != spec.name) {
        return 0;
    }

    KeyframeTiming timing;
    timing.duration = spec.duration;
    timing.delay = spec.delay;
    timing.iterations = spec.iterations;
    timing.direction = spec.direction;
    timing.fill = spec.fill;
    timing.easing = spec.easing;
    timing.composition = spec.composition;

    AnimationInput input;
    input.range = spec.range;
    input.view_range = spec.timeline_kind == TimelineKind::View;
    input.target = target;
    input.keyframes = keyframes;
    if (underlying != nullptr) {
        complete_endpoints(input.keyframes, *underlying);
    }
    input.timing = timing;
    input.on_complete = std::move(on_complete);
    input.paused = spec.play_state == PlayState::Paused;
    // The timeline binding (issue #1721 slices 2-3): a `scroll(<axis>)` spec borrows the pair
    // member for its axis, a `view(<axis>)` spec borrows the node's view timeline (its wrapped
    // `ScrollTimeline`); an unbound spec (or an empty member) stays clock-driven.
    if (spec.timeline_kind == TimelineKind::Scroll) {
        input.timeline = timeline_for_axis(timelines.scroll, spec.timeline_axis);
    } else if (spec.timeline_kind == TimelineKind::View) {
        if (const ViewTimeline* view = view_for_axis(timelines.view, spec.timeline_axis)) {
            input.timeline = view->timeline();
        }
    }
    // A scrubbed animation with no duration spans its whole range (CSS `duration: auto`, the form
    // `animation: name linear both`); the scrub maps progress onto the duration, so any non-zero
    // value gives that.
    if (input.timeline != nullptr && input.timing.duration == 0.0) {
        input.timing.duration = 1.0;
    }
    if (spec.composition != Composition::Replace && underlying != nullptr) {
        // The underlying values at start: what an `add` or `accumulate` effect composes onto when
        // no earlier animation of the same property is running. The computed style is the
        // un-animated one, so this is the value CSS calls the underlying value.
        for (const style::KeyframeStep& step : input.keyframes.steps) {
            for (const style::Declaration& declaration : step.declarations) {
                const auto found = underlying->find(declaration.property);
                if (found != nullptr && std::none_of(input.base.begin(), input.base.end(),
                                                     [&](const style::Declaration& held) {
                                                         return held.property ==
                                                                declaration.property;
                                                     })) {
                    input.base.push_back(
                        style::Declaration{declaration.property, std::string(*found), false, 0});
                }
            }
        }
    }
    return runtime.start(std::move(input));
}

std::vector<AnimationId> start_animations(AnimationRuntime& runtime, std::uint64_t target,
                                          const std::vector<AnimationSpec>& specs,
                                          const std::vector<style::KeyframeBlock>& keyframes,
                                          AnimationCallback on_complete,
                                          const style::ComputedStyle* underlying,
                                          TimelineBinding timelines) {
    std::vector<AnimationId> ids;
    for (const AnimationSpec& spec : specs) {
        const style::KeyframeBlock* block = find_keyframes(keyframes, spec.name);
        if (block == nullptr) {
            continue;
        }
        const AnimationId id =
            start_animation(runtime, target, spec, *block, on_complete, underlying, timelines);
        if (id != 0) {
            ids.push_back(id);
        }
    }
    return ids;
}

} // namespace tessera::ui::animation
