// SPDX-License-Identifier: MIT
//
// Drawing of the map chart raster: regions and tiles (with the boundary-to-cell morph), bubbles,
// arcs with their beads, markers, legend, the states and the tooltip.

#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_map_raster.hpp"
#include "tessera/ui/chart/chart_shape.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace {

using K = path::SegmentKind;
using tessera::rendering::rhi::Rect;

float smooth(float t) noexcept {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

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

Rect bbox(const std::vector<path::PointF>& pts) {
    Rect r{};
    if (pts.empty()) {
        return r;
    }
    float lx = pts[0].x, hx = lx, ly = pts[0].y, hy = ly;
    for (const path::PointF& p : pts) {
        lx = std::min(lx, p.x);
        hx = std::max(hx, p.x);
        ly = std::min(ly, p.y);
        hy = std::max(hy, p.y);
    }
    return {lx, ly, hx - lx, hy - ly};
}

// The prefix of a polyline that is `distance` pixels long.
std::vector<path::PointF> prefix(const std::vector<path::PointF>& line, double distance) {
    std::vector<path::PointF> out;
    double left = distance;
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (i == 0) {
            out.push_back(line[0]);
            continue;
        }
        const double seg = std::hypot(line[i].x - line[i - 1].x, line[i].y - line[i - 1].y);
        if (seg >= left) {
            const double t = seg > 0.0 ? left / seg : 0.0;
            out.push_back({static_cast<float>(line[i - 1].x + (line[i].x - line[i - 1].x) * t),
                           static_cast<float>(line[i - 1].y + (line[i].y - line[i - 1].y) * t)});
            return out;
        }
        left -= seg;
        out.push_back(line[i]);
    }
    return out;
}

} // namespace

path::PathShape& MapChartRaster::acquire() {
    if (pool_used_ == pool_.size()) {
        pool_.emplace_back();
    }
    path::PathShape& s = pool_[pool_used_++];
    s.path.segments.clear();
    s.path.fill_rule = path::FillRule::non_zero;
    s.paint = {};
    return s;
}

MapChartRaster::Xf MapChartRaster::layer_xf(bool old_layer) const noexcept {
    const float u =
        smooth(trans_.duration_ms > 0.0 ? static_cast<float>(trans_.elapsed_ms / trans_.duration_ms)
                                        : 1.0f);
    const MapScene& where = trans_.into ? trans_.old_scene : scene_;
    Rect rr = scene_.plot;
    for (const MapItem& it : where.items) {
        if (it.kind == MapItemKind::Region && it.id == trans_.region) {
            rr = it.rect;
            break;
        }
    }
    const Rect& plot = scene_.plot;
    const float pcx = plot.x + plot.width * 0.5f;
    const float pcy = plot.y + plot.height * 0.5f;
    const float rcx = rr.x + rr.width * 0.5f;
    const float rcy = rr.y + rr.height * 0.5f;
    const float big =
        rr.width > 1.0f && rr.height > 1.0f
            ? std::clamp(std::min(plot.width / rr.width, plot.height / rr.height), 1.0f, 8.0f)
            : 1.0f;
    const auto zoom_into = [&](float t) {
        const float s = 1.0f + (big - 1.0f) * t;
        const float fx = pcx + (rcx - pcx) * t;
        const float fy = pcy + (rcy - pcy) * t;
        return Xf{s, pcx - fx * s, pcy - fy * s};
    };
    const auto shrink_into = [&](float t) {
        const float s = 1.0f + (1.0f / big - 1.0f) * t;
        const float fx = pcx + (rcx - pcx) * t;
        const float fy = pcy + (rcy - pcy) * t;
        return Xf{s, fx - pcx * s, fy - pcy * s};
    };
    if (trans_.into) {
        return old_layer ? zoom_into(u) : shrink_into(1.0f - u);
    }
    return old_layer ? shrink_into(u) : zoom_into(1.0f - u);
}

