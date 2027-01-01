// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/animation_range.hpp"
#include "tessera/ui/animation/easing.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"
#include "tessera/ui/animation/view_timeline.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::animation {

enum class PlayState : std::uint8_t {
    Running,
    Paused,
};

// Which timeline family an `animation-timeline` binding names (issue #1721 slices 2-3): `none`
// is unbound (clock-driven), `scroll()` reads the pipeline's root-scroller pair, `view()` reads
// the subject's own per-node timeline (cover progress, narrowed by `animation-range`).
enum class TimelineKind : std::uint8_t { None, Scroll, View };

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
    // The `animation-timeline` binding of issue #1721 slices 2-3 (docs/design/
    // animation-runtime/ section 18): `kind` names the family (`None` is the clock-driven
    // default), `axis` the axis for both bound families — for `scroll()` the axis numbers into
    // the pipeline's root-scroller pair, for `view()` it selects which subject/scrollport
    // extent the per-node producer reads. `timeline_bound` stays the derived unbound test the
    // slice-2 consumers use (`kind != None`). The shorthand never sets any of it (the
    // `animation` shorthand resets the timeline to `none`).
    ScrollAxis timeline_axis = ScrollAxis::Y;
    TimelineKind timeline_kind = TimelineKind::None;
    bool timeline_bound = false;
    // The part of the bound timeline the effect spans; unused while unbound.
    AnimationRange range;
};

struct AnimationParseResult {
    std::vector<AnimationSpec> animations;
    bool ok = true;
};

AnimationParseResult parse_animation_list(std::string_view text);

AnimationParseResult
parse_animation_longhands(std::string_view names, std::string_view durations,
                          std::string_view timing_functions, std::string_view delays,
                          std::string_view iteration_counts, std::string_view directions,
                          std::string_view fill_modes, std::string_view play_states,
                          std::string_view timelines = "", std::string_view ranges = "");

// Applies the `animation-timeline` and `animation-range` lists to already parsed animations.
// Both are longhands the `animation` shorthand does not carry, so a caller applies them on top of
// either form. False when an item does not parse.
bool apply_animation_timelines(std::vector<AnimationSpec>& animations, std::string_view timelines,
                               std::string_view ranges);

// Parses one `animation-timeline` list item of the slices 2-3 subset (issue #1721): `none`,
// `scroll()` (the block axis), `scroll(x)` / `scroll(y)`, `view()` (the block axis), `view(x)` /
// `view(y)`, and the logical spellings `view(block)` == Y / `view(inline)` == X (the engine is
// writing-mode-free, so block/inline map to the physical axes; `scroll(block|inline)` stays
// rejected — its grammar is unchanged by this slice). The out parameters are written only on
// success. Every other timeline form (a named timeline, `timeline-scope`, malformed arguments)
// fails, which invalidates the whole animation list exactly like any other bad longhand value.
// The frame-pipeline binding rule lives in docs/design/animation-runtime/ section 18.
bool parse_animation_timeline(std::string_view text, ScrollAxis& axis, bool& bound,
                              TimelineKind& kind);

} // namespace tessera::ui::animation
