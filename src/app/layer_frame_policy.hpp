// SPDX-License-Identifier: MIT

// The frame shape a window iteration chooses once the UI loop's request and the OS-compositor
// layer stack's dirty state are both known (ADR-146 section 4, landing 5 follow-up, issue #1854).
//
// A dirty visible layer is its own frame cause: it never requests a UI repaint and never enters the
// UI damage plan or redraw plan, so a layer-only change presents the layer and leaves the UI target
// (and a persistent frame target's retention) untouched. This is the one implementation both the
// blocking driver (`window_run.cpp`) and the group/external pump (`window_lifecycle.cpp`) use, so
// the two paths cannot disagree. Header-only and allocation-free so a deterministic unit test can
// drive the same decision and present helper with a fake compositor.

#pragma once

#include "tessera/app/window_frame_stats.hpp"
#include "tessera/rendering/frame_graph/frame_graph_diagnostics.hpp"
#include "tessera/runtime/frame_pacer.hpp"
#include "window_layer_registry.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::app::detail {

// What one driver iteration presents. `render_ui` means acquire/paint/present the UI target;
// `present_layers` means present the dirty visible layers (after the UI target when it rendered).
enum class LayerFrameShape : std::uint8_t { Idle, UiOnly, UiThenLayers, LayerOnly };

struct LayerFramePlan {
    LayerFrameShape shape = LayerFrameShape::Idle;
    bool render_ui = false;
    bool present_layers = false;
};

// The design's four idle/damage combinations: nothing dirty presents nothing; a dirty UI alone
// keeps today's behaviour; a dirty layer alone presents one layer and no UI frame; both present the
// UI first and then the layers in the registry's z-order.
[[nodiscard]] constexpr LayerFramePlan plan_layer_frame(bool ui_wanted,
                                                        bool layers_dirty) noexcept {
    LayerFramePlan plan;
    if (ui_wanted) {
        plan.render_ui = true;
        plan.present_layers = layers_dirty;
        plan.shape = layers_dirty ? LayerFrameShape::UiThenLayers : LayerFrameShape::UiOnly;
    } else if (layers_dirty) {
        plan.shape = LayerFrameShape::LayerOnly;
        plan.present_layers = true;
    }
    return plan;
}

// Copies the last frame's graph configuration into the public stats. One implementation for the
// planner's frames and a layer-only frame, so the counters cannot drift between the two.
inline void
copy_frame_graph_sample(const tessera::rendering::frame_graph::FrameGraphDiagnostics& diagnostics,
                        WindowFrameStats& stats) noexcept {
    const auto& graph_frame = diagnostics.last_frame();
    const auto& graph_counters = diagnostics.counters();
    stats.frame_graph_configuration = graph_frame.configuration;
    stats.frame_graph_passes = graph_frame.passes;
    stats.frame_graph_culled = graph_frame.culled;
    stats.frame_graph_transitions = graph_frame.transitions;
    stats.frame_graph_transition_batches = graph_frame.transition_batches;
    stats.frame_graph_transients_created = graph_frame.transients_created;
    stats.frame_graph_transients_reused = graph_frame.transients_reused;
    stats.frame_graph_transients_aliased = graph_frame.transients_aliased;
    stats.frame_graph_cache_hits = graph_counters.plan_cache_hits;
    stats.frame_graph_cache_misses = graph_counters.plan_cache_misses;
    stats.underlay_hook = graph_frame.underlay_hook;
    stats.overlay_hook = graph_frame.overlay_hook;
}

// Presents the dirty visible layers in the seam's deterministic `(z_order, creation sequence)`
// order and records the chosen path in the same per-frame diagnostics sample the frame-graph
// planner reports: a frame whose UI target was skipped carries `kFrameConfigurationLayerOnly`.
// Returns how many layers presented; a settled stack is a no-op.
inline std::size_t
present_layers_for_frame(WindowLayerRegistry& registry,
                         tessera::rendering::frame_graph::FrameGraphDiagnostics& diagnostics,
                         WindowFrameStats& stats, LayerFrameShape shape) {
    const std::size_t presented = registry.present_dirty();
    if (presented == 0) {
        return 0;
    }
    if (shape == LayerFrameShape::LayerOnly) {
        diagnostics.record_layer_only();
        copy_frame_graph_sample(diagnostics, stats);
        ++stats.layer_only_frames;
    }
    stats.layer_presents += static_cast<std::uint32_t>(presented);
    return presented;
}

// Presents the dirty layers for a frame whose UI target did not present, advancing the shared
// pacer in the driver that owns that advance (a single-window caller; a group walk advances it
// once for the whole group) and returning true when a layer presented. Both drivers call this, so
// a layer-only frame has one implementation and one wait rule.
inline bool
present_layer_only_step(WindowLayerRegistry& registry,
                        tessera::rendering::frame_graph::FrameGraphDiagnostics& diagnostics,
                        WindowFrameStats& stats, runtime::FramePacer& pacer, bool advance_pacer,
                        double now_seconds) {
    const std::size_t presented =
        present_layers_for_frame(registry, diagnostics, stats, LayerFrameShape::LayerOnly);
    if (presented == 0) {
        return false;
    }
    if (advance_pacer) {
        pacer.present(now_seconds);
    }
    return true;
}

} // namespace tessera::app::detail
