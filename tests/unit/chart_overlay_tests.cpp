// SPDX-License-Identifier: MIT
//
// The chart interaction overlay (docs/design/chart-interaction.md section 8): the interactive
// legend layout (hidden entries, hit boxes), stable tween keys across a series toggle, the overlay
// shapes and runs (tooltip box placement, crosshair, markers, brush, reset button, light and
// dark), the controller's pointer routing over the legend and the reset button, and the raster
// that composites it. Block-font backend, recording rasterizer, explicit dt, no wall clock.

#include "chart_anim_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_legend.hpp"
#include "tessera/ui/chart/chart_overlay.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string_view>
#include <vector>

namespace {

using namespace tessera::ui::chart;
using tessera::test::chart_anim::RecordingRasterizer;
using tessera::test::chart_text::BlockBackend;
using tessera::test::chart_text::expect;
using tessera::test::chart_text::near;
using PointF = tessera::rendering::path::PointF;
using Rect = tessera::rendering::rhi::Rect;

constexpr std::uint32_t kW = 400;
constexpr std::uint32_t kH = 240;

BlockBackend g_backend;

ChartTextContext ctx() {
    return {&g_backend, 1.0f};
}

ChartSpec bars(bool dark = false) {
    ChartSpec s;
    s.type = ChartType::Bar;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    s.series = {{"Sales", {10, 20, 15, 5}, {}}, {"Cost", {5, 8, 12, 3}, {}}};
    s.options.zoom.enabled = true;
    s.options.selection.enabled = true;
    s.options.animations.enabled = false;
    s.options.tooltip.shared = true;
    s.options.theme.mode = dark ? ChartThemeMode::Dark : ChartThemeMode::Light;
    return s;
}

ChartSpec lines() {
    ChartSpec s = bars();
    s.type = ChartType::Line;
    return s;
}

bool inside(const Rect& r, float w, float h) {
    return r.x >= 0.0f && r.y >= 0.0f && r.right() <= w && r.bottom() <= h;
}

bool has_run(const ChartOverlayDraw& d, std::string_view text) {
    return std::ranges::any_of(d.runs, [&](const ChartTextRun& r) { return r.text == text; });
}

// A controller with a stand-in raster: whatever it pushes is laid out with text and fed back.
struct Rig {
    ChartInteraction in;
    ChartSpec drawn;
    OptionsChartScene scene;

