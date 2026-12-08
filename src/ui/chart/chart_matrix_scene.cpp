// SPDX-License-Identifier: MIT

#include "chart_matrix_internal.hpp"
#include "tessera/ui/chart/chart_matrix.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::ui::chart {

namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

std::string_view matrix_kind_name(MatrixKind kind) noexcept {
    switch (kind) {
    case MatrixKind::Heatmap:
        return "heatmap";
    case MatrixKind::Treemap:
        return "treemap";
    case MatrixKind::BoxPlot:
        return "boxPlot";
    case MatrixKind::RangeBar:
        return "rangeBar";
    case MatrixKind::RangeArea:
        return "rangeArea";
    case MatrixKind::Timeline:
        return "timeline";
    }
    return "heatmap";
}

std::optional<MatrixKind> matrix_kind_from_name(std::string_view name) noexcept {
    for (MatrixKind k : {MatrixKind::Heatmap, MatrixKind::Treemap, MatrixKind::BoxPlot,
                         MatrixKind::RangeBar, MatrixKind::RangeArea, MatrixKind::Timeline}) {
        if (matrix_kind_name(k) == name) {
            return k;
        }
    }
    return std::nullopt;
}

// Own categorical palettes (not borrowed from any product): hues spread around the wheel, the dark
// set lifted so each stays readable on the dark background.
std::vector<path::Rgba8> matrix_palette(const MatrixOptions& options) {
    if (!options.colors.empty()) {
        return options.colors;
    }
    if (options.dark) {
        return {{96, 155, 245, 255},  {255, 157, 92, 255},  {96, 200, 142, 255},
                {198, 130, 228, 255}, {250, 112, 128, 255}, {84, 200, 220, 255},
                {240, 192, 72, 255},  {150, 160, 180, 255}};
    }
    return {{58, 117, 209, 255}, {232, 118, 48, 255}, {52, 156, 100, 255}, {160, 84, 190, 255},
            {214, 66, 84, 255},  {34, 160, 182, 255}, {200, 146, 22, 255}, {104, 114, 134, 255}};
}

path::Rgba8 matrix_background(bool dark) noexcept {
    return dark ? path::Rgba8{18, 22, 30, 255} : path::Rgba8{255, 255, 255, 255};
}
path::Rgba8 matrix_grid_color(bool dark) noexcept {
    return dark ? path::Rgba8{48, 56, 70, 255} : path::Rgba8{228, 232, 238, 255};
}
path::Rgba8 matrix_axis_color(bool dark) noexcept {
    return dark ? path::Rgba8{92, 102, 120, 255} : path::Rgba8{160, 168, 180, 255};
}

namespace matrix_detail {

std::string value_text(const Ctx& c, double v) {
    return format_chart_number(v, c.spec.options.value_format, 2);
}

float place_title(MatrixScene& scene, const Ctx& c) {
    if (!c.has_text() || c.spec.options.title.empty()) {
        return 0.0f;
    }
    const float px = 15.0f;
    const float x = static_cast<float>(c.width) * 0.5f;
    add_label(scene, c, c.spec.options.title, x, kInset * c.s() + c.ascent(px),
              ChartTextAnchor::Middle, px, c.tp.text);
    return kInset * c.s() + px * 1.45f * c.s();
}

float place_legend_row(MatrixScene& scene, const Ctx& c, const std::vector<LegendItem>& items,
                       float y_top) {
    if (!c.has_text() || items.empty()) {
        return 0.0f;
    }
    const float s = c.s();
    const float px = 11.0f;
    const float sw = 10.0f * s;
    const float gap = 5.0f * s;
    const float between = 14.0f * s;
    std::vector<float> widths;
    float total = 0.0f;
    for (const LegendItem& it : items) {
        widths.push_back(sw + gap + c.measure(it.text, px));
        total += widths.back() + (widths.size() > 1 ? between : 0.0f);
    }
    const float avail = static_cast<float>(c.width) - 2.0f * kInset * s;
    float x = std::max(kInset * s, (static_cast<float>(c.width) - total) * 0.5f);
    const float row = 16.0f * s;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (x + widths[i] > kInset * s + avail) {
            break; // no room: later entries are dropped (the data table still has them)
        }
        MatrixLegendEntry e;
        e.swatch = Rect{x, y_top + (row - sw) * 0.5f, sw, sw};
        e.color = items[i].color;
        e.text = items[i].text;
        e.text_at = {x + sw + gap, y_top + row * 0.5f + c.ascent(px) * 0.4f};
        scene.legend.push_back(std::move(e));
        x += widths[i] + between;
    }
    return row;
}