void MapChartRaster::draw_region(const MapItem& it, const Xf& xf, float alpha, bool live,
                                 float emphasis, const ChartTweenRecord* rec) {
    const MapOptions& o = config_.spec.options;
    const float s = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    float opacity = alpha * (rec != nullptr ? rec->opacity : 1.0f);
    float k = 1.0f;
    float dx = 0.0f;
    float dy = 0.0f;
    if (rec != nullptr && it.rect.width > 0.0f) {
        k = rec->rect.width / it.rect.width;
        dx = (rec->rect.x + rec->rect.width * 0.5f) - (it.rect.x + it.rect.width * 0.5f);
        dy = (rec->rect.y + rec->rect.height * 0.5f) - (it.rect.y + it.rect.height * 0.5f);
    }
    const float cx = it.rect.x + it.rect.width * 0.5f;
    const float cy = it.rect.y + it.rect.height * 0.5f;
    const auto place = [&](path::PointF p) {
        return xf.apply({cx + dx + (p.x - cx) * k, cy + dy + (p.y - cy) * k});
    };
    path::Rgba8 fill = it.fill;
    if (scene_.loading) {
        const float pulse =
            chart_loading_pulse(loading_ms_, o.loading_period_ms, !motion_allowed());
        fill = matrix_mix(it.fill, matrix_contrast(it.fill), 0.18f * pulse);
    } else if (live && color_t_ < 1.0f) {
        const auto prev =
            std::lower_bound(prev_fill_.begin(), prev_fill_.end(), it.key,
                             [](const auto& p, std::size_t key) { return p.first < key; });
        if (prev != prev_fill_.end() && prev->first == it.key) {
            fill = matrix_mix(prev->second, it.fill, smooth(color_t_));
        }
    }
    if (emphasis > 0.0f) {
        fill = matrix_mix(fill, {255, 255, 255, fill.a}, 0.22f * emphasis);
    }
    const float m = live && scene_.tiles ? morph_ : 0.0f;
    const bool has_tile = !it.tile.empty();
    if (m >= 1.0f && !has_tile) {
        return; // no cell for this region in the tile layout
    }
    std::vector<std::vector<path::PointF>> rings;
    if (m >= 1.0f) {
        rings.push_back(it.tile);
    } else if (m <= 0.0f || !has_tile) {
        for (const auto& poly : it.polygons) {
            for (const auto& ring : poly) {
                rings.push_back(ring);
            }
        }
    } else {
        std::size_t big = 0;
        float best = -1.0f;
        for (std::size_t i = 0; i < it.polygons.size(); ++i) {
            if (it.polygons[i].empty()) {
                continue;
            }
            const Rect b = bbox(it.polygons[i][0]);
            if (b.width * b.height > best) {
                best = b.width * b.height;
                big = i;
            }
        }
        if (!it.polygons.empty() && !it.polygons[big].empty()) {
            rings.push_back(map_morph_ring(it.polygons[big][0], it.tile, m, 64));
        }
    }
    path::PathShape& sh = acquire();
    sh.path.fill_rule = path::FillRule::even_odd;
    for (const auto& ring : rings) {
        std::vector<path::PointF> placed;
        placed.reserve(ring.size());
        for (const path::PointF& p : ring) {
            placed.push_back(place(p));
        }
        add_ring(sh.path, placed);
    }
    sh.paint.fill = matrix_with_opacity(fill, opacity);
    const bool selected =
        live && std::find(selected_.begin(), selected_.end(), it.id) != selected_.end();
    if (selected) {
        sh.paint.stroke = path::StrokeStyle{matrix_with_opacity(map_accent(o), opacity), 2.5f * s};
    } else {
        sh.paint.stroke =
            path::StrokeStyle{matrix_with_opacity(map_outline(o.dark), opacity), 1.0f * s};
    }
}

void MapChartRaster::draw_arc(const MapItem& it, const Xf& xf, float alpha, float progress) {
    double left = it.length * progress;
    path::PathShape& sh = acquire();
    for (const auto& piece : it.pieces) {
        const double len = map_polyline_length(piece);
        if (left <= 0.0) {
            break;
        }
        const std::vector<path::PointF> part = left >= len ? piece : prefix(piece, left);
        left -= len;
        for (std::size_t i = 0; i < part.size(); ++i) {
            sh.path.segments.push_back(
                {i == 0 ? K::move_to : K::line_to, xf.apply(part[i]), {}, {}});
        }
    }
    sh.paint.stroke = path::StrokeStyle{matrix_with_opacity(it.fill, alpha), it.width};
}

