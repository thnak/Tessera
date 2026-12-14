// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/animation_shorthand.hpp"
#include "tessera/ui/animation/runtime.hpp"

#include <cstdint>
#include <string_view>
#include <vector>

namespace tessera::ui::style {
class ComputedStyle;
}

namespace tessera::ui::animation {

const style::KeyframeBlock* find_keyframes(const std::vector<style::KeyframeBlock>& keyframes,
                                           std::string_view name);

// `timelines` is the borrowed per-axis scroll source a `scroll()`-bound spec scrubs against
// (issue #1721 slice 2); the frame pipeline passes its root-scroller pair, an empty pair keeps
// the entry clock-driven. The caller keeps both timelines alive while any started entry lives.
AnimationId start_animation(AnimationRuntime& runtime, std::uint64_t target,
                            const AnimationSpec& spec, const style::KeyframeBlock& keyframes,
                            AnimationCallback on_complete = {},
                            const style::ComputedStyle* underlying = nullptr,
                            ScrollTimelinePair timelines = {});

std::vector<AnimationId> start_animations(AnimationRuntime& runtime, std::uint64_t target,
                                          const std::vector<AnimationSpec>& specs,
                                          const std::vector<style::KeyframeBlock>& keyframes,
                                          AnimationCallback on_complete = {},
                                          const style::ComputedStyle* underlying = nullptr,
                                          ScrollTimelinePair timelines = {});

} // namespace tessera::ui::animation
