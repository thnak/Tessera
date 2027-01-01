// SPDX-License-Identifier: MIT
//
// Frame-loop host of ChartSurface (issue #1097, docs/specs/chart-line-v1.md section 9): the object
// an app registers its chart surfaces with so it does not call update / paint_chart_surface /
// ChartAccessibilityBinding::sync / restore_chart_surfaces by hand.
//
//   tick(dt)         once per frame, BEFORE FramePipeline::finish_frame: runs update() on the
//                    surfaces whose series changed and marks each such node paint+render dirty, so
//                    damage covers the chart box; re-syncs accessibility on a throttled cadence.
//   paint(sink,plan) the overlay route, after FramePipeline::paint_frame painted the scene (only
//   when
//                    it painted): draws every visible chart into its node's world box,
//                    damage-clipped like the scene, ABOVE later siblings and overlays that cover
//                    the box.
//   in-pass route    host.set_in_pass_paint(true) + FramePipeline::set_node_paint_hook(&host): the
//                    host is a paint::NodePaintHook, so each chart draws in its node's own paint
//                    slot (after its background, inside its clip, before its children) and later
//                    siblings and overlays cover it correctly. The texture quads are recorded into
//                    the paint cache, draw lists and retained layers; tick() marks the node dirty
//                    on every change and after a restore so no record keeps a stale quad or a
//                    replaced texture. paint() then draws nothing (no double draw), issue #1112.
//   notify_recovery  after DeviceRecoveryController::tick() reports recovery: the next tick(dt,
//                    device) recreates every texture (retrying while the device is not Ready).
//
// The host borrows nodes and surfaces; keep each surface alive while attached. A chart attached
// with attach_by_id survives its node being destroyed and rebuilt (route change, conditional
// render): when the scene's shape changes the host re-finds the node from `root`, which must
// outlive the host, and re-binds to a new node with the same element id. While no such node exists
// the chart is dormant (not updated, not painted, not animating). A chart attached with attach()
// has no root: detach() its node before the node is destroyed. Steady state allocates nothing;
// attach, a re-bind and an accessibility sync allocate.
//
// With ChartHostConfig::follow_box_size, tick(dt, device) also re-rasterizes a chart at its node's
// box size after a resize (sparkline, line, area, pie and options charts; other kinds keep their
// raster and stretch). Without it the raster is stretched over the box.

#pragma once

#include "tessera/runtime/device_recovery.hpp"
#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/chart_surface_scene.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::rendering {
struct RedrawPlan;
}

namespace tessera::ui::chart {

struct ChartHostConfig {
    // Minimum seconds between accessibility re-syncs of one chart. A sync allocates and a screen
    // reader should not be re-announced at the frame rate; 0 syncs on every changed tick.
    double a11y_interval_seconds = 0.5;
    // Re-rasterize at the node's box size (rounded to pixels) when it differs from the raster's.
    // Needs the device passed to tick().
    bool follow_box_size = false;
};

// What the host hands the overlay layer for the chart's tooltip: the data to show and where. The
// tooltip surface itself is drawn on OverlayLayer::Tooltip (include/tessera/ui/overlay/overlay.hpp,
// docs/specs/overlays-and-layers-v1.md): the owner opens an overlay anchored at `anchor` and mounts
// the text from `tooltip` (series name, value, colour; text drawing is not done here). `anchor` is
// a 1 px rect in the window's world coordinates.
struct ChartTooltipOverlay {
    bool visible = false;
    rendering::rhi::Rect anchor;
    const ChartTooltip* tooltip = nullptr; // valid until the next input or tick
};

struct ChartHostTick {
    std::size_t updated = 0; // surfaces whose update() changed the texture
    std::size_t failed = 0;  // update() failures (retried next tick)
    std::size_t damaged = 0; // nodes marked paint+render dirty
    std::size_t a11y_synced = 0;
    std::size_t restored = 0;  // textures recreated after a device loss
    std::size_t resized = 0;   // surfaces re-rasterized at a new box size
    std::size_t rebound = 0;   // charts re-bound to a rebuilt node
    std::size_t animating = 0; // surfaces still animating: the loop needs a frame next tick
    std::uint64_t bytes = 0;   // texel bytes uploaded
};

class ChartSurfaceHost final : public paint::NodePaintHook {
public:
    explicit ChartSurfaceHost(ChartHostConfig config = {})
        : config_(config) {}
    ChartSurfaceHost(const ChartSurfaceHost&) = delete;
    ChartSurfaceHost& operator=(const ChartSurfaceHost&) = delete;
    ~ChartSurfaceHost() override = default;