void MapChartRaster::draw_layer(const MapScene& scene, const Xf& xf, float alpha, bool live) {
    const MapOptions& o = config_.spec.options;
    const float s = config_.text.scale > 0.0f ? config_.text.scale : 1.0f;
    std::vector<const ChartTweenRecord*> rec_of(scene.items.size(), nullptr);
    float emph_value = 0.0f;
    std::size_t emph_item = kMatrixNone;
    if (live) {
        for (const ChartTweenRecord& rec : tween_.records()) {
            const auto it =
                std::lower_bound(key_index_.begin(), key_index_.end(), rec.key,
                                 [](const auto& p, std::size_t k) { return p.first < k; });
            if (it != key_index_.end() && it->first == rec.key && it->second < rec_of.size()) {
                rec_of[it->second] = &rec;
                if (rec.emphasis > 0.0f) {
                    emph_value = rec.emphasis;
                    emph_item = it->second;
                }
            }
        }
    }
    const float progress = live && scene.kind == MapKind::Arcs ? tween_.line_progress() : 1.0f;
    for (std::size_t i = 0; i < scene.items.size(); ++i) {
        const MapItem& it = scene.items[i];
        const ChartTweenRecord* rec = rec_of[i];
        const float e = i == emph_item ? emph_value : 0.0f;
        switch (it.kind) {
        case MapItemKind::Region:
            draw_region(it, xf, alpha, live, e, rec);
            break;
        case MapItemKind::Bubble: {
            if (scene.loading) {
                break;
            }
            const float k =
                rec != nullptr && it.rect.width > 0.0f ? rec->rect.width / it.rect.width : 1.0f;
            const float op = alpha * (rec != nullptr ? rec->opacity : 1.0f);
            path::PathShape& sh = acquire();
            add_circle(sh.path, xf.apply(it.center),
                       it.radius * k * (trans_.active ? xf.s : 1.0f) * (1.0f + 0.12f * e));
            sh.paint.fill = matrix_with_opacity(it.fill, op);
            sh.paint.stroke =
                path::StrokeStyle{matrix_with_opacity(map_outline(o.dark), op), 1.0f * s};
            break;
        }
        case MapItemKind::Arc:
            if (!scene.loading) {
                draw_arc(it, xf, alpha * (e > 0.0f ? 1.0f : 0.92f), progress);
                if (e > 0.0f) {
                    draw_arc(it, xf, alpha * 0.25f * e, progress);
                }
            }
            break;
        case MapItemKind::Marker:
            if (!scene.loading && progress > 0.6f) {
                path::PathShape& sh = acquire();
                add_circle(sh.path, xf.apply(it.center), it.radius * (1.0f + 0.3f * e));
                sh.paint.fill = matrix_with_opacity(it.fill, alpha);
                sh.paint.stroke = path::StrokeStyle{map_outline(o.dark), 1.5f * s};
            }
            break;
        }
    }
    if (live && scene.kind == MapKind::Arcs && !scene.loading && o.flow_beads && o.beads > 0 &&
        progress >= 1.0f) {
        const double phase = flow_ms_ / std::max(100.0, o.flow_period_ms);
        for (const MapItem& it : scene.items) {
            if (it.kind != MapItemKind::Arc || it.pieces.empty()) {
                continue;
            }
            const auto& line = *std::max_element(
                it.pieces.begin(), it.pieces.end(), [](const auto& a, const auto& b) {
                    return map_polyline_length(a) < map_polyline_length(b);
                });
            for (const path::PointF& b : map_flow_beads(line, static_cast<std::size_t>(o.beads),
                                                        phase, !motion_allowed())) {
                path::PathShape& sh = acquire();
                add_circle(sh.path, xf.apply(b), std::max(2.5f * s, it.width * 0.45f));
                sh.paint.fill = path::Rgba8{255, 255, 255, 235};
                sh.paint.stroke = path::StrokeStyle{matrix_with_opacity(it.fill, 1.0f), 1.0f * s};
            }
        }
    }
    if (live && focus_ < scene.items.size()) {
        const MapItem& it = scene.items[focus_];
        path::PathShape& sh = acquire();
        const path::Rgba8 ring = companion_text_palette(o.dark).text;
        sh.paint.stroke = path::StrokeStyle{ring, 2.0f * s};
        if (it.kind == MapItemKind::Region) {
            const bool tile = scene.tiles && morph_ >= 0.5f && !it.tile.empty();
            if (tile) {
                std::vector<path::PointF> p;
                for (const path::PointF& q : it.tile) {
                    p.push_back(xf.apply(q));
                }
                add_ring(sh.path, p);
            } else {
                for (const auto& poly : it.polygons) {
                    std::vector<path::PointF> p;
                    for (const path::PointF& q :
                         poly.empty() ? std::vector<path::PointF>{} : poly[0]) {
                        p.push_back(xf.apply(q));
                    }
                    add_ring(sh.path, p);
                }
            }
        } else if (it.kind == MapItemKind::Arc) {
            for (const auto& piece : it.pieces) {
                for (std::size_t j = 0; j < piece.size(); ++j) {
                    sh.path.segments.push_back(
                        {j == 0 ? K::move_to : K::line_to, xf.apply(piece[j]), {}, {}});
                }
            }
            sh.paint.stroke = path::StrokeStyle{ring, it.width + 4.0f * s};
        } else {
            add_circle(sh.path, xf.apply(it.center), it.radius + 3.0f * s);
        }
    }
}

