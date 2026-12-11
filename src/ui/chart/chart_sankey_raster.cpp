// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_gradient.hpp"
#include "tessera/ui/chart/chart_sankey_draw.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace tessera::ui::chart {
namespace {

constexpr int kRibbonSteps = 24;

path::Rgba8 scaled(path::Rgba8 c, float opacity) {
    const float keep = std::isfinite(opacity) ? std::clamp(opacity, 0.0f, 1.0f) : 1.0f;
    c.a = static_cast<std::uint8_t>(std::lround(static_cast<float>(c.a) * keep));
    return c;
}

path::Path polygon_path(const std::vector<path::PointF>& poly) {
    path::Path p;
    p.segments.reserve(poly.size() + 1);
    for (std::size_t i = 0; i < poly.size(); ++i) {
        p.segments.push_back(
            {i == 0 ? path::SegmentKind::move_to : path::SegmentKind::line_to, poly[i], {}, {}});
    }
    p.segments.push_back({path::SegmentKind::close, {}, {}, {}});
    return p;
}

} // namespace

SankeyRaster::SankeyRaster(path::PathRasterizer& rasterizer, std::uint32_t width,
                           std::uint32_t height, path::Rgba8 background)
    : rasterizer_(&rasterizer),
      width_(width),
      height_(height),
      background_(background) {
    if (width == 0 || height == 0 || width > kMaxChartRasterWidth ||
        height > kMaxChartRasterHeight ||
        static_cast<std::uint64_t>(width) * height * 4ULL > kMaxChartRasterBytes) {
        throw std::invalid_argument("sankey raster size is zero or over the budget");
    }
    pixels_.resize(static_cast<std::size_t>(width) * height * 4U);
}

ChartRasterUpdate SankeyRaster::draw(const SankeyScene& scene, const SankeyDrawOptions& options,
                                     const ChartTextOverlay& text) {
    ChartRasterUpdate result;
    for (std::size_t i = 0; i + 3 < pixels_.size(); i += 4) {
        pixels_[i] = background_.r;
        pixels_[i + 1] = background_.g;
        pixels_[i + 2] = background_.b;
        pixels_[i + 3] = background_.a;
    }
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()), width_,
                                    height_, width_ * 4U};
    result.changed = true;
    result.full = true;
    result.band_count = 1;
    result.bands[0] = ChartColumnBand{0, width_};
    const auto submit = [&](const std::vector<path::PathShape>& shapes) {
        if (!shapes.empty() && !rasterizer_->rasterize(shapes, target).has_value()) {
            result.failed = true;
        }
    };
    std::vector<path::PathShape> shapes;
    std::vector<path::PointF> poly;
    for (const SankeyDrawLink& link : scene.links) {
        if (!(link.ribbon.width > 0.0f)) {
            continue;
        }
        shapes.clear();
        const float opacity = options.link_opacity * link.opacity;
        const path::Rgba8 from = scaled(link.from, opacity);
        const path::Rgba8 to = scaled(link.to, opacity);
        if (options.gradient) {
            flatten_sankey_ribbon(link.ribbon, kRibbonSteps, poly);
            for (const ChartGradientBand& band : gradient_bands(
                     poly, ChartGradientSpec{ChartGradientDirection::Horizontal, from, to})) {
                path::PathShape shape{polygon_path(band.polygon), {}};
                shape.paint.fill = band.color;
                shapes.push_back(std::move(shape));
            }
        }
        if (shapes.empty()) {
            path::PathShape shape;
            build_sankey_ribbon_path(link.ribbon, shape.path);
            shape.paint.fill = from;
            shapes.push_back(std::move(shape));
        }
        submit(shapes);
    }
    shapes.clear();
    for (const SankeyDrawNode& node : scene.nodes) {
        if (!(node.width > 0.0f) || !(node.height > 0.0f)) {
            continue;
        }
        path::PathShape shape;
        using K = path::SegmentKind;
        shape.path.segments = {{K::move_to, {node.x, node.y}, {}, {}},
                               {K::line_to, {node.x + node.width, node.y}, {}, {}},
                               {K::line_to, {node.x + node.width, node.y + node.height}, {}, {}},
                               {K::line_to, {node.x, node.y + node.height}, {}, {}},
                               {K::close, {}, {}, {}}};
        shape.paint.fill = scaled(node.color, node.opacity);
        shapes.push_back(std::move(shape));
    }
    submit(shapes);
    if (!result.failed && text.backend != nullptr) {
        draw_chart_text(*text.backend, text.runs, pixels_, width_, height_);
    }
    return result;
}

ChartRasterUpdate SankeyRaster::draw_over(std::span<const path::PathShape> shapes,
                                          const ChartTextOverlay& text) {
    ChartRasterUpdate result;
    result.changed = true;
    result.full = true;
    result.band_count = 1;
    result.bands[0] = ChartColumnBand{0, width_};
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()), width_,
                                    height_, width_ * 4U};
    if (!shapes.empty() && !rasterizer_->rasterize(shapes, target).has_value()) {
        result.failed = true;
        return result;
    }
    if (text.backend != nullptr) {
        draw_chart_text(*text.backend, text.runs, pixels_, width_, height_);
    }
    return result;
}

} // namespace tessera::ui::chart
