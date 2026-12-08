// SPDX-License-Identifier: MIT
//
// Update tween of the SankeyChart (docs/design/chart-companion-types.md section 5): a layout change
// animates by node id, following the ChartTween conventions (chart_tween.hpp). A node or link that
// keeps its id moves and resizes; a new one grows and fades in; a removed one shrinks and fades out
// and is dropped when the tween ends. The same call also tweens the hover dimming: pass the
// SankeyHighlight and only the opacities change. Time is an explicit input; an idle tween does
// nothing, so a static chart schedules no wake.

#pragma once

#include "tessera/ui/chart/chart_sankey_draw.hpp"
#include "tessera/ui/chart/chart_tween.hpp"

#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace tessera::ui::chart {

class SankeyTween {
public:
    explicit SankeyTween(ChartAnimationOptions options = {})
        : nodes_(options),
          links_(std::move(options)) {}

    void set_options(ChartAnimationOptions options);

    // The first call shows `layout` at once; later calls tween to it. Nodes match by id; links by
    // (source id, target id, occurrence). `highlight` as in make_sankey_scene.
    void set_target(const SankeyLayout& layout, const SankeyHighlight* highlight = nullptr);

    bool advance(double dt_ms);
    void finish();
    [[nodiscard]] bool is_active() const noexcept {
        return nodes_.is_active() || links_.is_active();
    }

    // The current frame, including the elements that are still leaving.
    [[nodiscard]] SankeyScene scene() const;

private:
    struct NodeInfo {
        path::Rgba8 color;
    };
    struct LinkInfo {
        path::Rgba8 from;
        path::Rgba8 to;
        bool loop = false;
    };

    void prune();

    ChartTween nodes_; // rect = node rectangle
    ChartTween links_; // center = (x0, x1), start_angle = y0, end_angle = y1, radius = width
    std::unordered_map<std::string, std::size_t> node_keys_;
    std::unordered_map<std::string, std::size_t> link_keys_;
    std::unordered_map<std::size_t, NodeInfo> node_info_;
    std::unordered_map<std::size_t, LinkInfo> link_info_;
    std::vector<ChartTweenRecord> node_target_;
    std::vector<ChartTweenRecord> link_target_;
    std::size_t next_key_ = 0;
    bool started_ = false;
};

} // namespace tessera::ui::chart
