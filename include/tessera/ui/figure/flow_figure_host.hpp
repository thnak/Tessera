// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/timeline_player.hpp"
#include "tessera/ui/figure/flow_figure.hpp"
#include "tessera/ui/figure/flow_figure_painter.hpp"
#include "tessera/ui/frame/tick_host.hpp"
#include "tessera/ui/paint/paint_pass.hpp"

#include <cstddef>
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
    [[nodiscard]] std::size_t size() const noexcept {
        return entries_.size();
    }
    [[nodiscard]] bool animating() const noexcept;

    // frame::TickHost: forward a reduced-motion change to every distinct player and advance by
    // the frame's dt. Repeating the same reduced-motion value forwards nothing.
    void set_reduced_motion(bool enabled) override;
    [[nodiscard]] bool advance(double dt_seconds) override;

    [[nodiscard]] FlowFigureHostTick tick(double dt);

    void paint_node_content(const Node& node, const rendering::rhi::Rect& border_box, float opacity,
                            paint::PaintSink& sink) const override;

private:
    struct Entry {
        Node* node = nullptr;
        CompiledFlowFigure figure;
        FlowFigurePaintOptions paint_options{};
        animation::TimelinePlayer* player = nullptr;
        FlowFigureFrameState last_state;
        bool have_last = false;
    };

    [[nodiscard]] const Entry* find(const Node& node) const noexcept;
    std::vector<Entry> entries_;
    // Last value pushed by the pipeline; started false to match AnimationRuntime's default.
    bool reduced_motion_ = false;
};

} // namespace tessera::ui::figure
