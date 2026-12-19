// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/animation/motion_path.hpp"
#include "tessera/ui/animation/timeline_player.hpp"
#include "tessera/ui/frame/tick_host.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace tessera::ui::animation {

// What one host tick did across its attached figures.
struct MotionFigureHostTick {
    std::size_t advanced = 0; // figures whose player time moved this tick
    std::size_t finished = 0; // figures that reached their end on this tick
    std::size_t damaged = 0;  // nodes marked Paint|Render dirty
};

// Hosts animated figures (a TimelinePlayer + MotionPath pair) as in-pass node content. The host
// is a paint::NodePaintHook: register it with the frame pipeline (or PaintContext) and each
// figure draws its route in its node's slot — after the node's background, before its children
// — so z-order, clipping and the paint cache treat it like ordinary content.
//
// tick(dt) is called once per frame before finish_frame. It syncs every player's visibility
// from its node (`node.rendered()`, which already includes the programmatic gate and CSS
// visibility), advances visible players,
// and marks a node Paint|Render dirty only when its sampled position actually changed, so a
// settled figure costs nothing and a paused one requests no frames. The host borrows nodes and
// players: detach a node before it leaves the tree, and keep players alive while attached.
// The route is a value owned by each entry; tick itself allocates nothing, while paint builds
// the revealed prefix polyline for that frame.
class MotionFigureHost final : public paint::NodePaintHook, public frame::TickHost {
public:
    // One figure's route plus the style it paints with. Colors are straight-alpha; the host
    // multiplies them by the node's effective opacity at paint time.
    struct Figure {
        MotionPath path;
        TrackId track = kNoTrack;
        MotionSpeed speed = MotionSpeed::track();
        rendering::rhi::Color route_color{0.25F, 0.4F, 0.6F, 1.0F};
        rendering::rhi::Color next_color{0.75F, 0.8F, 0.85F, 1.0F};
        rendering::rhi::Color dot_color{1.0F, 1.0F, 1.0F, 1.0F};
        float stroke_width = 3.0F;
        float dot_radius = 5.0F;
    };

    MotionFigureHost() = default;
    MotionFigureHost(const MotionFigureHost&) = delete;
    MotionFigureHost& operator=(const MotionFigureHost&) = delete;
    ~MotionFigureHost() override = default;

    // Registers `figure` to paint inside `node`, owned by `player`. False when the node is
    // already attached. Marks the node dirty so the first frame paints the figure.
    bool attach(Node& node, Figure figure, TimelinePlayer& player);
    // Registers every figure in `figures` to paint inside `node`, in attach order, all owned by
    // `player`, and returns how many were attached. Returns 0 and attaches nothing when the node
    // already has any figure or `figures` is empty; detach the node first to replace its figures.
    // Marks the node dirty once so the first frame paints them all.
    std::size_t attach_many(Node& node, std::vector<Figure> figures, TimelinePlayer& player);
    // Removes every figure attached to the node and marks its box dirty once so the area
    // repaints. No-op if absent.
    void detach(const Node& node);
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    // True while any attached player is still playing: the caller requests a frame for the
    // next tick, and none when false, so a settled figure wakes nothing.
    [[nodiscard]] bool animating() const noexcept;

    // frame::TickHost: forward a reduced-motion change to every distinct player (a batch may
    // share one) and advance by the frame's dt. The host's reduced-motion flag is idempotent:
    // repeating the same value forwards nothing.
    void set_reduced_motion(bool enabled) override;
    [[nodiscard]] bool advance(double dt_seconds) override;

    // Advances every visible player by `dt` seconds and damages the nodes whose sampled
    // position or dash-reveal changed (or that finished on this tick, for one final frame).
    // Call once per frame, before FramePipeline::finish_frame.
    [[nodiscard]] MotionFigureHostTick tick(double dt);

    // NodePaintHook: draws every figure attached to `node`, in attach order, into `border_box`;
    // no-op for any other node and for invisible/unrendered nodes.
    void paint_node_content(const Node& node, const rendering::rhi::Rect& border_box, float opacity,
                            paint::PaintSink& sink) const override;

private:
    struct Entry {
        Node* node = nullptr;
        Figure figure;
        TimelinePlayer* player = nullptr;
        // Flattened full route, cached at attach so paint never re-flattens (or allocates).
        std::vector<std::vector<rendering::path::PointF>> flat_route;
        // Last sampled dot position and dash progress (path units), to damage only on change.
        rendering::path::PointF last_point{};
        float last_dash_progress = 0.0F;
        bool have_last = false;
    };

    [[nodiscard]] const Entry* find(const Node& node) const noexcept;
    // Caches one figure's flattened route and seeds its damage-tracking sample. Shared by attach
    // and attach_many so both set up an entry identically.
    [[nodiscard]] Entry make_entry(Node& node, Figure figure, TimelinePlayer& player) const;

    std::vector<Entry> entries_;
    // Last value pushed by the pipeline; started false to match AnimationRuntime's default.
    bool reduced_motion_ = false;
};

} // namespace tessera::ui::animation
