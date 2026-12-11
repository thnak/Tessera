// SPDX-License-Identifier: MIT
//
// SankeyChart drawing, probing and hover model (docs/design/chart-companion-types.md section 5).
// A layout (chart_sankey.hpp) becomes a SankeyScene of node rectangles and link ribbons; the
// SankeyRaster fills the scene into a retained RGBA8 image through the path seam. A ribbon is a
// cubic bezier band whose width is the link value times the layout scale; its colour runs from the
// source node colour to the target node colour in stepped bands (chart_gradient.hpp), or is the
// source colour alone when the gradient is off. Labels come from chart_sankey_text.hpp and are
// composited over the image by draw().

#pragma once

#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_raster.hpp"
#include "tessera/ui/chart/chart_sankey.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace tessera::ui::chart {

// The band of one link: from (x0, y0) on the source's right edge to (x1, y1) on the target's left
// edge, `width` tall everywhere, y0 and y1 being the top of the band. A loop (a kept back edge)
// has x1 < x0 and bulges outwards past both ends before joining them.
struct SankeyRibbon {
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
    float width = 0.0f;
    bool loop = false;
};

[[nodiscard]] SankeyRibbon sankey_ribbon(const SankeyLayout& layout,
                                         const SankeyLinkLayout& link) noexcept;

// Horizontal distance from an end of the ribbon to its two inner control points.
[[nodiscard]] float sankey_ribbon_reach(const SankeyRibbon& ribbon) noexcept;

// The band as one closed sub-path of cubic curves (top edge out, bottom edge back).
void build_sankey_ribbon_path(const SankeyRibbon& ribbon, path::Path& out);

// The band as a polygon with `steps` straight pieces per edge (clamped to 1..256), top edge left
// to right then bottom edge back.
void flatten_sankey_ribbon(const SankeyRibbon& ribbon, int steps, std::vector<path::PointF>& out);

// Probe: the node or link under a point (layout pixels). Nodes win over links; among overlapping
// links the later one (drawn on top) wins.
struct SankeyHit {
    enum class Kind : std::uint8_t { None, Node, Link };
    Kind kind = Kind::None;
    std::size_t index = 0; // into SankeyLayout::nodes or ::links
};

[[nodiscard]] SankeyHit sankey_hit_test(const SankeyLayout& layout, path::PointF point);

// Hover model as data: the opacity (0..1) each node and link should have while `hit` is hovered.
// A hovered node keeps itself, its links and the nodes at their other ends at 1; a hovered link
// keeps itself and its two nodes; everything else gets `dim`. No hit leaves everything at 1.
struct SankeyHighlight {
    std::vector<float> node_opacity;
    std::vector<float> link_opacity;
};

[[nodiscard]] SankeyHighlight sankey_highlight(const SankeyLayout& layout, SankeyHit hit,
                                               float dim = 0.25f);

struct SankeyDrawNode {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    path::Rgba8 color;
    float opacity = 1.0f;
};

struct SankeyDrawLink {
    SankeyRibbon ribbon;
    path::Rgba8 from; // colour at the source end (the left end, unless the ribbon is a loop)
    path::Rgba8 to;   // colour at the target end
    float opacity = 1.0f;
};

struct SankeyScene {
    std::vector<SankeyDrawNode> nodes;
    std::vector<SankeyDrawLink> links;
};

// `highlight` (optional) sizes must match the layout, otherwise it is ignored.
[[nodiscard]] SankeyScene make_sankey_scene(const SankeyLayout& layout,
                                            const SankeyHighlight* highlight = nullptr);

struct SankeyDrawOptions {
    float link_opacity = 0.5f; // base opacity of the ribbons, times the per-link opacity
    bool gradient = true;      // source-to-target colour; false fills with the source colour
};

class SankeyRaster final {
public:
    // Throws std::invalid_argument for a zero or oversized raster (kMaxChartRaster*).
    SankeyRaster(path::PathRasterizer& rasterizer, std::uint32_t width, std::uint32_t height,
                 path::Rgba8 background = {0, 0, 0, 0});

    // Clears and redraws the whole image: ribbons first, then nodes, then the text overlay.
    [[nodiscard]] ChartRasterUpdate draw(const SankeyScene& scene,
                                         const SankeyDrawOptions& options = {},
                                         const ChartTextOverlay& text = {});
    // Composites `shapes`, then `text`, over the current image without clearing it (a tooltip over
    // the last draw()). The whole image is reported as changed.
    [[nodiscard]] ChartRasterUpdate draw_over(std::span<const path::PathShape> shapes,
                                              const ChartTextOverlay& text = {});

    [[nodiscard]] std::span<const std::uint8_t> pixels() const noexcept {
        return pixels_;
    }
    [[nodiscard]] std::uint32_t width() const noexcept {
        return width_;
    }
    [[nodiscard]] std::uint32_t height() const noexcept {
        return height_;
    }

private:
    path::PathRasterizer* rasterizer_;
    std::uint32_t width_;
    std::uint32_t height_;
    path::Rgba8 background_;
    std::vector<std::uint8_t> pixels_;
};

} // namespace tessera::ui::chart
