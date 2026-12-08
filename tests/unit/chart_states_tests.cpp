// SPDX-License-Identifier: MIT
// Hover and selection states of the options chart (options.states, parity doc sections 3 and 5):
// the colour filters and dim factors as a unit, the hover filter and dim of bars, the active
// (selection) state, the hover marker of line points, the tweened series highlight (legend hover),
// and validation. Explicit dt, no wall clock. Pixels: tests/gpu/chart_states_golden_tests.cpp.

#include "chart_anim_support.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_states.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {

using namespace tessera::test::chart_anim;

constexpr std::uint32_t kW = 200;
constexpr std::uint32_t kH = 108;

chart::ChartSpec bar_spec(std::size_t series = 1) {
    chart::ChartSpec spec;
    spec.type = chart::ChartType::Bar;
    for (std::size_t s = 0; s < series; ++s) {
        spec.series.push_back({"S" + std::to_string(s + 1), {10, 20, 15, 5}, {}});
    }
    spec.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    spec.options.animations = linear_animations();
    return spec;
}

chart::ChartSpec line_spec() {
    chart::ChartSpec spec;
    spec.type = chart::ChartType::Line;
    spec.series = {{"A", {10, 30, 20, 40}, {}}, {"B", {5, 15, 25, 10}, {}}};
    spec.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    spec.options.animations = linear_animations();
    return spec;
}

chart::OptionsChartConfig config_for(const chart::ChartSpec& spec) {
    chart::OptionsChartConfig c;
    c.width = kW;
    c.height = kH;
    c.spec = spec;
    return c;
}

void settle(chart::OptionsChartRaster& raster) {
    (void)raster.update();
    (void)raster.advance(5000.0);
    (void)raster.update();
}

path::PointF center_of(const chart::ChartBarRect& bar) {
    return {bar.rect.x + 0.5f * bar.rect.width, bar.rect.y + 0.5f * bar.rect.height};
}

int count_fill(const std::vector<path::PathShape>& shapes, path::Rgba8 c) {
    return static_cast<int>(std::ranges::count_if(shapes, [&](const path::PathShape& s) {
        return s.paint.fill && s.paint.fill->r == c.r && s.paint.fill->g == c.g &&
               s.paint.fill->b == c.b && s.paint.fill->a == c.a;
    }));
}

int count_alpha(const std::vector<path::PathShape>& shapes, std::uint8_t a) {
    return static_cast<int>(std::ranges::count_if(
        shapes, [&](const path::PathShape& s) { return s.paint.fill && s.paint.fill->a == a; }));
}

// The bounding box of a shape's points.
struct Box {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
};
Box box_of(const path::PathShape& s) {
    Box b;
    const auto add = [&](path::PointF p) {
        b.x0 = std::min(b.x0, p.x);
        b.y0 = std::min(b.y0, p.y);
        b.x1 = std::max(b.x1, p.x);
        b.y1 = std::max(b.y1, p.y);
    };
    for (const path::PathSegment& g : s.path.segments) {
        switch (g.kind) {
        case path::SegmentKind::move_to:
        case path::SegmentKind::line_to:
            add(g.p0);
            break;
        case path::SegmentKind::quad_to:
            add(g.p0);
            add(g.p1);
            break;
        case path::SegmentKind::cubic_to:
            add(g.p0);
            add(g.p1);
            add(g.p2);
            break;
        case path::SegmentKind::close:
            break;
        }
    }
    return b;
}