void MapChartRaster::draw() {
    const path::Rgba8 bg = config_.background;
    for (std::size_t i = 0; i + 3 < pixels_.size(); i += 4) {
        pixels_[i] = bg.r;
        pixels_[i + 1] = bg.g;
        pixels_[i + 2] = bg.b;
        pixels_[i + 3] = bg.a;
    }
    pool_used_ = 0;
    const Xf cam = camera();
    if (trans_.active) {
        const float u = smooth(trans_.duration_ms > 0.0
                                   ? static_cast<float>(trans_.elapsed_ms / trans_.duration_ms)
                                   : 1.0f);
        const Xf a = layer_xf(true);
        const Xf b = layer_xf(false);
        draw_layer(trans_.old_scene, a, 1.0f - u, false);
        draw_layer(scene_, b, u, true);
    } else {
        draw_layer(scene_, cam, 1.0f, true);
    }
    if (cam.s != 1.0f || trans_.active) {
        // The picture is not clipped by the rasterizer: paint the margins over what spilled into
        // them (title, breadcrumb and legend are drawn after).
        const Rect& p = scene_.plot;
        const float w = static_cast<float>(config_.width);
        const float h = static_cast<float>(config_.height);
        for (const Rect& band : {Rect{0, 0, w, p.y}, Rect{0, p.bottom(), w, h - p.bottom()},
                                 Rect{0, 0, p.x, h}, Rect{p.right(), 0, w - p.right(), h}}) {
            path::PathShape& sh = acquire();
            append_rounded_rect(sh.path, band, clamp_corner_radii(band, {0, 0, 0, 0}));
            sh.paint.fill = map_background(config_.spec.options.dark);
        }
    }
    draw_chrome();
    draw_states();
    const path::RasterTarget target{std::span<std::uint8_t>(pixels_.data(), pixels_.size()),
                                    config_.width, config_.height, config_.width * 4U};
    if (!rasterizer_->rasterize(std::span<const path::PathShape>(pool_.data(), pool_used_), target)
             .has_value()) {
        invalid_ = true;
        return;
    }
    invalid_ = false;
    if (config_.text.backend != nullptr) {
        draw_chart_text(*config_.text.backend, runs_, pixels_, config_.width, config_.height);
        draw_chart_text(*config_.text.backend, dynamic_runs_, pixels_, config_.width,
                        config_.height);
        draw_tooltip();
    }
}

} // namespace tessera::ui::chart
