// SPDX-License-Identifier: MIT
//
// Title, breadcrumb and legend of the map scene.

#include "chart_map_internal.hpp"

namespace tessera::ui::chart::map_detail {

float legend_height(const Ctx& c) {
    return 30.0f * c.s();
}

void place_title_and_crumbs(const Ctx& c, MapScene& scene, const MapDrillState& drill, float& top) {
    const float s = c.s();
    const MapOptions& o = c.spec.options;
    if (c.has_text() && !o.title.empty()) {
        const float px = 15.0f;
        add_label(scene, c, o.title, static_cast<float>(c.width) * 0.5f, kInset * s + c.ascent(px),
                  ChartTextAnchor::Middle, px, c.tp.text);
        top = kInset * s + px * 1.45f * s;
    }
    if (!c.has_text() || drill.at_root() || !o.drilldown) {
        return;
    }
    const float px = 11.0f;
    const float row = 18.0f * s;
    float x = kInset * s;
    const std::size_t last = drill.crumbs().size() - 1;
    for (std::size_t i = 0; i <= last; ++i) {
        const std::string& label = drill.crumbs()[i].label;
        const float tw = c.measure(label, px);
        const float base = top + 3.0f * s + c.ascent(px);
        if (i == last) {
            add_label(scene, c, label, x, base, ChartTextAnchor::Start, px, c.tp.text);
        } else {
            add_label(scene, c, label, x, base, ChartTextAnchor::Start, px, map_accent(o));
            scene.crumbs.push_back({Rect{x, top, tw, row}, label, i});
        }
        x += tw;
        if (i != last) {
            add_label(scene, c, ">", x + 6.0f * s, base, ChartTextAnchor::Middle, px, c.tp.muted);
            x += 12.0f * s;
        }
    }
    top += row + 2.0f * s;
}

namespace {

struct Piece {
    MapLegendEntry entry;
    float width = 0.0f; // the space it takes in the row
};

} // namespace

void place_legend(const Ctx& c, MapScene& scene, float y_top, double bubble_max) {
    const float s = c.s();
    const MapOptions& o = c.spec.options;
    const float px = 11.0f;
    const float row = legend_height(c) - 6.0f * s;
    const float mid = y_top + row * 0.5f;
    std::vector<Piece> parts;
    const auto text_piece = [&](std::string t) {
        Piece p;
        p.entry.text = std::move(t);
        p.width = c.measure(p.entry.text, px);
        return p;
    };
    const auto swatch_piece = [&](path::Rgba8 color, MapLegendEntry::Shape shape, float w, float h,
                                  std::string label) {
        Piece p;
        p.entry.color = color;
        p.entry.shape = shape;
        p.entry.swatch = Rect{0, mid - h * 0.5f, w, h};
        p.entry.text = std::move(label);
        p.width = w + (p.entry.text.empty() ? 0.0f : 5.0f * s + c.measure(p.entry.text, px));
        return p;
    };
    float gap = 14.0f * s;
    if (scene.kind == MapKind::Choropleth && !o.scale.use_ranges) {
        parts.push_back(text_piece(c.number(scene.min)));
        for (int i = 0; i < 8; ++i) {
            const double v = scene.min + (scene.max - scene.min) * i / 7.0;
            parts.push_back(swatch_piece(heatmap_color(o.scale, v, scene.min, scene.max),
                                         MapLegendEntry::Shape::Square, 18.0f * s, 8.0f * s, {}));
        }
        parts.push_back(text_piece(c.number(scene.max)));
        gap = 0.0f; // the bar reads as one ramp; the labels get their own spacing below
    } else if (scene.kind == MapKind::Choropleth) {
        for (const HeatmapRange& r : o.scale.ranges) {
            parts.push_back(
                swatch_piece(r.color, MapLegendEntry::Shape::Square, 10.0f * s, 10.0f * s,
                             r.name.empty() ? c.number(r.from) + " - " + c.number(r.to) : r.name));
        }
    } else if (scene.kind == MapKind::Bubble && bubble_max > 0.0) {
        const path::Rgba8 accent = map_accent(o);
        const float rmax = o.bubble.max_radius * s;
        const float k = std::min(1.0f, row * 0.5f / rmax); // legend circles are scaled to fit
        for (const double f : {1.0, 0.5, 0.1}) {
            const float r = std::max(2.0f * s, rmax * k * static_cast<float>(std::sqrt(f)));
            parts.push_back(swatch_piece({accent.r, accent.g, accent.b, 190},
                                         MapLegendEntry::Shape::Circle, 2 * r, 2 * r,
                                         c.number(bubble_max * f)));
        }
    } else if (scene.kind == MapKind::Arcs) {
        parts.push_back(swatch_piece(map_accent(o), MapLegendEntry::Shape::Line, 22.0f * s,
                                     o.flow_width_max * s, o.flow_label));
    }
    if (parts.empty()) {
        return;
    }
    float total = 0.0f;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        total += parts[i].width;
        if (i + 1 < parts.size()) {
            const bool bar_edge = !o.scale.use_ranges && scene.kind == MapKind::Choropleth &&
                                  (i == 0 || i + 2 == parts.size());
            total += bar_edge ? 6.0f * s : gap;
        }
    }
    float x = std::max(kInset * s, (static_cast<float>(c.width) - total) * 0.5f);
    for (std::size_t i = 0; i < parts.size(); ++i) {
        MapLegendEntry e = parts[i].entry;
        if (e.swatch.height > 0.0f) {
            const float h = e.swatch.height;
            e.swatch.x = x;
            e.swatch.y = mid - h * 0.5f;
            e.text_at = {x + e.swatch.width + 5.0f * s, mid + c.ascent(px) * 0.4f};
        } else {
            e.text_at = {x, mid + c.ascent(px) * 0.4f};
        }
        scene.legend.push_back(std::move(e));
        x += parts[i].width;
        if (i + 1 < parts.size()) {
            const bool bar_edge = !o.scale.use_ranges && scene.kind == MapKind::Choropleth &&
                                  (i == 0 || i + 2 == parts.size());
            x += bar_edge ? 6.0f * s : gap;
        }
    }
}

} // namespace tessera::ui::chart::map_detail