void tint_and_dim_unit() {
    using chart::ChartStateFilter;
    const path::Rgba8 c{100, 150, 200, 255};
    const path::Rgba8 light = chart::chart_apply_tint(c, 0.5f);
    expect(light.r == 178 && light.g == 203 && light.b == 228 && light.a == 255,
           "lighten mixes half way to white and keeps alpha");
    const path::Rgba8 dark = chart::chart_apply_tint(c, -0.5f);
    expect(dark.r == 50 && dark.g == 75 && dark.b == 100, "darken mixes half way to black");
    const path::Rgba8 same = chart::chart_apply_tint(c, 0.0f);
    expect(same.r == 100 && same.g == 150 && same.b == 200, "tint 0 is the colour");
    const path::Rgba8 white = chart::chart_apply_tint({10, 20, 30, 128}, 1.0f);
    expect(white.r == 255 && white.g == 255 && white.b == 255 && white.a == 128,
           "tint 1 reaches white and keeps a translucent alpha");

    chart::ChartStateStyle style;
    expect(chart::chart_state_tint(style, 1.0f) == 0.0f, "a None filter gives no tint");
    style.filter = ChartStateFilter::Lighten;
    style.value = 0.4f;
    expect(near(chart::chart_state_tint(style, 0.5f), 0.2) &&
               near(chart::chart_state_tint(style, 1.0f), 0.4),
           "the tint follows the emphasis strength");
    style.filter = ChartStateFilter::Darken;
    expect(near(chart::chart_state_tint(style, 1.0f), -0.4), "darken is negative");
    style.dim_others = 0.2f;
    expect(near(chart::chart_state_dim(style, 0.0f), 1.0) &&
               near(chart::chart_state_dim(style, 1.0f), 0.2) &&
               near(chart::chart_state_dim(style, 0.5f), 0.6),
           "the dim goes from 1 to dim_others with the strength");
    style.dim_others = std::nanf("");
    expect(chart::chart_state_dim(style, 1.0f) == 1.0f, "a non-finite dim is off");

    chart::ChartSelection sel;
    expect(sel.toggle(7, false) && sel.contains(7), "a click selects");
    expect(sel.toggle(3, false) && !sel.contains(7) && sel.contains(3),
           "single selection replaces");
    expect(sel.toggle(3, false) && sel.empty(), "a click on the selected item clears it");
    expect(sel.toggle(5, true) && sel.toggle(2, true) && sel.keys().size() == 2 &&
               sel.keys()[0] == 2 && sel.keys()[1] == 5,
           "multiple selection keeps a sorted set");
    expect(sel.toggle(5, true) && sel.keys().size() == 1, "and a click on a member removes it");
    expect(!sel.set({2}) && sel.set({9, 4, 4}) && sel.keys().size() == 2, "set sorts and dedups");
    expect(sel.clear() && !sel.clear(), "clear reports a change once");
}

void hover_filter_and_dim() {
    chart::ChartSpec spec = bar_spec();
    spec.options.states.hover = {chart::ChartStateFilter::Lighten, 0.3f, 0.4f};
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(spec));
    settle(raster);
    const chart::OptionsChartPalette pal = chart::options_chart_palette(spec.options);
    const chart::ChartBarRect bar = raster.scene().bars[1];
    expect(raster.set_hover_point(center_of(bar)), "hovering a bar");
    (void)raster.advance(75.0);
    rec.clear();
    (void)raster.update();
    // Half emphasis: tint 0.15, the others at 1 + (0.4 - 1) * 0.5 = 0.7 opacity.
    expect(count_fill(rec.drawn, chart::chart_apply_tint(pal.series[0], 0.15f)) == 1,
           "the hovered bar is lightened by half the filter value at half emphasis");
    expect(count_alpha(rec.drawn, 179) == 3, "the three other bars are at 70% opacity");
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update();
    expect(count_fill(rec.drawn, chart::chart_apply_tint(pal.series[0], 0.3f)) == 1 &&
               count_alpha(rec.drawn, 102) == 3,
           "at full emphasis the filter and the dim are at full strength");
    expect(!raster.update().changed, "a held hover redraws nothing more");

    (void)raster.clear_hover();
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update();
    RecordingRasterizer still;
    chart::ChartSpec plain = spec;
    plain.options.animations = chart::chart_animations_off();
    chart::OptionsChartRaster reference(still, config_for(plain));
    (void)reference.update();
    expect(fingerprint(rec.drawn) == fingerprint(still.drawn),
           "leaving the bar restores the static scene bit for bit");

    // The default record has no filter and no dim: the hovered bar only grows.
    chart::ChartSpec defaults = bar_spec();
    RecordingRasterizer rec2;
    chart::OptionsChartRaster grown(rec2, config_for(defaults));
    settle(grown);
    (void)grown.set_hover_point(center_of(grown.scene().bars[1]));
    (void)grown.advance(500.0);
    rec2.clear();
    (void)grown.update();
    expect(count_fill(rec2.drawn, pal.series[0]) == 1 && count_alpha(rec2.drawn, 255) == 1,
           "without options.states every bar keeps the series colour in one shape");
}