void link_grid(MatrixScene& scene, std::size_t first, std::size_t rows, std::size_t cols) {
    for (std::size_t r = 0; r < rows; ++r) {
        for (std::size_t col = 0; col < cols; ++col) {
            auto& n = scene.items[first + r * cols + col].nav;
            n[0] = col > 0 ? first + r * cols + col - 1 : kMatrixNone;
            n[1] = col + 1 < cols ? first + r * cols + col + 1 : kMatrixNone;
            n[2] = r > 0 ? first + (r - 1) * cols + col : kMatrixNone;
            n[3] = r + 1 < rows ? first + (r + 1) * cols + col : kMatrixNone;
        }
    }
}

namespace {

void mirror(MatrixScene& scene, float width) {
    const auto mx = [width](float x) { return width - x; };
    for (MatrixItem& it : scene.items) {
        it.rect.x = mx(it.rect.x + it.rect.width);
        std::swap(it.nav[0], it.nav[1]);
    }
    for (MatrixGuide& g : scene.guides) {
        g.a.x = mx(g.a.x);
        g.b.x = mx(g.b.x);
    }
    for (ChartTextRun& r : scene.labels) {
        r.x = mx(r.x);
        if (r.anchor == ChartTextAnchor::Start) {
            r.anchor = ChartTextAnchor::End;
        } else if (r.anchor == ChartTextAnchor::End) {
            r.anchor = ChartTextAnchor::Start;
        }
    }
    for (MatrixLegendEntry& e : scene.legend) {
        e.swatch.x = mx(e.swatch.x + e.swatch.width);
        e.text_at.x = mx(e.text_at.x);
        e.text_end = !e.text_end;
    }
    scene.plot.x = mx(scene.plot.x + scene.plot.width);
    for (TreemapTile& t : scene.treemap.tiles) {
        t.rect.x = mx(t.rect.x + t.rect.width);
        t.body.x = mx(t.body.x + t.body.width);
    }
}

} // namespace
} // namespace matrix_detail

std::vector<MatrixDiagnostic> validate_matrix_spec(const MatrixSpec& spec) {
    const Rect area{0, 0, 100, 100};
    switch (spec.kind) {
    case MatrixKind::Heatmap:
        return layout_heatmap(spec.heatmap, spec.options.heat_scale, area, 0.0f).diagnostics;
    case MatrixKind::Treemap: {
        TreemapOptions o;
        o.area = area;
        o.focus = spec.drill.focus();
        return layout_treemap(spec.treemap, o).diagnostics;
    }
    case MatrixKind::BoxPlot: {
        BoxPlotOptions o;
        o.area = area;
        o.whisker_k = spec.options.whisker_k;
        return layout_boxplot(spec.boxes, o).diagnostics;
    }
    case MatrixKind::RangeBar:
    case MatrixKind::Timeline: {
        RangeBarOptions o;
        o.area = area;
        o.axis = spec.options.axis;
        return layout_range_bars(spec.bars, o).diagnostics;
    }
    case MatrixKind::RangeArea: {
        RangeAreaOptions o;
        o.area = area;
        return layout_range_area(spec.area, o).diagnostics;
    }
    }
    return {};
}

