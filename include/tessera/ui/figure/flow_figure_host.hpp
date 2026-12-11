// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/ui/animation/timeline_player.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/figure/flow_figure_painter.hpp"
#include "tessera/ui/frame/tick_host.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace tessera::ui::figure {

struct FlowFigureHostTick {
    std::size_t advanced = 0;
    std::size_t finished = 0;
    std::size_t damaged = 0;
};

// Hosts compiled FlowFigures as in-pass node content. Visibility is synced from
// `node.rendered()` each tick (that predicate already includes the programmatic gate and CSS
// visibility); a hidden player holds its time. Damage is whole-frame: any task point, edge
// reveal, cue or emphasis change repaints, even while a dot is effectively still.
class FlowFigureHost final : public paint::NodePaintHook, public frame::TickHost {
public:
    FlowFigureHost() = default;
    FlowFigureHost(const FlowFigureHost&) = delete;
    FlowFigureHost& operator=(const FlowFigureHost&) = delete;
    ~FlowFigureHost() override = default;

    bool attach(Node& node, CompiledFlowFigure figure, animation::TimelinePlayer& player);
    void detach(const Node& node);

    // Chart slot (ADR-135): borrows a chart surface into one figure node's box, painted after
    // the node's media and under its border and label. The surface is runtime-owned (it needs a
    // device and a series), so it attaches here rather than living in the compiled spec; the
    // host never owns it and the caller must keep it alive while attached. Re-attaching the same
    // node replaces the surface; an unknown node id or a figure without that node is false.
    bool attach_chart(const Node& node, FlowNodeId node_id, chart::ChartSurface& surface);
    bool detach_chart(const Node& node, FlowNodeId node_id);
    [[nodiscard]] bool has_chart(const Node& node, FlowNodeId node_id) const noexcept;
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    [[nodiscard]] bool animating() const noexcept;

    // frame::TickHost: forward a reduced-motion change to every distinct player and advance by
    // the frame's dt. Repeating the same reduced-motion value forwards nothing.
    void set_reduced_motion(bool enabled) override;
    [[nodiscard]] bool advance(double dt_seconds) override;

    // Scale-to-fit (ADR-135 slice 15): paints the figure uniformly scaled and centred into
    // the node box instead of 1:1. Takes effect on the next paint; false when the node has no
    // attached figure.
    bool set_fit(const Node& node, FlowFigureFit fit);

    // Hit testing (ADR-135 slice 19), mirroring ChartSurfaceHost's input routing: the caller
    // forwards world-space pointer positions and the host maps them through the same fit view
    // transform the painter used. `node_at` resolves the topmost figure node under the point
    // (nodes later in declaration order paint above earlier ones); kNoFlowNode on a miss or an
    // unattached node.
    [[nodiscard]] FlowNodeId node_at(const Node& node,
                                     rendering::path::PointF world_point) const noexcept;
    // Clicking a figure node seeks the player to the earliest moment any task rests at that
    // node (drives a "jump to step" interaction without the host owning pointer plumbing).
    // True when a node was hit and the seek happened (the frame is damaged either way).
    bool click(const Node& node, rendering::path::PointF world_point);
    // Hover (ADR-135 slice 22): forwards a pointer position like click/drag; the hovered figure
    // node (drives the painter's static highlight ring) updates only on change. True when the
    // hover changed. `pointer_leave` clears it; both damage the node on change.
    bool pointer_move(const Node& node, rendering::path::PointF world_point);
    bool pointer_leave(const Node& node);
    [[nodiscard]] FlowNodeId hover_node(const Node& node) const noexcept;
    // Drag scrubbing (ADR-135 slice 20): seeks proportionally to the pointer's figure-local x
    // across the figure width (the usual timeline-scrub mapping). Stateless like `click` — the
    // caller owns the gesture and forwards every move; the host seeks, damages, and re-seeds its
    // frame fingerprint each call. False when unattached or the position cannot be mapped.
    bool drag_to(const Node& node, rendering::path::PointF world_point);

    [[nodiscard]] FlowFigureHostTick tick(double dt);

    void paint_node_content(const Node& node, const rendering::rhi::Rect& border_box, float opacity,
                            paint::PaintSink& sink) const override;

private:
    struct Entry {
        Node* node = nullptr;
        CompiledFlowFigure figure;
        // Borrowed chart surfaces by figure node id, in attach order. A vector keeps paint
        // allocation-free; figure node counts are small.
        std::vector<std::pair<FlowNodeId, chart::ChartSurface*>> charts;
        FlowFigurePaintOptions paint_options{};
        animation::TimelinePlayer* player = nullptr;
        FlowFigureFrameState last_state;
        bool have_last = false;
        // Per-step announcements (ADR-135 slice 21): the resting/travelling step index per
        // task at the last sync (-1 before begin, -2 after finish). Only a change of these
        // keys re-writes aria-valuetext, so the steady state allocates nothing and the aria
        // pair budget (16) is spent on at most two pairs by this host.
        std::vector<std::int32_t> step_keys;
        // Owning storage for the aria-valuetext pair: node aria pairs are BORROWED views
        // (`AriaAttribute` holds string_views), so the string must live here for as long as the
        // entry does — the same discipline as ChartAccessibilityBinding. Detach destroys the
        // entry; owners must not query the node's aria after detaching its figure.
        std::string announcement;
    };

    // Bridge installed on every entry's paint options so the painter (which must not link
    // tessera_chart) can reach the entry's borrowed surfaces. `user` points at the entry.
    static void paint_chart_into(void* user, FlowNodeId node_id, const rendering::rhi::Rect& rect,
                                 float opacity, paint::PaintSink& sink);

    [[nodiscard]] const Entry* find(const Node& node) const noexcept;
    // The painter bridge stores its entry by pointer, and entries_ may move on reallocation or
    // erase, so the stored pointers are re-seated after every structural change.
    void refresh_chart_users() noexcept;
    // Recomputes the resting-step keys at the player's current time and, only when they
    // changed, rewrites the node's aria-valuetext announcement. Called after every state
    // change that can move a step (tick advance, click/drag seek). Allocation happens only on
    // an actual transition, mirroring ChartAccessibilityBinding's sync discipline.
    static void sync_announcement(Entry& entry);
    // World -> figure-local through the entry's current fit view over the node's world bounds.
    [[nodiscard]] static std::optional<rendering::path::PointF>
    to_local(const Entry& entry, rendering::path::PointF world_point) noexcept;
    std::vector<Entry> entries_;
    // Last value pushed by the pipeline; started false to match AnimationRuntime's default.
    bool reduced_motion_ = false;
};

} // namespace tessera::ui::figure