void selection_state() {
    chart::ChartSpec spec = bar_spec();
    spec.options.states.active = {chart::ChartStateFilter::Darken, 0.2f, 0.5f};
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(spec));
    settle(raster);
    const chart::OptionsChartPalette pal = chart::options_chart_palette(spec.options);
    const auto& bars = raster.scene().bars;
    const std::size_t key1 = chart::options_chart_key(bars[1].series, bars[1].category);
    const std::size_t key2 = chart::options_chart_key(bars[2].series, bars[2].category);
    expect(!raster.toggle_select_point({1.0f, 1.0f}), "a click on nothing selects nothing");
    expect(raster.toggle_select_point(center_of(bars[1])) && raster.selected_keys().size() == 1 &&
               raster.selected_keys()[0] == key1,
           "a click selects the bar");
    rec.clear();
    expect(raster.update().changed, "the selection redraws once");
    expect(count_fill(rec.drawn, chart::chart_apply_tint(pal.series[0], -0.2f)) == 1 &&
               count_alpha(rec.drawn, 128) == 3,
           "the selected bar is darkened and the others dim to the active dim_others");
    expect(!raster.animating() && !raster.update().changed,
           "a held selection is idle: no tween, no redraw");

    expect(raster.toggle_select_point(center_of(bars[2])) && raster.selected_keys().size() == 1 &&
               raster.selected_keys()[0] == key2,
           "single selection replaces the selected bar");
    spec.options.states.allow_multiple_selection = true;
    expect(raster.set_spec(spec), "allow_multiple_selection reaches the raster");
    (void)raster.update();
    expect(raster.toggle_select_point(center_of(bars[1])) && raster.selected_keys().size() == 2,
           "multiple selection adds");
    rec.clear();
    (void)raster.update();
    expect(count_fill(rec.drawn, chart::chart_apply_tint(pal.series[0], -0.2f)) == 2,
           "both selected bars carry the active filter");
    expect(raster.toggle_select_point(center_of(bars[1])) && raster.selected_keys().size() == 1,
           "a second click on a selected bar clears it");

    expect(raster.set_selected_keys({key1, key2, key1}) && raster.selected_keys().size() == 2 &&
               !raster.set_selected_keys({key2, key1}),
           "keys can be set, deduped and compared");
    expect(raster.clear_selection() && !raster.clear_selection(), "clear");
    (void)raster.advance(1000.0);
    rec.clear();
    (void)raster.update();
    RecordingRasterizer still;
    chart::ChartSpec plain = spec;
    plain.options.animations = chart::chart_animations_off();
    chart::OptionsChartRaster reference(still, config_for(plain));
    (void)reference.update();
    expect(fingerprint(rec.drawn) == fingerprint(still.drawn),
           "clearing the selection restores the static scene");
}

