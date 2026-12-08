// SPDX-License-Identifier: MIT
//
// Drawing of the matrix chart raster: guides, items from the tweened records, bands, hover, focus
// ring, text and the tooltip.

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_matrix_raster.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace {

using K = path::SegmentKind;
using tessera::rendering::rhi::Rect;

void add_polygon(path::Path& p, const std::vector<path::PointF>& poly, bool close) {
    for (std::size_t i = 0; i < poly.size(); ++i) {
        p.segments.push_back({i == 0 ? K::move_to : K::line_to, poly[i], {}, {}});
    }
    if (close && !poly.empty()) {
        p.segments.push_back({K::close, {}, {}, {}});
    }
}

float snap(float v) {
    return std::floor(v) + 0.5f;
}

} // namespace

path::PathShape& MatrixChartRaster::acquire() {
    if (pool_used_ == pool_.size()) {
        pool_.emplace_back();
    }
    path::PathShape& s = pool_[pool_used_++];
    s.path.segments.clear();
    s.path.fill_rule = path::FillRule::non_zero;
    s.paint = {};
    return s;
}

void MatrixChartRaster::draw_item(const DrawItem& d, float emphasis, bool dimmed) {
    const MatrixItem& it = *d.item;
    const float s = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    Rect r = d.rec.rect;
    float opacity = d.rec.opacity * it.opacity;
    if (dimmed) {
        opacity *= 1.0f - 0.45f * emph_value_;
    }
    if (!(opacity > 0.0f) || !(r.width > 0.0f) || !(r.height > 0.0f)) {
        return;
    }
    path::Rgba8 fill = it.fill;
    if (emphasis > 0.0f) {
        if (it.hover == MatrixHover::Grow) {
            const float g = 2.0f * s * emphasis;
            r = Rect{r.x - g, r.y - g, r.width + 2 * g, r.height + 2 * g};
        } else if (it.hover == MatrixHover::Lift) {
            fill = matrix_mix(fill, {255, 255, 255, fill.a}, 0.28f * emphasis);
        }
    }
    path::PathShape& sh = acquire();
    if (it.shape == MatrixShape::Circle) {
        const float cx = r.x + r.width * 0.5f;
        const float cy = r.y + r.height * 0.5f;
        const float rad = r.width * 0.5f;
        poly_.clear();
        for (int i = 0; i < 24; ++i) {
            const float a = 6.2831853f * static_cast<float>(i) / 24.0f;
            poly_.push_back({cx + rad * std::cos(a), cy + rad * std::sin(a)});
        }
        add_polygon(sh.path, poly_, true);
    } else {
        const float rad = std::min(it.radius, std::min(r.width, r.height) * 0.5f);
        append_rounded_rect(sh.path, r, clamp_corner_radii(r, {rad, rad, rad, rad}));
    }
    sh.paint.fill = matrix_with_opacity(fill, opacity);
    if (it.stroke_width > 0.0f && it.stroke.a > 0) {
        sh.paint.stroke =
            path::StrokeStyle{matrix_with_opacity(it.stroke, opacity), it.stroke_width};
    }
}

void MatrixChartRaster::draw_bands(float emphasis) {
    const float s = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    std::size_t i = 0;
    while (i < draw_list_.size()) {
        if (draw_list_[i].item->shape != MatrixShape::BandPoint) {
            ++i;
            continue;
        }
        const std::size_t series = draw_list_[i].item->series;
        std::size_t j = i;
        while (j < draw_list_.size() && draw_list_[j].item->shape == MatrixShape::BandPoint &&
               draw_list_[j].item->series == series) {
            ++j;
        }
        const bool hot = draw_list_[i].item->group == emph_group_ && emphasis > 0.0f;
        const bool dim = emphasis > 0.0f && !hot;
        float opacity = draw_list_[i].rec.opacity;
        if (dim) {
            opacity *= 1.0f - 0.45f * emph_value_;
        }
        const path::Rgba8 color = draw_list_[i].item->fill;
        const float fill_alpha = 0.32f + (hot ? 0.28f * emphasis : 0.0f);
        const float line_w = (1.6f + (hot ? 0.8f * emphasis : 0.0f)) * s;
        // Runs of consecutive categories.
        std::size_t a = i;
        while (a < j) {
            std::size_t b = a + 1;
            while (b < j && draw_list_[b].item->index == draw_list_[b - 1].item->index + 1) {
                ++b;
            }
            const std::size_t n = b - a;
            const auto upper = [&](std::size_t k) { return draw_list_[a + k].rec.rect; };
            std::vector<std::vector<path::PointF>> curved;
            const bool straight = scene_.curve == ChartCurve::Straight || n < 3;
            if (!straight) {
                band_points_.clear();
                for (std::size_t k = 0; k < n; ++k) {
                    const Rect r = upper(k);
                    band_points_.push_back({series, k, 0, 0, r.x, r.y + r.height, r.y});
                }
                curved = range_area_polygons(band_points_, scene_.curve);
            }
            path::PathShape& sh = acquire();
            if (straight) {
                poly_.clear();
                for (std::size_t k = 0; k < n; ++k) {
                    const Rect r = upper(k);
                    poly_.push_back({r.x, r.y});
                }
                for (std::size_t k = n; k-- > 0;) {
                    const Rect r = upper(k);
                    poly_.push_back({r.x, r.y + r.height});
                }
                add_polygon(sh.path, poly_, true);
            } else {
                add_polygon(sh.path, curved.front(), true);
            }
            sh.paint.fill = matrix_with_opacity(color, fill_alpha * opacity);
            sh.paint.stroke = path::StrokeStyle{matrix_with_opacity(color, opacity), line_w};
            if (scene_.midline) {
                path::PathShape& mid = acquire();
                if (straight) {
                    poly_.clear();
                    for (std::size_t k = 0; k < n; ++k) {
                        const Rect r = upper(k);
                        poly_.push_back({r.x, r.y + r.height * 0.5f});
                    }
                    add_polygon(mid.path, poly_, false);
                } else {
                    for (const auto& line : range_area_midlines(band_points_, scene_.curve)) {
                        add_polygon(mid.path, line, false);
                    }
                }
                mid.paint.stroke =
                    path::StrokeStyle{matrix_with_opacity(color, opacity), line_w * 1.25f};
            }
            a = b;
        }
        i = j;
    }
}