    explicit Rig(ChartSpec spec)
        : in(std::move(spec)) {
        in.set_text_context(ctx());
        redraw();
    }
    void redraw() {
        (void)in.consume_dirty();
        drawn = in.effective_spec();
        const ChartTextContext c = ctx();
        scene = build_options_chart_scene(drawn, kW, kH, &c);
        in.set_drawn(&drawn, &scene);
    }
    [[nodiscard]] PointF legend_centre(std::size_t entry) const {
        const Rect& r = scene.text.legend_hits[entry].rect;
        return {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    }
    [[nodiscard]] PointF plot_centre() const {
        return {scene.plot.x + scene.plot.width * 0.5f, scene.plot.y + scene.plot.height * 0.5f};
    }
    [[nodiscard]] PointF reset_centre() const {
        const Rect r = chart_reset_button_rect(drawn, scene, ctx());
        return {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    }
};

void legend_layout_and_keys() {
    const ChartSpec full = bars();
    ChartLegendState state(full.series.size());
    const ChartSpec all = apply_legend(full, state);
    expect(all.options.legend.entries.size() == 2 && !all.options.legend.entries[0].hidden,
           "the legend entries list every series");
    expect(all.series[0].key == static_cast<std::size_t>(-1) &&
               options_chart_series_id(all, 1) == 1 && options_chart_series_slot(all, 1) == 1,
           "with nothing hidden the series keep their index as identity");

    expect(state.set_hidden(0, true), "hide series 0");
    const ChartSpec one = apply_legend(full, state);
    expect(one.series.size() == 1 && one.options.legend.entries.size() == 2 &&
               one.options.legend.entries[0].hidden,
           "hidden series stay in the legend entries");
    expect(options_chart_series_id(one, 0) == 1 && options_chart_series_slot(one, 1) == 0 &&
               !options_chart_series_slot(one, 0).has_value(),
           "the remaining series keeps the tween identity of its developer index");

    const ChartTextContext c = ctx();
    const OptionsChartScene scene = build_options_chart_scene(one, kW, kH, &c);
    expect(scene.text.legend_hits.size() == 2 && scene.text.strikes.size() == 1,
           "two clickable entries, one strike for the hidden name");
    const Rect& a = scene.text.legend_hits[0].rect;
    const Rect& b = scene.text.legend_hits[1].rect;
    expect(a.right() <= b.x + 0.01f && a.width > 20.0f && inside(a, kW, kH) && inside(b, kW, kH),
           "the hit boxes are side by side and inside the raster");
    expect(chart_legend_hit(scene, {a.x + 2, a.y + a.height * 0.5f}) == 0 &&
               chart_legend_hit(scene, {b.x + 2, b.y + b.height * 0.5f}) == 1 &&
               !chart_legend_hit(scene, {1, 1}).has_value(),
           "a point maps to its legend entry");
    expect(scene.text.swatches.size() == 2 && scene.text.swatches[0].color.a < 100 &&
               scene.text.swatches[1].color.a == 255,
           "the hidden swatch is a ghost");
    const ChartTextRun* hidden_name = nullptr;
    for (const ChartTextRun& r : scene.text.runs) {
        if (r.text == "Sales") {
            hidden_name = &r;
        }
    }
    expect(hidden_name != nullptr && hidden_name->color.r == 71 && hidden_name->color.g == 85,
           "the hidden name uses the muted colour");

    // A chart without a controller keeps its old legend: no entries, one per series.
    const OptionsChartScene plain = build_options_chart_scene(full, kW, kH, &c);
    expect(plain.text.legend_hits.size() == 2 && plain.text.strikes.empty(),
           "a plain spec has hit boxes and no strikes");
}

void overlay_tooltip_and_theme() {
    Rig rig(bars());
    expect(rig.in.pointer_move(rig.plot_centre()), "the pointer over the plot shows a tooltip");
    const ChartOverlayModel model = rig.in.overlay_model();
    expect(model.tooltip.visible && !model.zoomed && !model.selection && model.markers.empty(),
           "a bar tooltip has no markers and no brush");
    const ChartOverlayDraw d = build_chart_overlay(rig.drawn, rig.scene, model, ctx(), kW, kH);
    expect(has_run(d, "Sales") && has_run(d, "Cost") && has_run(d, model.tooltip.title) &&
               d.tooltip_box.width > 40.0f && inside(d.tooltip_box, kW, kH),
           "the tooltip lists the title and every series inside the raster");

    // Near the bottom-right corner the box flips to the other side of the anchor and stays inside.
    ChartOverlayModel corner = model;
    corner.tooltip.position = {kW - 1.0f, kH - 1.0f};
    const ChartOverlayDraw flipped =
        build_chart_overlay(rig.drawn, rig.scene, corner, ctx(), kW, kH);
    expect(inside(flipped.tooltip_box, kW, kH) && flipped.tooltip_box.right() <= kW - 1.0f &&
               flipped.tooltip_box.bottom() <= kH - 1.0f,
           "the tooltip flips and clamps at the corner");
    corner.tooltip.position = {1.0f, 1.0f};
    expect(inside(build_chart_overlay(rig.drawn, rig.scene, corner, ctx(), kW, kH).tooltip_box, kW,
                  kH),
           "and at the origin");

    // Light and dark pick their own text colours.
    Rig dark(bars(true));
    (void)dark.in.pointer_move(dark.plot_centre());
    const ChartOverlayDraw dd =
        build_chart_overlay(dark.drawn, dark.scene, dark.in.overlay_model(), ctx(), kW, kH);
    const auto text_color = [](const ChartOverlayDraw& draw) {
        for (const ChartTextRun& r : draw.runs) {
            if (r.text == "Sales") {
                return r.color;
            }
        }
        return tessera::rendering::path::Rgba8{};
    };
    expect(text_color(d).r == 15 && text_color(dd).r == 226,
           "light text is dark, dark text is light");

    // Without a text backend the tooltip box is omitted; the band still draws.
    const ChartOverlayDraw bare = build_chart_overlay(rig.drawn, rig.scene, model, {}, kW, kH);
    expect(bare.runs.empty() && bare.tooltip_box.width == 0.0f && bare.shapes.size() == 1,
           "no backend: just the category band");
    expect(build_chart_overlay(rig.drawn, rig.scene, {}, ctx(), kW, kH).empty(),
           "an empty model draws nothing");
}

void markers_and_crosshair() {
    Rig rig(lines());
    const PointF p = rig.scene.line_points[0][1];
    expect(rig.in.pointer_move({p.x, p.y}), "hover a line point");
    const ChartOverlayModel model = rig.in.overlay_model();
    expect(model.markers.size() == 2 && model.tooltip.crosshair.vertical,
           "a shared line tooltip marks every series at the category");
    const ChartOverlayDraw d = build_chart_overlay(rig.drawn, rig.scene, model, {}, kW, kH);
    expect(d.shapes.size() == 1 + 2 * model.markers.size(),
           "one crosshair line and a ring plus a dot per marker");
    expect(near(model.markers[0].center.x, p.x) && near(model.markers[0].center.y, p.y),
           "the marker sits on the datum");
    expect(same_chart_overlay(model, model) && !same_chart_overlay(model, ChartOverlayModel{}),
           "model comparison");
}

void legend_routing() {
    Rig rig(bars());
    std::vector<ChartLegendEvent> clicks;
    ChartEvents ev;
    ev.on_legend_click = [&](const ChartLegendEvent& e) { clicks.push_back(e); };
    rig.in.set_events(ev);
    expect(rig.in.pointer_move(rig.plot_centre()) && rig.in.overlay_model().tooltip.visible,
           "tooltip over the plot");
    expect(rig.in.pointer_move(rig.legend_centre(1)) && rig.in.legend().highlighted() == 1 &&
               !rig.in.overlay_model().tooltip.visible,
           "over the legend: the entry is highlighted and the tooltip hides");
    expect(rig.in.consume_dirty(), "the highlight dims the other series");
    expect(rig.in.pointer_leave() && !rig.in.legend().highlighted().has_value(),
           "leaving clears the highlight");
    rig.redraw();

    expect(rig.in.click(rig.legend_centre(0)) && rig.in.legend().hidden(0) && clicks.size() == 1 &&
               clicks[0].series_index == 0 && clicks[0].hidden,
           "clicking an entry hides the series and fires legendClick");
    rig.redraw();
    expect(rig.in.effective_spec().series.size() == 1 && rig.scene.text.legend_hits.size() == 2 &&
               rig.scene.text.strikes.size() == 1,
           "the series is gone from the chart, still in the legend");
    expect(!rig.in.click(rig.legend_centre(1)) && !rig.in.legend().hidden(1),
           "the last visible series cannot be hidden");
    expect(rig.in.click(rig.legend_centre(0)) && !rig.in.legend().hidden(0),
           "clicking the ghost entry shows the series again");
    rig.redraw();
    expect(rig.in.effective_spec().series.size() == 2, "both series are drawn");

    ChartSpec off = bars();
    off.options.legend.on_item_click = ChartLegendItemClick::None;
    Rig inert(off);
    expect(!inert.in.click(inert.legend_centre(0)) && !inert.in.legend().hidden(0),
           "onItemClick none leaves the series alone");
}

void zoom_reset_and_brush() {
    Rig rig(bars());
    expect(!rig.in.overlay_model().zoomed, "no reset button before a zoom");
    expect(!build_chart_overlay(rig.drawn, rig.scene, rig.in.overlay_model(), ctx(), kW, kH)
                .reset_button.width,
           "and none is drawn");
    expect(rig.in.wheel(rig.plot_centre(), 3.0), "zoom in");
    rig.redraw();
    ChartOverlayModel model = rig.in.overlay_model();
    expect(model.zoomed, "zoomed: the reset button is part of the model");
    const ChartOverlayDraw d = build_chart_overlay(rig.drawn, rig.scene, model, ctx(), kW, kH);
    expect(has_run(d, kChartResetLabel) && d.reset_button.right() <= rig.scene.plot.right() &&
               d.reset_button.y >= rig.scene.plot.y &&
               d.reset_button.x > rig.scene.plot.x + rig.scene.plot.width * 0.5f,
           "the button sits in the top-right of the plot");
    expect(!model.reset_hot && rig.in.pointer_move(rig.reset_centre()) &&
               rig.in.overlay_model().reset_hot && !rig.in.overlay_model().tooltip.visible,
           "hovering the button heats it and hides the tooltip");
    expect(rig.in.click(rig.reset_centre()), "clicking it resets the zoom");
    rig.redraw();
    expect(!rig.in.viewport().zoomed() && !rig.in.overlay_model().zoomed &&
               rig.in.effective_spec().series[0].data.size() == 4,
           "the full data is back and the button is gone");

    // Brush: a sweep drag makes the selection rectangle appear.
    (void)rig.in.pointer_leave();
    rig.in.set_drag_mode(ChartDragMode::Select);
    const PointF c = rig.plot_centre();
    const float w = rig.scene.plot.width;
    expect(rig.in.drag_begin({c.x - w * 0.25f, c.y}) && rig.in.drag_move({c.x + w * 0.25f, c.y}),
           "sweep");
    const auto range = rig.in.overlay_model().selection;
    expect(range && range->first < range->second && range->second - range->first > w * 0.3f,
           "the brush range is in the model, in raster pixels");
    const ChartOverlayDraw brush =
        build_chart_overlay(rig.drawn, rig.scene, rig.in.overlay_model(), {}, kW, kH);
    expect(brush.shapes.size() == 3, "wash, edges and grips");
    expect(rig.in.drag_end(c), "end the sweep");
}

// A raster that keeps the shapes it was asked to draw.
void raster_composites_overlay() {
    RecordingRasterizer rec;
    OptionsChartConfig config;
    config.width = kW;
    config.height = kH;
    config.spec = lines();
    config.text = ctx();
    OptionsChartRaster raster(rec, config);
    (void)raster.update();
    const std::size_t base = rec.drawn.size();
    const int calls = rec.calls;
    expect(!raster.update().changed && rec.calls == calls, "an idle raster draws nothing");

    ChartOverlayModel model;
    model.markers.push_back({{100.0f, 100.0f}, 4.0f, {200, 30, 30, 255}});
    expect(raster.set_overlay(model) && !raster.set_overlay(model),
           "a changed overlay invalidates, an equal one does not");
    rec.clear();
    expect(raster.update().changed && rec.drawn.size() == base + 2,
           "the marker adds a ring and a dot over the chart");
    expect(raster.set_overlay({}), "clearing the overlay invalidates");
    rec.clear();
    (void)raster.update();
    expect(rec.drawn.size() == base, "and the chart is exactly what it was");
}

// Hiding a series tweens the others by identity and honours reduced motion.
void legend_toggle_tween() {
    const ChartSpec full = bars();
    ChartSpec animated = full;
    animated.options.animations.enabled = true;
    ChartLegendState state(full.series.size());
    (void)state.set_hidden(0, true);
    const ChartSpec one = apply_legend(animated, state);

    const auto run = [&](bool reduced) {
        RecordingRasterizer rec;
        OptionsChartConfig config;
        config.width = kW;
        config.height = kH;
        config.spec = animated;
        config.text = ctx();
        auto raster = std::make_unique<OptionsChartRaster>(rec, config);
        raster->set_reduced_motion(reduced);
        (void)raster->update();
        (void)raster->advance(5000.0);
        (void)raster->update();
        expect(!raster->animating(), "settled before the toggle");
        expect(raster->set_spec(one), "the filtered spec is accepted");
        (void)raster->update();
        return raster;
    };
    const auto moving = run(false);
    expect(moving->animating(), "hiding a series animates the rest");
    bool stable_series1 = false;
    bool series0_left = true;
    for (const ChartTweenRecord& r : moving->tween().records()) {
        const std::size_t series = r.key / kOptionsChartKeyStride;
        stable_series1 =
            stable_series1 || (series == 1 && r.life != ChartTweenRecord::Life::Leaving);
        series0_left = series0_left && (series != 0 || r.life == ChartTweenRecord::Life::Leaving);
    }
    expect(stable_series1 && series0_left,
           "series 1 keeps its tween keys and series 0 leaves (no morph into slot 0)");
    expect(!run(true)->animating(), "reduced motion shows the end state at once");
}

} // namespace

int main() {
    legend_layout_and_keys();
    overlay_tooltip_and_theme();
    markers_and_crosshair();
    legend_routing();
    zoom_reset_and_brush();
    raster_composites_overlay();
    legend_toggle_tween();
    return tessera::test::chart_text::g_failures == 0 ? 0 : 1;
}
