// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/redraw_plan.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/layout/damage_pass.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

#include <cstddef>

namespace tessera::ui::frame {

// What one tick decided: whether the next frame owes style or layout work. `animation` BORROWS
// the pipeline's retained tick result (Campaign Phase 2, P3): the pipeline ticks its CSS and
// spring runtimes into scratch it keeps across frames, so a steady frame allocates nothing for
// its samples, and this pointer names that scratch. It is valid until the same pipeline ticks
// again (or samples its just-started animations), and null when no tick produced it (a
// default-constructed tick, e.g. the settle loop's). Read it during the frame that produced
// it; do not retain it across frames. (Before P3 this member owned the result by value, which
// forced the samples — vector block, declaration buffers and value strings — to be rebuilt
// every frame: the transfer out of the pipeline is what made retention impossible.)
struct FrameTick {
    const animation::AnimationTickResult* animation = nullptr;
    bool needs_style = false;
    bool needs_layout = false;
};

// What finish_frame decided for one frame: the damage, the redraw plan derived from it, and the
// observational stage duration of the derivation itself.
struct FrameRender {
    layout::DamagePassResult damage;
    rendering::RedrawPlan redraw_plan;
    double damage_ms = 0.0; // finish_frame's wall time; observational only (P1 wiring)
    bool full_redraw = false;
    bool should_render = false;
    // Interpolated transform boxes left out of damage because they moved less than
    // `FramePipelineConfig::interpolation_epsilon_px` since they were last painted.
    std::size_t interpolation_suppressed = 0;
    // Glass nodes whose full box was added to damage because accumulated damage intersected their
    // 3 sigma dependency region (docs/specs/glass-v1.md section 7).
    std::size_t glass_dependencies = 0;
    // Filtered nodes whose whole region was added because accumulated damage touched their halo
    // (docs/design/gpu/offscreen-layers.md section 5d).
    std::size_t filter_dependencies = 0;
    // Blended nodes whose whole region was added because accumulated damage touched their box
    // (docs/design/gpu/offscreen-layers.md section 5.2g).
    std::size_t blend_dependencies = 0;
};

// What paint_frame did: the pass's own counters plus its wall time.
struct FramePaint {
    paint::PaintStats stats;
    bool painted = false;
    double paint_ms = 0.0; // this pass's wall time; observational only (P1 wiring)
};

} // namespace tessera::ui::frame
