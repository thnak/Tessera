// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/transition.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {
class ComputedStyle;
}

namespace tessera::ui::animation {

const TransitionSpec* find_transition(const std::vector<TransitionSpec>& transitions,
                                      std::string_view property);

AnimationId start_transition_values(AnimationRuntime& runtime, std::uint64_t target,
                                    const TransitionSpec& transition, std::string property,
                                    std::string from, std::string to,
                                    AnimationCallback on_complete = {});

AnimationId start_transition(AnimationRuntime& runtime, std::uint64_t target,
                             const TransitionSpec& transition, std::string property, double from,
                             double to, AnimationCallback on_complete = {});

// The used box of one endpoint, from the committed layout (issue #1313). Both boxes are carried
// because a length property's used value is the content box under `box-sizing: content-box` and
// the border box under `border-box`.
struct UsedBoxSize {
    float content_width = 0.0f;
    float content_height = 0.0f;
    float border_width = 0.0f;
    float border_height = 0.0f;
};

// The measured endpoints of a style change, for `interpolate-size: allow-keywords`. `used_sizes`
// false means the caller has no layout measurement (a `@starting-style` entry, a unit test), and an
// intrinsic sizing keyword stays discrete exactly as before. When true, an intrinsic keyword
// endpoint of `width`/`height` resolves to the corresponding used size; `before` is the previous
// rendered layout and `after` the layout of the after-change style this frame.
struct TransitionEndpoints {
    bool used_sizes = false;
    UsedBoxSize before;
    UsedBoxSize after;
};

std::vector<AnimationId> start_style_transitions(AnimationRuntime& runtime, std::uint64_t target,
                                                 const std::vector<TransitionSpec>& transitions,
                                                 const style::ComputedStyle& before,
                                                 const style::ComputedStyle& after,
                                                 AnimationCallback on_complete = {},
                                                 TransitionEndpoints endpoints = {});

} // namespace tessera::ui::animation
