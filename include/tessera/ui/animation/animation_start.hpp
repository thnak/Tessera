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

// The borrowed timeline sources a bound spec resolves through (issue #1721 slices 2-3): the
// per-axis root-scroller pair plus the per-axis view pair for the ONE node being started (the
// axis picks the member, mirroring `scroll()`). A `view()` spec whose member is null stays
// clock-driven (the scene-free caller that never synced a subject). The caller keeps every
// named timeline alive while any started entry lives — the frame pipeline owns them all.
struct TimelineBinding {
    ScrollTimelinePair scroll{};
    ViewTimelinePair view{};

    // A bare root-scroller pair (the slice-2 call shape) binds `scroll()` specs exactly as
    // before; `view()` specs need the `view` member filled per node.
    TimelineBinding() = default;
    TimelineBinding(ScrollTimelinePair pair) noexcept
        : scroll(pair) {}
};

const style::KeyframeBlock* find_keyframes(const std::vector<style::KeyframeBlock>& keyframes,
                                           std::string_view name);

// `timelines` is the borrowed timeline source a bound spec scrubs against (issue #1721 slices
// 2-3); the frame pipeline passes its root-scroller pair plus the node's view timeline, and an
// empty binding keeps the entry clock-driven. The caller keeps every named timeline alive while
// any started entry lives.
AnimationId start_animation(AnimationRuntime& runtime, std::uint64_t target,
                            const AnimationSpec& spec, const style::KeyframeBlock& keyframes,
                            AnimationCallback on_complete = {},
                            const style::ComputedStyle* underlying = nullptr,
                            TimelineBinding timelines = {});

std::vector<AnimationId> start_animations(AnimationRuntime& runtime, std::uint64_t target,
                                          const std::vector<AnimationSpec>& specs,
                                          const std::vector<style::KeyframeBlock>& keyframes,
                                          AnimationCallback on_complete = {},
                                          const style::ComputedStyle* underlying = nullptr,
                                          TimelineBinding timelines = {});

} // namespace tessera::ui::animation
