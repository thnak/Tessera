// SPDX-License-Identifier: MIT
//
// Scene builders of the grid-like matrix types: heatmap and treemap.

#include "chart_matrix_internal.hpp"

namespace tessera::ui::chart::matrix_detail {

namespace {

constexpr float kLabelPx = 11.0f;
constexpr float kCellLabelPx = 10.0f;

std::string range_name(const HeatmapRange& r, const Ctx& c) {
    return r.name.empty() ? value_text(c, r.from) + " - " + value_text(c, r.to) : r.name;
}

} // namespace

void build_heatmap(Ctx& c, MatrixScene& scene) {
    const MatrixSpec& spec = c.spec;
    const MatrixOptions& o = spec.options;
    const float s = c.s();
    // First pass for the sizes the text needs: names of rows and columns.
    std::size_t cols = spec.heatmap.columns.size();
    for (const auto& r : spec.heatmap.values) {
        cols = std::max(cols, r.size());
    }
    const std::size_t rows = std::max(spec.heatmap.rows.size(), spec.heatmap.values.size());
    const auto row_name = [&](std::size_t r) {
        return r < spec.heatmap.rows.size() ? spec.heatmap.rows[r] : "Row " + std::to_string(r + 1);
    };
    const auto col_name = [&](std::size_t i) {
        return i < spec.heatmap.columns.size() ? spec.heatmap.columns[i]
                                               : "Column " + std::to_string(i + 1);
    };
    float row_w = 0.0f;
    float col_w = 0.0f;
    for (std::size_t r = 0; r < rows; ++r) {
        row_w = std::max(row_w, c.measure(row_name(r), kLabelPx));
    }
    for (std::size_t i = 0; i < cols; ++i) {
        col_w = std::max(col_w, c.measure(col_name(i), kLabelPx));
    }
    Margins m;
    m.left = kInset * s + (c.has_text() ? row_w + 6.0f * s : 0.0f);
    m.right = kInset * s;
    const float title_h = place_title(scene, c);
    m.top = std::max(kInset * s, title_h);
    m.bottom = kInset * s + (c.has_text() ? kLabelPx * 1.3f * s + 4.0f * s : 0.0f);
    const bool ranges = o.heat_scale.use_ranges;
    const float legend_h = c.has_text() && o.legend ? 24.0f * s : 0.0f;
    m.bottom += legend_h;
    const Rect plot = plot_from(c, m);
    scene.plot = plot;
    // The default ramp is light-to-deep blue; on a dark theme it starts from a dark blue instead so
    // the low cells do not glare. A scale the author set is never touched.
    HeatmapScale scale = o.heat_scale;
    const HeatmapScale defaults;
    const auto same = [](path::Rgba8 a, path::Rgba8 b) {
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    };
    if (o.dark && !scale.use_ranges && same(scale.low, defaults.low) &&
        same(scale.high, defaults.high)) {
        scale.low = {30, 48, 82, 255};
        scale.high = {132, 196, 255, 255};
    }
    const HeatmapLayout lay = layout_heatmap(spec.heatmap, scale, plot, o.cell_gap * s);
    scene.diagnostics = lay.diagnostics;

    const float cw = lay.columns > 0 ? plot.width / static_cast<float>(lay.columns) : 0.0f;
    const float ch = lay.rows > 0 ? plot.height / static_cast<float>(lay.rows) : 0.0f;
    const std::size_t first = scene.items.size();
    for (const HeatmapCell& cell : lay.cells) {
        MatrixItem it;
        it.key = cell.row * lay.columns + cell.column;
        it.rect = cell.rect;
        it.fill = cell.color;
        it.radius = std::min(3.0f * s, std::min(cell.rect.width, cell.rect.height) * 0.2f);
        it.group = scene.items.size();
        it.hit = true;
        it.hover = MatrixHover::Outline;
        it.series = cell.row;
        it.index = cell.column;
        it.title = row_name(cell.row) + ", " + col_name(cell.column);
        it.value_text = cell.has_value ? value_text(c, cell.value) : "no data";
        if (cell.has_value && cell.range != kMatrixNone &&
            !o.heat_scale.ranges[cell.range].name.empty()) {
            it.value_text += " (" + o.heat_scale.ranges[cell.range].name + ")";
        }
        if (o.data_labels && cell.has_value && c.has_text()) {
            const std::string label = value_text(c, cell.value);
            if (c.measure(label, kCellLabelPx) + 4.0f * s <= cell.rect.width &&
                kCellLabelPx * 1.2f * s <= cell.rect.height) {
                it.label = label;
            }
        }
        scene.items.push_back(std::move(it));
    }
    link_grid(scene, first, lay.rows, lay.columns);

    if (!c.has_text() || lay.cells.empty()) {
        return;
    }
    // Row names left of the grid; a name is skipped when two rows would overlap.
    const float row_stride = std::max(1.0f, std::ceil((kLabelPx * 1.25f * s) / std::max(ch, 1.0f)));
    for (std::size_t r = 0; r < lay.rows; r += static_cast<std::size_t>(row_stride)) {
        add_label(scene, c, row_name(r), plot.x - 6.0f * s,
                  plot.y + (static_cast<float>(r) + 0.5f) * ch + c.ascent(kLabelPx) * 0.4f,
                  ChartTextAnchor::End, kLabelPx, c.tp.muted);
    }
    const float col_stride = std::max(1.0f, std::ceil((col_w + 6.0f * s) / std::max(cw, 1.0f)));
    for (std::size_t i = 0; i < lay.columns; i += static_cast<std::size_t>(col_stride)) {
        add_label(scene, c, col_name(i), plot.x + (static_cast<float>(i) + 0.5f) * cw,
                  plot.bottom() + 4.0f * s + c.ascent(kLabelPx), ChartTextAnchor::Middle, kLabelPx,
                  c.tp.muted);
    }
    if (!o.legend) {
        return;
    }
    const float y = plot.bottom() + 4.0f * s + kLabelPx * 1.3f * s + 6.0f * s;
    if (ranges) {
        std::vector<LegendItem> items;
        for (const HeatmapRange& r : o.heat_scale.ranges) {
            items.push_back({r.color, range_name(r, c)});
        }
        (void)place_legend_row(scene, c, items, y);
        return;
    }
    // A gradient bar between the min and the max.
    const std::string lo_text = value_text(c, lay.min);
    const std::string hi_text = value_text(c, lay.max);
    const float lw = c.measure(lo_text, kLabelPx);
    const float hw = c.measure(hi_text, kLabelPx);
    const float bar = std::min(160.0f * s, plot.width * 0.5f);
    const float total = lw + 6.0f * s + bar + 6.0f * s + hw;
    const float x0 = std::max(kInset * s, (static_cast<float>(c.width) - total) * 0.5f);
    const float bar_x = x0 + lw + 6.0f * s;
    const float bar_h = 10.0f * s;
    constexpr int kSegments = 24;
    for (int i = 0; i < kSegments; ++i) {
        MatrixLegendEntry e;
        e.swatch = Rect{bar_x + bar * static_cast<float>(i) / kSegments, y + 3.0f * s,
                        bar / kSegments + 0.5f, bar_h};
        e.color = heatmap_color(scale, lay.min + (lay.max - lay.min) * (i + 0.5) / kSegments,
                                lay.min, lay.max);
        scene.legend.push_back(std::move(e));
    }
    const float base = y + 3.0f * s + bar_h * 0.5f + c.ascent(kLabelPx) * 0.4f;
    add_label(scene, c, lo_text, x0, base, ChartTextAnchor::Start, kLabelPx, c.tp.muted);
    add_label(scene, c, hi_text, bar_x + bar + 6.0f * s, base, ChartTextAnchor::Start, kLabelPx,
              c.tp.muted);
}

void build_treemap(Ctx& c, MatrixScene& scene) {
    const MatrixSpec& spec = c.spec;
    const MatrixOptions& o = spec.options;
    const float s = c.s();
    Margins m;
    m.left = kInset * s;
    m.right = kInset * s;
    const float title_h = place_title(scene, c);
    m.top = std::max(kInset * s, title_h);
    m.bottom = kInset * s;

    TreemapDrill drill = spec.drill;
    drill.validate(spec.treemap);
    TreemapOptions to;
    to.gap = o.tile_gap * s;
    to.padding = o.tile_padding * s;
    to.header = c.has_text() ? o.tile_header * s : 0.0f;
    to.max_depth = o.tree_depth;
    to.min_side = 2.0f * s;
    to.focus = drill.focus();
    to.palette = c.palette;
    // The breadcrumb needs the layout's names; lay out once on a unit area to get them, then again.
    to.area = Rect{0, 0, 10, 10};
    const TreemapLayout probe = layout_treemap(spec.treemap, to);
    std::string crumb;
    if (probe.breadcrumb.size() > 1) {
        for (std::size_t i = 0; i < probe.breadcrumb_names.size(); ++i) {
            crumb += (i == 0 ? "" : " > ") + probe.breadcrumb_names[i];
        }
        if (c.has_text()) {
            m.top += kLabelPx * 1.5f * s;
        }
    }
    scene.breadcrumb = crumb;
    const Rect plot = plot_from(c, m);
    scene.plot = plot;
    to.area = plot;
    if (!crumb.empty()) {
        add_label(scene, c, crumb, kInset * s, plot.y - 6.0f * s, ChartTextAnchor::Start, kLabelPx,
                  c.tp.muted);
    }
    scene.treemap = layout_treemap(spec.treemap, to);
    scene.diagnostics = scene.treemap.diagnostics;
    const path::Rgba8 bg = matrix_background(c.dark);
    for (std::size_t i = 0; i < scene.treemap.tiles.size(); ++i) {
        const TreemapTile& t = scene.treemap.tiles[i];
        MatrixItem it;
        it.key = t.id;
        it.rect = t.rect;
        it.fill = t.color;
        it.radius = std::min(2.0f * s, std::min(t.rect.width, t.rect.height) * 0.15f);
        it.stroke = bg;
        it.stroke_width = t.group ? 0.0f : 1.0f * s;
        it.group = i;
        it.hit = true;
        it.hover = MatrixHover::Outline;
        it.series = t.depth < 0 ? 0 : static_cast<std::size_t>(t.depth);
        it.index = t.id;
        it.title = t.name;
        const double pct = t.share * 100.0;
        it.value_text = value_text(c, t.value) + " (" + matrix_percent(pct) + "%)";
        if (o.data_labels && c.has_text()) {
            const float room = t.group ? std::max(0.0f, t.rect.width - 8.0f * s)
                                       : std::max(0.0f, t.rect.width - 6.0f * s);
            const bool fits_h = t.group ? to.header > 0.0f && t.body.y - t.rect.y >= to.header
                                        : t.rect.height >= kCellLabelPx * 1.4f * s;
            if (fits_h && room > 0.0f) {
                it.label = t.name;
                it.label_at = t.group ? MatrixLabelAt::Top : MatrixLabelAt::Center;
            }
        }
        scene.items.push_back(std::move(it));
    }
    // Keyboard: Left/Right siblings, Up the parent, Down the first child.
    auto& items = scene.items;
    const auto& tiles = scene.treemap.tiles;
    std::vector<std::size_t> last_child(tiles.size(), kMatrixNone);
    std::size_t last_top = kMatrixNone;
    for (std::size_t i = 0; i < tiles.size(); ++i) {
        const std::size_t p = tiles[i].parent;
        std::size_t& prev = p == kMatrixNone ? last_top : last_child[p];
        if (prev != kMatrixNone) {
            items[i].nav[0] = prev;
            items[prev].nav[1] = i;
        } else if (p != kMatrixNone) {
            items[p].nav[3] = i;
        }
        items[i].nav[2] = p;
        prev = i;
    }
}

} // namespace tessera::ui::chart::matrix_detail
