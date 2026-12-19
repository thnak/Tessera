// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/paint/paint_sink.hpp"

#include <cstdint>

namespace tessera::ui::figure {

// Optional per-node chart slot (ADR-135): the host installs this so a node with an attached
// chart surface paints it into its box after its media and under its border and label. A plain
// function pointer keeps tessera_flow_figure free of any chart dependency; the callback owns
// clipping to `rect` and the opacity fold, exactly like the image/vector draws beside it.
struct FlowFigureChartPainter {
    using Paint = void (*)(void* user, FlowNodeId node_id, const rendering::rhi::Rect& rect,
                           float opacity, paint::PaintSink& sink);
    Paint paint = nullptr;
    void* user = nullptr;
};

// How the figure's intrinsic size maps into the paint slot (ADR-135 slice 15). `None` is the
// historical 1:1 mapping from the slot origin; `Contain` applies one uniform scale (the
// smaller of the two axis ratios) and centres the scaled figure in the slot, so a figure
// authored at one size still fills a differently sized host box without distorting. Only the
// painter's final mapping changes: labels and cue bubbles were measured at build time for the
// intrinsic size and simply scale with it, and `flow_task_point` stays figure-local.
enum class FlowFigureFit : std::uint8_t { None, Contain };

struct FlowFigurePaintOptions {
    bool paint_text = true;
    bool paint_cues = true;
    bool paint_emphasis = true;
    FlowFigureChartPainter chart{};
    FlowFigureFit fit = FlowFigureFit::None;
    // Hover ring (ADR-135 slice 22): the figure node under the pointer, painted as a static
    // Highlight ring in the theme highlight colour after the timeline emphasis. kNoFlowNode
    // (the default) paints no ring, exactly like a figure without emphasis specs.
    FlowNodeId hover_node = kNoFlowNode;
};

// The figure-local -> slot mapping the painter applies (ADR-135 slice 19): one source of truth
// shared by `paint_flow_figure` and the host's hit testing, so a click resolves through exactly
// the transform that drew the figure. `scale` is 1 under None; `origin` is the slot point the
// figure-local origin maps to.
struct FlowFigureViewTransform {
    rendering::path::PointF origin;
    float scale = 1.0F;

    [[nodiscard]] rendering::path::PointF to_slot(rendering::path::PointF local) const noexcept {
        return {origin.x + local.x * scale, origin.y + local.y * scale};
    }
    [[nodiscard]] rendering::path::PointF to_local(rendering::path::PointF slot) const noexcept {
        if (!(scale > 0.0F)) {
            return slot;
        }
        return {(slot.x - origin.x) / scale, (slot.y - origin.y) / scale};
    }
};

[[nodiscard]] FlowFigureViewTransform
flow_figure_view_transform(const CompiledFlowFigure& figure, const rendering::rhi::Rect& border_box,
                           FlowFigureFit fit) noexcept;

// Paints a compiled figure into `border_box` (the host node's paint slot). Figure-local
// coordinates map 1:1 from the slot origin; the caller owns clipping and z-order. Allocation
// free: edges use the build-time flattened polylines, labels/cues were measured at build.
void paint_flow_figure(const CompiledFlowFigure& figure, const animation::Timeline& timeline,
                       const rendering::rhi::Rect& border_box, float opacity,
                       paint::PaintSink& sink, FlowFigurePaintOptions options = {});

// The sample point of one compiled task at `timeline`'s current time, in figure-local
// coordinates. Single-step tasks sit at their step's node centre.
[[nodiscard]] rendering::path::PointF flow_task_point(const CompiledFlowFigure& figure,
                                                      const CompiledTask& task,
                                                      const animation::Timeline& timeline) noexcept;

// Whole-frame sampled state: every task point, every edge reveal sample, and every cue/emphasis
// window alpha at the timeline's current time. The host fingerprints one figure's state per tick
// and damages the node when the fingerprint changes, so a frame where only a cue fades still
// repaints even while every dot is still.
struct FlowFigureFrameState {
    std::vector<rendering::path::PointF> task_points; // parallel to figure.tasks
    std::vector<double> reveals;                      // track sample per edge
    std::vector<double> cue_alpha;                    // fade() per cue window
    std::vector<double> emphasis_alpha;               // segment() per emphasis window

    [[nodiscard]] bool matches(const FlowFigureFrameState& other) const noexcept;
};

// Samples `timeline`'s current time into a comparable frame state (no allocation beyond the
// vectors themselves).
[[nodiscard]] FlowFigureFrameState
flow_figure_sample_state(const CompiledFlowFigure& figure,
                         const animation::Timeline& timeline) noexcept;

// Whether two sampled frames would paint differently. Named for the host's damage test.
[[nodiscard]] inline bool flow_figure_frame_changed(const FlowFigureFrameState& previous,
                                                    const FlowFigureFrameState& current) noexcept {
    return !previous.matches(current);
}

} // namespace tessera::ui::figure