MatrixScene build_matrix_scene(const MatrixSpec& spec, std::uint32_t width, std::uint32_t height,
                               const ChartTextContext& text) {
    MatrixScene scene;
    scene.kind = spec.kind;
    scene.rtl = spec.options.rtl;
    scene.curve = spec.options.curve;
    scene.midline = spec.options.midline;
    if (width == 0 || height == 0) {
        return scene;
    }
    matrix_detail::Ctx c{spec, width, height, text, spec.options.dark, {}, {}, {}, {}};
    c.tp = companion_text_palette(c.dark);
    c.palette = matrix_palette(spec.options);
    c.grid = matrix_grid_color(c.dark);
    c.axis = matrix_axis_color(c.dark);
    switch (spec.kind) {
    case MatrixKind::Heatmap:
        matrix_detail::build_heatmap(c, scene);
        break;
    case MatrixKind::Treemap:
        matrix_detail::build_treemap(c, scene);
        break;
    case MatrixKind::BoxPlot:
        matrix_detail::build_boxplot(c, scene);
        break;
    case MatrixKind::RangeBar:
    case MatrixKind::Timeline:
        matrix_detail::build_range_bars(c, scene);
        break;
    case MatrixKind::RangeArea:
        matrix_detail::build_range_area(c, scene);
        break;
    }
    for (std::size_t i = 0; i < scene.items.size(); ++i) {
        if (scene.items[i].primary == kMatrixNone) {
            scene.items[i].primary = i;
        }
    }
    if (spec.options.rtl) {
        matrix_detail::mirror(scene, static_cast<float>(width));
    }
    return scene;
}

std::size_t matrix_hit_test(const MatrixScene& scene, path::PointF p) {
    if (scene.kind == MatrixKind::RangeArea) {
        // The band under the pointer: the series whose polygon holds it, answered by the nearest
        // category of that series (the topmost series wins).
        for (std::size_t s = scene.series_first.size(); s-- > 0;) {
            const std::size_t begin = scene.series_first[s];
            const std::size_t end =
                s + 1 < scene.series_first.size() ? scene.series_first[s + 1] : scene.items.size();
            std::size_t best = kMatrixNone;
            float best_dx = 1.0e30f;
            for (std::size_t i = begin; i < end; ++i) {
                const Rect& r = scene.items[i].rect;
                const float dx = std::fabs(r.x - p.x);
                if (p.y >= r.y - 2.0f && p.y <= r.y + r.height + 2.0f && dx < best_dx) {
                    best = i;
                    best_dx = dx;
                }
            }
            // Only inside the band's horizontal span (between the first and last point).
            if (best != kMatrixNone && end > begin &&
                p.x >= std::min(scene.items[begin].rect.x, scene.items[end - 1].rect.x) &&
                p.x <= std::max(scene.items[begin].rect.x, scene.items[end - 1].rect.x)) {
                return best;
            }
        }
        return kMatrixNone;
    }
    for (std::size_t i = scene.items.size(); i-- > 0;) {
        const MatrixItem& it = scene.items[i];
        if (!it.hit) {
            continue;
        }
        if (it.shape == MatrixShape::Circle) {
            const float r = it.rect.width * 0.5f + 2.0f;
            const float dx = p.x - (it.rect.x + it.rect.width * 0.5f);
            const float dy = p.y - (it.rect.y + it.rect.height * 0.5f);
            if (dx * dx + dy * dy <= r * r) {
                return i;
            }
        } else if (it.rect.contains(p.x, p.y)) {
            return i;
        }
    }
    return kMatrixNone;
}

std::vector<std::string> matrix_tooltip_lines(const MatrixScene& scene, std::size_t item) {
    if (item >= scene.items.size()) {
        return {};
    }
    const MatrixItem& it = scene.items[item];
    std::vector<std::string> out;
    if (!it.title.empty()) {
        out.push_back(it.title);
    }
    if (!it.value_text.empty()) {
        out.push_back(it.value_text);
    }
    return out;
}

std::string matrix_item_text(const MatrixScene& scene, std::size_t item) {
    if (item >= scene.items.size()) {
        return {};
    }
    const MatrixItem& it = scene.items[item];
    return it.value_text.empty() ? it.title : it.title + ": " + it.value_text;
}

} // namespace tessera::ui::chart