    // Registers `surface` to paint inside `node`; syncs accessibility at once. False for a node
    // already attached or when the node's aria pair cap is hit.
    bool attach(Node& node, ChartSurface& surface, float opacity = 1.0f);
    // Finds the node whose element id (TSX `id`) is `element_id` under `root` and attaches to it,
    // so a component that only reserves a box (LineChart, Sparkline) needs no node pointer. False
    // when no node has the id (or an empty one) or the attach itself fails. True without a second
    // entry when this surface is already attached to that node (a route change re-bound it).
    bool attach_by_id(Node& root, std::string_view element_id, ChartSurface& surface,
                      float opacity = 1.0f);
    // Removes the node's chart (and marks its box dirty so the area repaints). No-op if absent.
    void detach(const Node& node);
    // Attached charts, dormant ones included.
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    // Charts whose node is currently in the tree.
    [[nodiscard]] std::size_t bound() const noexcept;
    // True while any bound surface animates or a painted box no longer matches its raster: request
    // a frame for the next tick, and none when false, so a static chart wakes nothing.
    [[nodiscard]] bool animating() const noexcept;

    // Input routing for an options chart, in the window's world coordinates (the host maps them
    // into the chart's raster pixels through the node's box). They need the surface to have drawn
    // once. True when something visible changed (a tooltip, a hover, a window): the next tick()
    // redraws it. False for a node with no options chart.
    bool pointer_move(const Node& node, float world_x, float world_y);
    bool pointer_leave(const Node& node);
    bool wheel(const Node& node, float world_x, float world_y, double notches);
    bool click(const Node& node, float world_x, float world_y);
    // A drag on the plot: pans a zoomed window, or sweeps the brush selection after
    // interaction()->set_drag_mode(ChartDragMode::Select). True when something visible changed.
    bool drag_begin(const Node& node, float world_x, float world_y);
    bool drag_move(const Node& node, float world_x, float world_y);
    bool drag_end(const Node& node, float world_x, float world_y);
    [[nodiscard]] ChartTooltipOverlay tooltip_overlay(const Node& node) const;

    // `device` is only needed to finish a pending restore; null never restores.
    ChartHostTick tick(double dt, rendering::rhi::Device* device = nullptr);

    // Draws the attached charts; returns the number of quads emitted. A full-redraw (or no) plan
    // paints unclipped, a partial one through a ClippedPaintSink over its scissors.
    std::size_t paint(paint::PaintSink& sink, const rendering::RedrawPlan* plan = nullptr) const;

    // Switches between the overlay route (false, default) and the in-pass route (true); every
    // attached box repaints so the chart is drawn exactly once by whichever route is active.
    void set_in_pass_paint(bool in_pass);
    [[nodiscard]] bool in_pass_paint() const noexcept {
        return in_pass_;
    }
    // NodePaintHook: draws the chart attached to `node` into `border_box`; no-op for any other
    // node, an invisible node, and while the overlay route is active.
    void paint_node_content(const Node& node, const rendering::rhi::Rect& border_box, float opacity,
                            paint::PaintSink& sink) const override;

    // Marks every texture stale. Cheap; call it on any recovered / full_frame_required update.
    void notify_recovery(const runtime::DeviceRecoveryUpdate& update) noexcept {
        if (update.recovered || update.full_frame_required) {
            restore_pending_ = true;
        }
    }
    [[nodiscard]] bool restore_pending() const noexcept {
        return restore_pending_;
    }

private:
    struct Entry {
        Node* node = nullptr; // null while dormant
        std::uint32_t serial = 0;
        Node* root = nullptr; // set by attach_by_id only
        std::string element_id;
        // A box size the surface refused, so it is not retried every tick.
        std::uint32_t refused_width = 0;
        std::uint32_t refused_height = 0;
        ChartSurface* surface = nullptr;
        float opacity = 1.0f;
        bool a11y_dirty = false;
        std::unique_ptr<ChartAccessibilityBinding> binding;
    };

    // The bound entry of `node`; find() also requires an interactive (options) chart.
    [[nodiscard]] const Entry* entry_of(const Node& node) const noexcept;
    [[nodiscard]] const Entry* find(const Node& node) const noexcept;
    // Re-validates every stored node pointer when the scene's shape changed.
    void sync_nodes() const;
    [[nodiscard]] bool box_differs(const Entry& entry, float width, float height) const noexcept;
    [[nodiscard]] static std::optional<rendering::path::PointF>
    to_raster(const Entry& entry, float world_x, float world_y) noexcept;

    ChartHostConfig config_;
    // Mutable: sync_nodes() re-binds from the const paint and query paths.
    mutable std::vector<Entry> entries_;
    mutable std::uint64_t epoch_ = 0;
    mutable std::size_t rebound_ = 0;
    mutable bool resize_pending_ = false;
    double since_a11y_ = 0.0;
    bool restore_pending_ = false;
    bool in_pass_ = false;
};

} // namespace tessera::ui::chart
