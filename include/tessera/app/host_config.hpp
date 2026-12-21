// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/hal/window.hpp"
#include "tessera/runtime/config.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/layout/layout_observer_settle.hpp"
#include "tessera/ui/scene/scroll_physics.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

namespace tessera::diagnostics {
class Logger;
class TraceRecorder;
} // namespace tessera::diagnostics

namespace tessera::app {

// The adaptive-quality policy of one host window, a plain mirror of the runtime-config keys
// (`adaptiveQuality`, `powerPolicy`, `renderScale`, `minRenderScale`, `frameBudgetMs`) in
// docs/specs/runtime-config-v1.md sections 3, 5.6 and 5.7. The decision layer itself lives in the
// runtime library; the host builds it from these fields once, at construction.
//
// `render_scale` is the full-quality scale and `min_render_scale` the floor of the adaptive
// ladder. `target_fps` is the effective present rate used to derive the budget when
// `frame_budget_ms` is 0 (0 = no budget, so nothing is ever observed as slow).
//
// `max_fps` and `refresh_hz` feed the present-cap component (step 3): the cap is the configured
// `max_fps` at step 0 and the next refresh divisor below the previous step's effective rate after
// each downgrade. `max_fps` is a hard ceiling, so the adaptive cap can only lower the rate; a
// `refresh_hz` of 0 (unknown display) leaves the cap at `max_fps` and the pacer on deadlines.
struct AdaptiveQualityPolicy {
    bool adaptive_quality = true;
    PowerPolicy power_policy = PowerPolicy::Adaptive;
    float render_scale = 1.0f;
    float min_render_scale = 0.6f;
    double frame_budget_ms = 0.0;
    double target_fps = 60.0;
    double max_fps = 0.0;
    double refresh_hz = 0.0;

    [[nodiscard]] bool operator==(const AdaptiveQualityPolicy&) const = default;
};

// Size and pacing knobs for one window host. Logical width/height are the window's client area in
// CSS pixels; `dpi_scale` converts them to the physical damage target. The root node is sized from
// `width`/`height` through host-owned inline style, so the stylesheet cannot resize the window.
struct HostConfig {
    float width = 800.0f;
    float height = 600.0f;
    float dpi_scale = 1.0f;
    std::size_t damage_max_rects = 8;
    // Layout text measurement. Null keeps the layout engine's deterministic stub (the goldens'
    // behaviour); a real app passes a measurer backed by the loaded font stack.
    std::shared_ptr<const ui::text::TextMeasurer> text_measurer;
    // The user's reduced-motion preference (the driver reads it from the OS). Animations snap to
    // their end value instead of moving; it applies to CSS animations, transitions and the
    // generated components' animated values.
    bool reduced_motion = false;
    // The OS appearance the host starts with (issue #187): the color scheme and reduced-motion
    // preferences the platform reported at window creation. The color scheme selects the `@media
    // (prefers-color-scheme: ...)` rules the stylesheet is resolved against, and the motion flag is
    // the initial `reduced_motion` above (a caller that sets `reduced_motion` explicitly keeps it:
    // the flag here only fills the media context and is not a second source of truth for motion).
    hal::AppearancePreference appearance{};
    ui::frame::FramePipelineConfig pipeline{};
    // Adaptive quality (docs/design/performance.md section 6). The defaults match
    // RuntimeConfig{}, so a host that never configures it behaves exactly like one that does.
    AdaptiveQualityPolicy adaptive_quality{};
    // Same-tick settle rounds for layout observation (ADR-041, `layoutObservationMaxRounds` in
    // docs/specs/runtime-config-v1.md section 3). 1 means next-tick delivery; the range is 1..16
    // and an out-of-range value clamps. It only costs anything when the stylesheet has `@container`
    // rules or a component observes its size.
    std::uint32_t layout_observation_max_rounds = 4;
    // ADR-139 presence caps (docs/specs/runtime-config-v1.md section 3): the longest exit before
    // forced removal and the exiting nodes kept per presence. The defaults match RuntimeConfig{}.
    std::uint32_t presence_exit_timeout_ms = 1000;
    std::uint32_t presence_max_exiting = 32;
    // Shared elements (named groups) per view transition (element-transitions-v1 section 9).
    std::uint32_t view_transition_max_shared_elements = 8;
    // viewTransitionMaxMb: the root pair and group snapshot budget together.
    std::uint32_t view_transition_max_mb = 64;
    // Simulation time for view transitions. Null integrates the per-frame dt; a window test or a
    // recording injects a clock so progress does not depend on frame pacing.
    runtime::Clock* view_transition_clock = nullptr;
    // `layout-animation: size` relayout budget per tick (element-transitions-v1 section 3.7); 0
    // turns size animation off. The default matches RuntimeConfig{}.
    std::uint32_t layout_animation_max_nodes = 64;
    // Low power keeps `layout-animation: position` and drops `size` (element-transitions-v1
    // section 6). A driver calls AppHost::set_low_power / WindowHost::set_low_power when its
    // platform reports low power; no OS power-state producer exists yet.
    bool low_power = false;
    // Battery-saver/animation skip: presence transitions complete instantly instead of waiting for
    // animations (element-transitions-v1 section 6). Power-save sets it from the runtime config.
    bool skip_animations = false;
    // Scroll physics profile (scroll-and-gestures-v1 section 3, issue #1861). A host built
    // directly keeps the neutral Default profile so goldens and headless tests are platform
    // independent; the window driver selects `current_scroll_platform()`. A value in
    // `scroll_physics` is the app override and wins over the platform selection.
    ui::ScrollPlatform scroll_platform = ui::ScrollPlatform::Default;
    std::optional<ui::ScrollPhysicsProfile> scroll_physics;
    // Borrowed runtime diagnostic sink; null drops diagnostics.
    diagnostics::Logger* logger = nullptr;
    // Borrowed built-in tracer; null (or stopped) records no span on the frame path.
    diagnostics::TraceRecorder* trace = nullptr;
};

} // namespace tessera::app
