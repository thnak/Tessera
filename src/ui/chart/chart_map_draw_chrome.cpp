// SPDX-License-Identifier: MIT
//
// Drawing of the map chart raster, second half: the legend swatches, the loading and no-data pill,
// the data labels and the tooltip.

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_map_raster.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace {

using K = path::SegmentKind;
using tessera::rendering::rhi::Rect;

void add_ring(path::Path& p, const std::vector<path::PointF>& ring) {
    for (std::size_t i = 0; i < ring.size(); ++i) {
        p.segments.push_back({i == 0 ? K::move_to : K::line_to, ring[i], {}, {}});
    }
    if (!ring.empty()) {
        p.segments.push_back({K::close, {}, {}, {}});
    }
}

void add_circle(path::Path& p, path::PointF c, float r) {
    std::vector<path::PointF> ring;
    for (int i = 0; i < 28; ++i) {
        const float a = 6.2831853f * static_cast<float>(i) / 28.0f;
        ring.push_back({c.x + r * std::cos(a), c.y + r * std::sin(a)});
    }
    add_ring(p, ring);
}

} // namespace

void MapChartRaster::draw_chrome() {
    const float s = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    for (const MapLegendEntry& e : scene_.legend) {
        path::PathShape& sh = acquire();
        switch (e.shape) {
        case MapLegendEntry::Shape::Circle:
            add_circle(sh.path,
                       {e.swatch.x + e.swatch.width * 0.5f, e.swatch.y + e.swatch.height * 0.5f},
                       e.swatch.width * 0.5f);
            sh.paint.fill = e.color;
            break;
        case MapLegendEntry::Shape::Line: {
            const float y = e.swatch.y + e.swatch.height * 0.5f;
            sh.path.segments.push_back({K::move_to, {e.swatch.x, y}, {}, {}});
            sh.path.segments.push_back({K::line_to, {e.swatch.right(), y}, {}, {}});
            sh.paint.stroke = path::StrokeStyle{e.color, std::min(e.swatch.height, 4.0f * s)};
            break;
        }
        case MapLegendEntry::Shape::Square:
            append_rounded_rect(sh.path, e.swatch, clamp_corner_radii(e.swatch, {1, 1, 1, 1}));
            sh.paint.fill = e.color;
            break;
        }
    }
}

void MapChartRaster::draw_states() {
    dynamic_runs_.clear();
    const ChartTextBackend* backend = config_.text.backend;
    const MapOptions& o = config_.spec.options;
    const float s = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    const ChartTextPalette tp = companion_text_palette(o.dark);
    const bool state = scene_.loading || scene_.empty;
    if (backend != nullptr && state) {
        const std::string& text = scene_.loading ? o.loading_text : o.no_data_text;
        const float px = 14.0f * s;
        const float w = backend->width(text, px) + 28.0f * s;
        const float h = px * 2.0f;
        const Rect pill{scene_.plot.x + (scene_.plot.width - w) * 0.5f,
                        scene_.plot.y + (scene_.plot.height - h) * 0.5f, w, h};
        path::PathShape& sh = acquire();
        append_rounded_rect(sh.path, pill,
                            clamp_corner_radii(pill, {h * 0.5f, h * 0.5f, h * 0.5f, h * 0.5f}));
        const path::Rgba8 bg = map_background(o.dark);
        sh.paint.fill = path::Rgba8{bg.r, bg.g, bg.b, 225};
        sh.paint.stroke = path::StrokeStyle{companion_text_palette(o.dark).muted, 1.0f * s};
        dynamic_runs_.push_back(chart_text_run(text, px, pill.x + w * 0.5f,
                                               pill.y + h * 0.5f + backend->ascent(px) * 0.4f,
                                               ChartTextAnchor::Middle, tp.text));
    }
    if (backend != nullptr && o.data_labels && !state && motion_left_ms_ <= 0.0 && !trans_.active) {
        const Xf cam = camera();
        for (const MapItem& it : scene_.items) {
            const bool tile = scene_.tiles && morph_ >= 0.5f && !it.tile.empty();
            std::string label;
            path::PointF at;
            float room = 0.0f;
            if (it.kind == MapItemKind::Region && scene_.kind != MapKind::Arcs) {
                if (it.rect.width <= 0.0f) {
                    continue;
                }
                label = tile ? it.id : it.title;
                at = tile ? it.tile_center : it.center;
                room = (tile ? it.tile_rect.width : it.rect.width) * cam.s - 4.0f * s;
            } else if (it.kind == MapItemKind::Marker) {
                label = it.title;
                at = {it.center.x + (scene_.rtl ? -1.0f : 1.0f) * (it.radius + 4.0f * s),
                      it.center.y};
                room = 90.0f * s;
            } else {
                continue;
            }
            const float px = 10.0f * s;
            label = chart_text_fit(*backend, label, px, room);
            if (label.empty()) {
                continue;
            }
            const path::PointF p = cam.apply(at);
            if (p.x < scene_.plot.x || p.x > scene_.plot.right() || p.y < scene_.plot.y ||
                p.y > scene_.plot.bottom()) {
                continue; // zoomed out of the plot: the picture is masked there, so is its text
            }
            const bool marker = it.kind == MapItemKind::Marker;
            dynamic_runs_.push_back(
                chart_text_run(std::move(label), px, p.x, p.y + backend->ascent(px) * 0.4f,
                               marker ? (scene_.rtl ? ChartTextAnchor::End : ChartTextAnchor::Start)
                                      : ChartTextAnchor::Middle,
                               marker ? tp.text : matrix_contrast(it.fill)));
        }
    }
}

void MapChartRaster::draw_tooltip() {
    const std::vector<std::string> lines = tooltip_lines();
    const std::size_t idx = hover_ != kMatrixNone ? hover_ : focus_;
    if (lines.empty() || idx >= scene_.items.size() || config_.text.backend == nullptr ||
        trans_.active) {
        return;
    }
    const MapItem& it = scene_.items[idx];
    const bool tile = scene_.tiles && morph_ >= 0.5f && !it.tile.empty();
    const path::PointF at = to_raster(tile ? it.tile_center : it.center);
    const bool dark = config_.spec.options.dark;
    const CompanionTooltip tip = layout_companion_tooltip(
        lines, at,
        Rect{0, 0, static_cast<float>(config_.width), static_cast<float>(config_.height)},
        config_.text, companion_text_palette(dark), dark);
    if (!tip.visible) {
        return;
    }
    pool_used_ = 0;
    path::PathShape& box = acquire();
    append_rounded_rect(box.path, tip.box, clamp_corner_radii(tip.box, {4, 4, 4, 4}));
    box.paint.fill = tip.background;
    box.paint.stroke = path::StrokeStyle{tip.border, 1.0f};
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                    config_.width, config_.height, config_.width * 4U};
    if (!rasterizer_->rasterize(std::span<const path::PathShape>(pool_.data(), pool_used_), target)
             .has_value()) {
        invalid_ = true;
        return;
    }
    draw_chart_text(*config_.text.backend, tip.runs, pixels_, config_.width, config_.height);
}

} // namespace tessera::ui::chart
