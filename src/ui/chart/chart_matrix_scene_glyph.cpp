// SPDX-License-Identifier: MIT
//
// Scene builders of the glyph matrix types: box plot, range bar and timeline, range area.

#include "chart_matrix_internal.hpp"

#include <map>

namespace tessera::ui::chart::matrix_detail {

namespace {

constexpr float kTickPx = 11.0f;

Rect thin_rect(bool horizontal, float a, float b, float cross, float thick) {
    const float lo = std::min(a, b);
    const float len = std::fabs(b - a);
    return horizontal ? Rect{lo, cross - thick * 0.5f, len, thick}
                      : Rect{cross - thick * 0.5f, lo, thick, len};
}

MatrixItem decor(std::size_t key, const Rect& r, path::Rgba8 fill, std::size_t group,
                 std::size_t series) {
    MatrixItem it;
    it.key = key;
    it.rect = r;
    it.fill = fill;
    it.group = group;
    it.series = series;
    return it;
}

std::string tick_label(const Ctx& c, double v, int decimals) {
    ChartNumberFormat f = c.spec.options.value_format;
    if (f.decimals < 0) {
        f.decimals = decimals;
    }
    return format_chart_number(v, f, decimals);
}

} // namespace

void build_boxplot(Ctx& c, MatrixScene& scene) {
    const MatrixSpec& spec = c.spec;
    const MatrixOptions& o = spec.options;
    const float s = c.s();
    const bool horiz = o.horizontal.value_or(false);
    // Layout once on a probe area for the ticks, to size the label margins.
    BoxPlotOptions bo;
    bo.horizontal = horiz;
    bo.box_width = o.box_width;
    bo.whisker_k = o.whisker_k;
    bo.min = o.min;
    bo.max = o.max;
    bo.tick_amount = o.tick_amount;
    bo.area = Rect{0, 0, 100, 100};
    const BoxPlotLayout probe = layout_boxplot(spec.boxes, bo);
    const int decimals = chart_tick_decimals(probe.ticks);
    float tick_w = 0.0f;
    for (double t : probe.ticks) {
        tick_w = std::max(tick_w, c.measure(tick_label(c, t, decimals), kTickPx));
    }
    float name_w = 0.0f;
    for (const BoxPlotGroup& g : spec.boxes) {
        name_w = std::max(name_w, c.measure(g.name, kTickPx));
    }
    Margins m;
    const float title_h = place_title(scene, c);
    m.top = std::max(kInset * s, title_h);
    m.right = kInset * s + (c.has_text() ? 0.5f * tick_w : 0.0f);
    m.left = kInset * s + (c.has_text() ? (horiz ? name_w : tick_w) + 6.0f * s : 0.0f);
    m.bottom = kInset * s + (c.has_text() ? kTickPx * 1.3f * s + 4.0f * s : 0.0f);
    scene.plot = plot_from(c, m);
    bo.area = scene.plot;
    const BoxPlotLayout lay = layout_boxplot(spec.boxes, bo);
    scene.diagnostics = lay.diagnostics;
    const Rect plot = scene.plot;
    const path::Rgba8 bg = matrix_background(c.dark);

    for (std::size_t i = 0; i < lay.ticks.size(); ++i) {
        const float p = boxplot_value_to_pixel(lay, lay.ticks[i]);
        scene.guides.push_back(
            {horiz ? path::PointF{p, plot.y} : path::PointF{plot.x, p},
             horiz ? path::PointF{p, plot.bottom()} : path::PointF{plot.right(), p}, false});
        const std::string text = tick_label(c, lay.ticks[i], decimals);
        if (horiz) {
            add_label(scene, c, text, p, plot.bottom() + 4.0f * s + c.ascent(kTickPx),
                      ChartTextAnchor::Middle, kTickPx, c.tp.muted);
        } else {
            add_label(scene, c, text, plot.x - 6.0f * s, p + c.ascent(kTickPx) * 0.4f,
                      ChartTextAnchor::End, kTickPx, c.tp.muted);
        }
    }
    scene.guides.push_back({{plot.x, plot.bottom()}, {plot.right(), plot.bottom()}, true});
    scene.guides.push_back({{plot.x, plot.y}, {plot.x, plot.bottom()}, true});

    std::vector<std::size_t> boxes;
    for (std::size_t gi = 0; gi < lay.glyphs.size(); ++gi) {
        const BoxPlotGlyph& g = lay.glyphs[gi];
        const BoxPlotGroup& src = spec.boxes[g.group];
        const path::Rgba8 color = src.color ? *src.color : c.series_color(g.group);
        const std::size_t base = g.group * 4096;
        const std::size_t first = scene.items.size();
        const float thick = 1.6f * s;
        const float cap = g.width * 0.5f;
        scene.items.push_back(decor(base + 1, thin_rect(horiz, g.p_min, g.p_q1, g.center, thick),
                                    color, gi, g.group));
        scene.items.push_back(decor(base + 2, thin_rect(horiz, g.p_q3, g.p_max, g.center, thick),
                                    color, gi, g.group));
        const auto cap_rect = [&](float p) {
            return horiz ? Rect{p - thick * 0.5f, g.center - cap * 0.5f, thick, cap}
                         : Rect{g.center - cap * 0.5f, p - thick * 0.5f, cap, thick};
        };
        scene.items.push_back(decor(base + 3, cap_rect(g.p_min), color, gi, g.group));
        scene.items.push_back(decor(base + 4, cap_rect(g.p_max), color, gi, g.group));
        MatrixItem box = decor(base, g.box, matrix_mix(color, bg, 0.5f), gi, g.group);
        box.stroke = color;
        box.stroke_width = 1.6f * s;
        box.radius = std::min(2.0f * s, std::min(g.box.width, g.box.height) * 0.2f);
        box.hit = true;
        box.title = src.name.empty() ? "Group " + std::to_string(g.group + 1) : src.name;
        box.value_text = "min " + value_text(c, g.summary.min) + ", Q1 " +
                         value_text(c, g.summary.q1) + ", median " +
                         value_text(c, g.summary.median) + ", Q3 " + value_text(c, g.summary.q3) +
                         ", max " + value_text(c, g.summary.max);
        if (!g.summary.outliers.empty()) {
            box.value_text += ", " + std::to_string(g.summary.outliers.size()) + " outliers";
        }
        const std::size_t box_index = scene.items.size();
        scene.items.push_back(std::move(box));
        const Rect mr = horiz ? Rect{g.p_median - 1.3f * s, g.box.y, 2.6f * s, g.box.height}
                              : Rect{g.box.x, g.p_median - 1.3f * s, g.box.width, 2.6f * s};
        MatrixItem med = decor(base + 5, mr, color, gi, g.group);
        if (o.data_labels && c.has_text()) {
            med.label = value_text(c, g.summary.median);
            med.label_at = horiz ? MatrixLabelAt::Above : MatrixLabelAt::Right;
        }
        scene.items.push_back(std::move(med));
        for (std::size_t k = 0; k < g.p_outliers.size() && k < 4000; ++k) {
            const float r = 3.6f * s;
            const float p = g.p_outliers[k];
            MatrixItem out = decor(base + 8 + k,
                                   horiz ? Rect{p - r, g.center - r, 2 * r, 2 * r}
                                         : Rect{g.center - r, p - r, 2 * r, 2 * r},
                                   matrix_mix(color, bg, 0.35f), gi, g.group);
            out.shape = MatrixShape::Circle;
            out.stroke = color;
            out.stroke_width = 1.4f * s;
            out.hit = true;
            out.title =
                box_index < scene.items.size() ? scene.items[box_index].title : std::string();
            out.value_text = "outlier " + value_text(c, g.summary.outliers[k]);
            scene.items.push_back(std::move(out));
        }
        for (std::size_t i = first; i < scene.items.size(); ++i) {
            scene.items[i].primary = box_index;
            scene.items[i].index = g.group;
        }
        boxes.push_back(box_index);
        // Group name on the cross axis.
        const std::string& name = scene.items[box_index].title;
        if (horiz) {
            add_label(scene, c, name, plot.x - 6.0f * s, g.center + c.ascent(kTickPx) * 0.4f,
                      ChartTextAnchor::End, kTickPx, c.tp.muted);
        } else {
            add_label(scene, c, name, g.center, plot.bottom() + 4.0f * s + c.ascent(kTickPx),
                      ChartTextAnchor::Middle, kTickPx, c.tp.muted);
        }
    }
    for (std::size_t i = 0; i < boxes.size(); ++i) {
        auto& n = scene.items[boxes[i]].nav;
        n[horiz ? 2 : 0] = i > 0 ? boxes[i - 1] : kMatrixNone;
        n[horiz ? 3 : 1] = i + 1 < boxes.size() ? boxes[i + 1] : kMatrixNone;
    }
}

void build_range_bars(Ctx& c, MatrixScene& scene) {
    const MatrixSpec& spec = c.spec;
    const MatrixOptions& o = spec.options;
    const float s = c.s();
    const bool horiz = o.horizontal.value_or(true);
    const bool timeline = spec.kind == MatrixKind::Timeline;
    RangeBarOptions ro;
    ro.horizontal = horiz;
    ro.mode = timeline ? RangeBarMode::Lanes : o.range_mode;
    ro.bar_size = o.bar_size;
    ro.axis = o.axis;
    ro.axis.min = o.axis.min ? o.axis.min : o.min;
    ro.axis.max = o.axis.max ? o.axis.max : o.max;
    ro.axis.tick_amount = o.tick_amount;
    ro.area = Rect{0, 0, 100, 100};
    const RangeBarLayout probe = layout_range_bars(spec.bars, ro);
    float tick_w = 0.0f;
    for (const std::string& t : probe.ticks.labels) {
        tick_w = std::max(tick_w, c.measure(t, kTickPx));
    }
    float name_w = 0.0f;
    for (const std::string& n : spec.bars.categories) {
        name_w = std::max(name_w, c.measure(n, kTickPx));
    }
    Margins m;
    const float title_h = place_title(scene, c);
    m.top = std::max(kInset * s, title_h);
    const bool legend = c.has_text() && o.legend && spec.bars.series.size() > 1;
    float legend_h = 0.0f;
    if (legend) {
        std::vector<LegendItem> items;
        for (std::size_t i = 0; i < spec.bars.series.size(); ++i) {
            items.push_back({c.series_color(i), spec.bars.series[i].name.empty()
                                                    ? "Series " + std::to_string(i + 1)
                                                    : spec.bars.series[i].name});
        }
        legend_h = place_legend_row(scene, c, items, m.top);
        m.top += legend_h + 4.0f * s;
    }
    m.right = kInset * s + (c.has_text() && horiz ? 0.5f * tick_w : 0.0f);
    m.left = kInset * s + (c.has_text() ? (horiz ? name_w : tick_w) + 6.0f * s : 0.0f);
    m.bottom = kInset * s + (c.has_text() ? kTickPx * 1.3f * s + 4.0f * s : 0.0f);
    scene.plot = plot_from(c, m);
    ro.area = scene.plot;
    const RangeBarLayout lay = layout_range_bars(spec.bars, ro);
    scene.diagnostics = lay.diagnostics;
    const Rect plot = scene.plot;

    for (std::size_t i = 0; i < lay.ticks.values.size(); ++i) {
        const float p = range_value_to_pixel(lay, lay.ticks.values[i]);
        scene.guides.push_back(
            {horiz ? path::PointF{p, plot.y} : path::PointF{plot.x, p},
             horiz ? path::PointF{p, plot.bottom()} : path::PointF{plot.right(), p}, false});
        if (horiz) {
            add_label(scene, c, lay.ticks.labels[i], p,
                      plot.bottom() + 4.0f * s + c.ascent(kTickPx), ChartTextAnchor::Middle,
                      kTickPx, c.tp.muted);
        } else {
            add_label(scene, c, lay.ticks.labels[i], plot.x - 6.0f * s,
                      p + c.ascent(kTickPx) * 0.4f, ChartTextAnchor::End, kTickPx, c.tp.muted);
        }
    }
    scene.guides.push_back({{plot.x, plot.bottom()}, {plot.right(), plot.bottom()}, true});
    scene.guides.push_back({{plot.x, plot.y}, {plot.x, plot.bottom()}, true});
    for (std::size_t ci = 0; ci < lay.bands.size(); ++ci) {
        const Rect& b = lay.bands[ci];
        const std::string& name =
            ci < spec.bars.categories.size() ? spec.bars.categories[ci] : std::string();
        if (horiz) {
            add_label(scene, c, name, plot.x - 6.0f * s,
                      b.y + b.height * 0.5f + c.ascent(kTickPx) * 0.4f, ChartTextAnchor::End,
                      kTickPx, c.tp.muted);
        } else {
            add_label(scene, c, name, b.x + b.width * 0.5f,
                      plot.bottom() + 4.0f * s + c.ascent(kTickPx), ChartTextAnchor::Middle,
                      kTickPx, c.tp.muted);
        }
    }

    const bool day_only = (lay.max - lay.min) > 3.0 * 86400.0 * 1.0e6;
    const auto when = [&](double v) {
        if (!o.axis.time) {
            return value_text(c, v);
        }
        const auto t = tessera::time::Instant::from_micros(static_cast<std::int64_t>(v));
        return day_only ? chart_date_text(t, o.axis.zone) : chart_date_time_text(t, o.axis.zone);
    };
    std::map<std::size_t, std::vector<std::size_t>> by_cat; // category -> item indices
    for (std::size_t bi = 0; bi < lay.bars.size(); ++bi) {
        const RangeBarGlyph& g = lay.bars[bi];
        const RangeBarItem& src = spec.bars.series[g.series].items[g.item];
        MatrixItem it;
        it.key = (g.series << 32) | g.item;
        it.rect = g.rect;
        it.fill = src.color ? *src.color : c.series_color(g.series);
        it.radius = std::min(3.0f * s, std::min(g.rect.width, g.rect.height) * 0.25f);
        it.group = scene.items.size();
        it.hit = true;
        it.series = g.series;
        it.index = g.item;
        const std::string cat =
            g.category < spec.bars.categories.size() ? spec.bars.categories[g.category] : "";
        const std::string& sname = spec.bars.series[g.series].name;
        it.title = (spec.bars.series.size() > 1 && !sname.empty()) ? cat + ", " + sname : cat;
        if (!src.label.empty()) {
            it.title += it.title.empty() ? src.label : " (" + src.label + ")";
        }
        it.value_text = when(g.start) + " - " + when(g.end);
        if (o.data_labels && c.has_text()) {
            it.label = src.label;
        }
        by_cat[g.category].push_back(scene.items.size());
        scene.items.push_back(std::move(it));
    }
    // Keyboard: along a category by start, across categories by nearest start.
    const std::size_t along_prev = horiz ? 0 : 2;
    const std::size_t along_next = horiz ? 1 : 3;
    const std::size_t across_prev = horiz ? 2 : 0;
    const std::size_t across_next = horiz ? 3 : 1;
    const auto start_of = [&](std::size_t item) {
        const RangeBarGlyph& g = lay.bars[item]; // items and bars are 1:1 in this scene
        return g.start;
    };
    std::vector<std::size_t> cats;
    for (auto& [cat, ids] : by_cat) {
        std::stable_sort(ids.begin(), ids.end(),
                         [&](std::size_t a, std::size_t b) { return start_of(a) < start_of(b); });
        cats.push_back(cat);
        for (std::size_t k = 0; k < ids.size(); ++k) {
            scene.items[ids[k]].nav[along_prev] = k > 0 ? ids[k - 1] : kMatrixNone;
            scene.items[ids[k]].nav[along_next] = k + 1 < ids.size() ? ids[k + 1] : kMatrixNone;
        }
    }
    for (std::size_t ci = 0; ci < cats.size(); ++ci) {
        for (std::size_t item : by_cat[cats[ci]]) {
            for (int dir = -1; dir <= 1; dir += 2) {
                const auto next = static_cast<std::ptrdiff_t>(ci) + dir;
                if (next < 0 || next >= static_cast<std::ptrdiff_t>(cats.size())) {
                    continue;
                }
                std::size_t best = kMatrixNone;
                double best_d = 1.0e300;
                for (std::size_t other : by_cat[cats[static_cast<std::size_t>(next)]]) {
                    const double d = std::fabs(start_of(other) - start_of(item));
                    if (d < best_d) {
                        best_d = d;
                        best = other;
                    }
                }
                scene.items[item].nav[dir < 0 ? across_prev : across_next] = best;
            }
        }
    }
}

void build_range_area(Ctx& c, MatrixScene& scene) {
    const MatrixSpec& spec = c.spec;
    const MatrixOptions& o = spec.options;
    const float s = c.s();
    RangeAreaOptions ro;
    ro.curve = o.curve;
    ro.min = o.min;
    ro.max = o.max;
    ro.tick_amount = o.tick_amount;
    ro.area = Rect{0, 0, 100, 100};
    const RangeAreaLayout probe = layout_range_area(spec.area, ro);
    const int decimals = chart_tick_decimals(probe.ticks);
    float tick_w = 0.0f;
    for (double t : probe.ticks) {
        tick_w = std::max(tick_w, c.measure(tick_label(c, t, decimals), kTickPx));
    }
    Margins m;
    const float title_h = place_title(scene, c);
    m.top = std::max(kInset * s, title_h);
    if (c.has_text() && o.legend && spec.area.series.size() > 0) {
        std::vector<LegendItem> items;
        for (std::size_t i = 0; i < spec.area.series.size(); ++i) {
            const auto& ser = spec.area.series[i];
            items.push_back({ser.color ? *ser.color : c.series_color(i),
                             ser.name.empty() ? "Series " + std::to_string(i + 1) : ser.name});
        }
        m.top += place_legend_row(scene, c, items, m.top) + 4.0f * s;
    }
    m.left = kInset * s + (c.has_text() ? tick_w + 6.0f * s : 0.0f);
    m.right = kInset * s + (c.has_text() ? 12.0f * s : 0.0f);
    m.bottom = kInset * s + (c.has_text() ? kTickPx * 1.3f * s + 4.0f * s : 0.0f);
    scene.plot = plot_from(c, m);
    ro.area = scene.plot;
    const RangeAreaLayout lay = layout_range_area(spec.area, ro);
    scene.diagnostics = lay.diagnostics;
    const Rect plot = scene.plot;
    for (double t : lay.ticks) {
        const float y = range_area_value_to_pixel(lay, t);
        scene.guides.push_back({{plot.x, y}, {plot.right(), y}, false});
        add_label(scene, c, tick_label(c, t, decimals), plot.x - 6.0f * s,
                  y + c.ascent(kTickPx) * 0.4f, ChartTextAnchor::End, kTickPx, c.tp.muted);
    }
    scene.guides.push_back({{plot.x, plot.bottom()}, {plot.right(), plot.bottom()}, true});
    scene.guides.push_back({{plot.x, plot.y}, {plot.x, plot.bottom()}, true});
    auto cat_name = [&](std::size_t i) {
        return i < spec.area.categories.size() ? spec.area.categories[i] : std::to_string(i + 1);
    };
    float name_w = 0.0f;
    for (std::size_t i = 0; i < lay.categories; ++i) {
        name_w = std::max(name_w, c.measure(cat_name(i), kTickPx));
    }
    const float step =
        lay.categories > 1 ? plot.width / static_cast<float>(lay.categories - 1) : plot.width;
    const auto stride = static_cast<std::size_t>(
        std::max(1.0f, std::ceil((name_w + 8.0f * s) / std::max(step, 1.0f))));
    for (std::size_t i = 0; i < lay.categories; i += stride) {
        add_label(scene, c, cat_name(i), lay.x[i], plot.bottom() + 4.0f * s + c.ascent(kTickPx),
                  ChartTextAnchor::Middle, kTickPx, c.tp.muted);
    }
    scene.series_count = lay.series;
    scene.series_first.assign(lay.series, kMatrixNone);
    for (const RangeAreaPoint& p : lay.points) {
        const RangeAreaSeries& ser = spec.area.series[p.series];
        MatrixItem it;
        it.key = (p.series << 32) | p.index;
        it.shape = MatrixShape::BandPoint;
        it.rect = Rect{p.x, p.y_high, 0.0f, p.y_low - p.y_high};
        it.fill = ser.color ? *ser.color : c.series_color(p.series);
        it.group = p.series;
        it.hit = true;
        it.hover = MatrixHover::Lift;
        it.series = p.series;
        it.index = p.index;
        it.title = (ser.name.empty() ? "Series " + std::to_string(p.series + 1) : ser.name) + ", " +
                   cat_name(p.index);
        it.value_text = value_text(c, p.low) + " - " + value_text(c, p.high);
        if (scene.series_first[p.series] == kMatrixNone) {
            scene.series_first[p.series] = scene.items.size();
        }
        scene.items.push_back(std::move(it));
    }
    // Primary item of a series' hover: its first point. Keyboard: left/right along, up/down across.
    std::map<std::pair<std::size_t, std::size_t>, std::size_t> at;
    for (std::size_t i = 0; i < scene.items.size(); ++i) {
        scene.items[i].primary = scene.series_first[scene.items[i].series];
        at[{scene.items[i].series, scene.items[i].index}] = i;
    }
    for (std::size_t i = 0; i < scene.items.size(); ++i) {
        const std::size_t se = scene.items[i].series;
        const std::size_t ix = scene.items[i].index;
        const auto find = [&](std::size_t a, std::size_t b) {
            const auto it = at.find({a, b});
            return it == at.end() ? kMatrixNone : it->second;
        };
        scene.items[i].nav[0] = ix > 0 ? find(se, ix - 1) : kMatrixNone;
        scene.items[i].nav[1] = find(se, ix + 1);
        scene.items[i].nav[2] = se > 0 ? find(se - 1, ix) : kMatrixNone;
        scene.items[i].nav[3] = find(se + 1, ix);
    }
}

} // namespace tessera::ui::chart::matrix_detail