void line_hover_marker() {
    chart::ChartSpec spec = line_spec();
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(spec));
    settle(raster);
    const std::size_t before = [&] {
        rec.clear();
        raster.invalidate();
        (void)raster.update();
        return rec.drawn.size();
    }();
    const path::PointF p = raster.scene().line_points[0][1];
    expect(!raster.set_hover_point({p.x + 60.0f, p.y + 60.0f}), "far from any point: no hover");
    expect(raster.set_hover_point({p.x + 3.0f, p.y - 2.0f}) &&
               raster.hovered_key() == chart::options_chart_key(0, 1),
           "a pointer near a line point hovers it");
    (void)raster.advance(75.0);
    rec.clear();
    (void)raster.update();
    expect(rec.drawn.size() == before + 2, "the hovered point gets a ring and a dot");
    const Box dot = box_of(rec.drawn.back());
    expect(near((dot.x0 + dot.x1) * 0.5, p.x, 0.01) && near((dot.y0 + dot.y1) * 0.5, p.y, 0.01),
           "the dot is centred on the point");
    expect(near((dot.x1 - dot.x0) * 0.5, 3.0 + 3.0 * 0.5, 0.01),
           "the dot grows with the emphasis: 3 px plus 3 px at half");
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update();
    const Box full = box_of(rec.drawn.back());
    expect(near((full.x1 - full.x0) * 0.5, 6.0, 0.01), "full emphasis is 6 px");
    expect(!raster.animating() && !raster.update().changed, "the held marker is idle");

    // Hover dims the other series when asked.
    spec.options.states.hover.dim_others = 0.3f;
    expect(raster.set_spec(spec), "states on a line chart");
    (void)raster.update();
    (void)raster.advance(500.0);
    (void)raster.update();
    rec.clear();
    raster.invalidate();
    (void)raster.update();
    const auto dim_strokes = std::ranges::count_if(rec.drawn, [](const path::PathShape& s) {
        return s.paint.stroke && s.paint.stroke->color.a == 77; // 0.3 * 255
    });
    expect(dim_strokes == 1, "the other series' line is at the dim opacity");

    expect(raster.clear_hover() && raster.advance(500.0), "leaving eases the marker out");
    rec.clear();
    (void)raster.update();
    RecordingRasterizer still;
    chart::ChartSpec plain = spec;
    plain.options.animations = chart::chart_animations_off();
    chart::OptionsChartRaster reference(still, config_for(plain));
    (void)reference.update();
    expect(fingerprint(rec.drawn) == fingerprint(still.drawn),
           "after leaving, the frame equals the static line chart");
}

void series_highlight() {
    chart::ChartSpec spec = bar_spec(2);
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(spec));
    settle(raster);
    expect(!raster.set_series_highlight(5), "a series out of range is refused");
    expect(raster.set_series_highlight(0) && raster.series_highlight() == 0u &&
               !raster.set_series_highlight(0),
           "highlighting series 0");
    expect(raster.animating(), "the highlight eases: the loop wants frames");
    (void)raster.advance(75.0);
    rec.clear();
    (void)raster.update();
    // Half way: 1 + (0.35 - 1) * 0.5 = 0.675 -> 172 of 255 on the other series' four bars.
    expect(count_alpha(rec.drawn, 172) == 4, "halfway the other series is at 67.5%");
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update();
    expect(count_alpha(rec.drawn, 89) == 4 && !raster.animating(),
           "at the end the other series is at 35% and the chart is idle again");
    expect(raster.set_series_highlight(std::nullopt) && !raster.series_highlight().has_value(),
           "clearing eases back");
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update();
    RecordingRasterizer still;
    chart::ChartSpec plain = spec;
    plain.options.animations = chart::chart_animations_off();
    chart::OptionsChartRaster reference(still, config_for(plain));
    (void)reference.update();
    expect(fingerprint(rec.drawn) == fingerprint(still.drawn), "the cleared highlight is static");

    raster.set_reduced_motion(true);
    expect(raster.set_series_highlight(1) && !raster.animating(),
           "reduced motion highlights at once");
    rec.clear();
    (void)raster.update();
    expect(count_alpha(rec.drawn, 89) == 4, "and draws the end state");

    chart::ChartSpec off = bar_spec(2);
    off.options.animations = chart::chart_animations_off();
    chart::OptionsChartRaster plain_raster(rec, config_for(off));
    (void)plain_raster.update();
    expect(plain_raster.set_series_highlight(0) && !plain_raster.animating(),
           "animations off highlights at once");
}

void validation() {
    chart::ChartSpec spec = bar_spec();
    spec.options.states.hover.value = 2.0f;
    spec.options.states.active.dim_others = -0.1f;
    int errors = 0;
    for (const chart::ChartDiagnostic& d : chart::validate_chart_options(spec)) {
        errors +=
            d.code == "TESSERA_CHART_STATES" && d.severity == chart::ChartDiagnosticSeverity::Error
                ? 1
                : 0;
    }
    expect(errors == 2, "an out-of-range state value and dim are errors");
    expect(!chart::has_chart_errors(chart::validate_chart_options(bar_spec())),
           "the defaults are valid");
}

} // namespace

int main() {
    tint_and_dim_unit();
    hover_filter_and_dim();
    selection_state();
    line_hover_marker();
    series_highlight();
    validation();
    return finish("chart_states");
}