void MatrixChartRaster::draw_tooltip() {
    if (hover_ >= scene_.items.size() || !config_.spec.options.tooltip ||
        config_.text.backend == nullptr) {
        return;
    }
    const std::vector<std::string> lines = matrix_tooltip_lines(scene_, hover_);
    const MatrixItem& it = scene_.items[hover_];
    const bool dark = config_.spec.options.dark;
    const CompanionTooltip tip = layout_companion_tooltip(
        lines, {it.rect.x + it.rect.width * 0.5f, it.rect.y},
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
        invalid_ = true; // the rasterizer refused: the next update() redraws everything
        return;
    }
    draw_chart_text(*config_.text.backend, tip.runs, pixels_, config_.width, config_.height);
}

void MatrixChartRaster::draw() {
    const float s = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    const path::Rgba8 bg = config_.background;
    for (std::size_t i = 0; i + 3 < pixels_.size(); i += 4) {
        pixels_[i] = bg.r;
        pixels_[i + 1] = bg.g;
        pixels_[i + 2] = bg.b;
        pixels_[i + 3] = bg.a;
    }
    pool_used_ = 0;
    const bool dark = config_.spec.options.dark;
    for (const MatrixGuide& g : scene_.guides) {
        path::PathShape& sh = acquire();
        path::PointF a = g.a;
        path::PointF b = g.b;
        if (a.x == b.x) {
            a.x = b.x = snap(a.x);
        } else if (a.y == b.y) {
            a.y = b.y = snap(a.y);
        }
        sh.path.segments.push_back({K::move_to, a, {}, {}});
        sh.path.segments.push_back({K::line_to, b, {}, {}});
        sh.paint.stroke =
            path::StrokeStyle{g.axis ? matrix_axis_color(dark) : matrix_grid_color(dark), 1.0f * s};
    }
    for (const MatrixLegendEntry& e : scene_.legend) {
        path::PathShape& sh = acquire();
        // Gradient segments (no text) are square so the bar reads as one ramp.
        const float rad = e.text.empty() ? 0.0f : 2.0f;
        append_rounded_rect(sh.path, e.swatch, clamp_corner_radii(e.swatch, {rad, rad, rad, rad}));
        sh.paint.fill = e.color;
    }

    // Items, from the tweened records; the emphasis of the hovered group drives the hover look.
    draw_list_.clear();
    emph_value_ = 0.0f;
    const bool emph_on = emph_group_ != kMatrixNone && tween_.has_emphasis();
    for (const ChartTweenRecord& rec : tween_.records()) {
        const MatrixItem* item = find_item(rec.key);
        if (item == nullptr) {
            continue;
        }
        draw_list_.push_back({item, rec});
        if (emph_on && rec.key == emph_key_) {
            emph_value_ = rec.emphasis;
        }
    }
    const bool hot = emph_on && emph_value_ > 0.0f;
    for (const DrawItem& d : draw_list_) {
        if (d.item->shape == MatrixShape::BandPoint) {
            continue;
        }
        const bool in_group = hot && d.item->group == emph_group_;
        draw_item(d, in_group ? emph_value_ : 0.0f, hot && !in_group);
    }
    draw_bands(hot ? emph_value_ : 0.0f);
    if (hot) { // a contrast edge on the cell or tile that must not cover its neighbours
        for (const DrawItem& d : draw_list_) {
            if (d.item->hover == MatrixHover::Outline && d.item->group == emph_group_ &&
                d.rec.rect.width > 0.0f) {
                path::PathShape& sh = acquire();
                const Rect& r = d.rec.rect;
                const float rad = std::min(d.item->radius, std::min(r.width, r.height) * 0.5f);
                append_rounded_rect(sh.path, r, clamp_corner_radii(r, {rad, rad, rad, rad}));
                sh.paint.stroke = path::StrokeStyle{
                    matrix_with_opacity(matrix_contrast(d.item->fill), emph_value_),
                    2.0f * s * emph_value_};
            }
        }
    }
    if (focus_ < scene_.items.size()) {
        const MatrixItem& it = scene_.items[focus_];
        Rect r = it.rect;
        for (const ChartTweenRecord& t : tween_.records()) {
            if (t.key == it.key) {
                r = t.rect;
                break;
            }
        }
        const float g = 2.5f * s;
        const Rect ring = it.shape == MatrixShape::BandPoint
                              ? Rect{r.x - 4.0f * s, r.y - 4.0f * s, 8.0f * s, r.height + 8.0f * s}
                              : Rect{r.x - g, r.y - g, r.width + 2 * g, r.height + 2 * g};
        path::PathShape& sh = acquire();
        append_rounded_rect(sh.path, ring, clamp_corner_radii(ring, {3, 3, 3, 3}));
        sh.paint.stroke = path::StrokeStyle{companion_text_palette(dark).text, 2.0f * s};
    }
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                    config_.width, config_.height, config_.width * 4U};
    if (!rasterizer_->rasterize(std::span<const path::PathShape>(pool_.data(), pool_used_), target)
             .has_value()) {
        invalid_ = true; // the rasterizer refused: the next update() redraws everything
        return;
    }
    invalid_ = false;
    if (config_.text.backend != nullptr) {
        const std::size_t n = motion_left_ms_ > 0.0 ? static_runs_ : runs_.size();
        draw_chart_text(*config_.text.backend, std::span<const ChartTextRun>(runs_.data(), n),
                        pixels_, config_.width, config_.height);
        draw_tooltip();
    }
}

