// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/easing.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::animation {

enum class PlayState : std::uint8_t {
    Running,
    Paused,
};

struct AnimationSpec {
    std::string name = "none";
    float duration = 0.0f;
    float delay = 0.0f;
    double iterations = 1.0;
    Direction direction = Direction::Normal;
    FillMode fill = FillMode::None;
    PlayState play_state = PlayState::Running;
    Composition composition = Composition::Replace;
    Easing easing = Easing{EasingKind::CubicBezier, 0.25f, 0.1f, 0.25f, 1.0f};
    // The `animation-timeline` binding of issue #1721 slice 2: `scroll(<axis>)` names the axis of
    // the frame pipeline's root-scroller timeline this spec scrubs against (docs/design/
    // animation-runtime.md section 18). Unbound (`false`) is `none`, the clock-driven default.
    // The shorthand never sets it (the `animation` shorthand resets the timeline to `none`).
    ScrollAxis timeline_axis = ScrollAxis::Y;
    bool timeline_bound = false;
};

struct AnimationParseResult {
    std::vector<AnimationSpec> animations;
    bool ok = true;
};

AnimationParseResult parse_animation_list(std::string_view text);

AnimationParseResult parse_animation_longhands(
    std::string_view names, std::string_view durations, std::string_view timing_functions,
    std::string_view delays, std::string_view iteration_counts, std::string_view directions,
    std::string_view fill_modes, std::string_view play_states, std::string_view timelines = "");

// Parses one `animation-timeline` list item of the slice-2 subset (issue #1721): `none`, `scroll()`
// (the block axis), `scroll(x)` or `scroll(y)`. The scroll axis is written to the out parameters
// only on success. `block`/`inline` and every other timeline form (`view()`, a named timeline)
// are unsupported in this subset and fail, which invalidates the whole animation list exactly like
// any other bad longhand value. The frame-pipeline binding rule lives in docs/design/
// animation-runtime.md section 18.
bool parse_animation_timeline(std::string_view text, ScrollAxis& axis, bool& bound);

} // namespace tessera::ui::animation