void MatrixChartRaster::rebuild_text() {
    runs_.clear();
    static_runs_ = 0;
    const ChartTextBackend* backend = config_.text.backend;
    if (backend == nullptr) {
        return;
    }
    const float s = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    const bool dark = config_.spec.options.dark;
    const ChartTextPalette tp = companion_text_palette(dark);
    runs_ = scene_.labels;
    for (const MatrixLegendEntry& e : scene_.legend) {
        if (!e.text.empty()) {
            runs_.push_back(chart_text_run(
                e.text, 11.0f * s, e.text_at.x, e.text_at.y,
                e.text_end ? ChartTextAnchor::End : ChartTextAnchor::Start, tp.muted));
        }
    }
    static_runs_ = runs_.size();
    const float width = static_cast<float>(config_.width);
    for (const MatrixItem& it : scene_.items) {
        if (it.label.empty()) {
            continue;
        }
        const bool inside =
            it.label_at == MatrixLabelAt::Center || it.label_at == MatrixLabelAt::Top;
        const float px = (it.label_at == MatrixLabelAt::Top ? 11.0f : 10.0f) * s;
        const float asc = backend->ascent(px);
        std::string text;
        float x = 0.0f;
        float y = 0.0f;
        ChartTextAnchor anchor = ChartTextAnchor::Middle;
        switch (it.label_at) {
        case MatrixLabelAt::Center:
            text = chart_text_fit(*backend, it.label, px, it.rect.width - 4.0f * s);
            x = it.rect.x + it.rect.width * 0.5f;
            y = it.rect.y + it.rect.height * 0.5f + asc * 0.4f;
            break;
        case MatrixLabelAt::Top:
            text = chart_text_fit(*backend, it.label, px, it.rect.width - 8.0f * s);
            anchor = scene_.rtl ? ChartTextAnchor::End : ChartTextAnchor::Start;
            x = scene_.rtl ? it.rect.right() - 4.0f * s : it.rect.x + 4.0f * s;
            y = it.rect.y + 3.0f * s + asc;
            break;
        case MatrixLabelAt::Right: {
            const float room =
                scene_.rtl ? it.rect.x - 6.0f * s : width - it.rect.right() - 6.0f * s;
            text = chart_text_fit(*backend, it.label, px, room);
            anchor = scene_.rtl ? ChartTextAnchor::End : ChartTextAnchor::Start;
            x = scene_.rtl ? it.rect.x - 4.0f * s : it.rect.right() + 4.0f * s;
            y = it.rect.y + it.rect.height * 0.5f + asc * 0.4f;
            break;
        }
        case MatrixLabelAt::Above:
            text = it.label;
            x = it.rect.x + it.rect.width * 0.5f;
            y = it.rect.y - 4.0f * s;
            if (y - asc < 0.0f) {
                text.clear();
            }
            break;
        }
        if (text.empty()) {
            continue;
        }
        runs_.push_back(chart_text_run(std::move(text), px, x, y, anchor,
                                       inside ? matrix_contrast(it.fill) : tp.text));
    }
}

} // namespace tessera::ui::chart
