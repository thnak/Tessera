// SPDX-License-Identifier: MIT
// Hover emphasis of the options chart (bars, scatter, bubble) and the ChartSurface hover entry
// points (parity doc section 3 and 5): the probe units pick the item, ChartTween::set_hover tweens
// its emphasis, the drawn shape grows, a held hover redraws nothing more, and leaving restores the
// static scene bit for bit. Explicit dt, no wall clock.

#include "chart_anim_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_options.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/chart/options_chart.hpp"
#include "tessera/ui/chart/options_chart_animation.hpp"
#include "tessera/ui/dirty.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace tessera::test::chart_anim;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kW = 200;
constexpr std::uint32_t kH = 108;

chart::ChartSpec bar_spec(bool animated) {
    chart::ChartSpec spec;
    spec.type = chart::ChartType::Bar;
    spec.series = {{"S1", {10, 20, 15, 5}, {}}};
    spec.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    spec.options.animations = animated ? linear_animations() : chart::chart_animations_off();
    return spec;
}

chart::ChartSpec scatter_spec(bool animated) {
    chart::ChartSpec spec;
    spec.type = chart::ChartType::Scatter;
    spec.series = {{"A", {}, {{1, 2}, {2, 5}, {3, 3}}}, {"B", {}, {{1.5, 4}, {2.5, 1}}}};
    spec.options.animations = animated ? linear_animations() : chart::chart_animations_off();
    return spec;
}

chart::OptionsChartConfig config_for(const chart::ChartSpec& spec) {
    chart::OptionsChartConfig c;
    c.width = kW;
    c.height = kH;
    c.spec = spec;
    return c;
}

std::vector<float> static_fingerprint(const chart::ChartSpec& spec) {
    chart::ChartSpec still = spec;
    still.options.animations = chart::chart_animations_off();
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(still));
    (void)raster.update();
    return fingerprint(rec.drawn);
}

// A drawn chart whose initial grow has finished.
void settle(chart::OptionsChartRaster& raster) {
    (void)raster.update();
    (void)raster.advance(5000.0);
    (void)raster.update();
}

float emphasis_of(const chart::OptionsChartRaster& raster, std::size_t key) {
    for (const chart::ChartTweenRecord& r : raster.tween().records()) {
        if (r.key == key) {
            return r.emphasis;
        }
    }
    return -1.0f;
}

bool has_x(const std::vector<path::PathShape>& shapes, float x) {
    return std::ranges::any_of(shapes, [&](const path::PathShape& s) {
        return std::ranges::any_of(
            s.path.segments, [&](const path::PathSegment& g) { return near(g.p0.x, x, 1e-3); });
    });
}

void bar_hover() {
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(bar_spec(true)));
    expect(!raster.set_hover_point({50.0f, 50.0f}), "no hover before the first update");
    settle(raster);
    const chart::ChartBarRect bar = raster.scene().bars[1];
    const path::PointF mid{bar.rect.x + 0.5f * bar.rect.width, bar.rect.y + 0.5f * bar.rect.height};
    const std::size_t key = chart::options_chart_key(bar.series, bar.category);
    expect(raster.set_hover_point(mid) && raster.hovered_key() == key,
           "a point on a bar hovers it");
    expect(!raster.set_hover_point(mid), "the same bar again changes nothing");
    expect(raster.animating(), "the hover tween wants frames");
    (void)raster.advance(75.0);
    rec.clear();
    expect(raster.update().changed && near(emphasis_of(raster, key), 0.5) &&
               near(emphasis_of(raster, chart::options_chart_key(0, 0)), 0.0),
           "halfway the hovered bar has half emphasis and the others none");
    expect(has_x(rec.drawn, bar.rect.x - 1.0f),
           "the bar grows by 1 px (half of 2 px) on each side");
    (void)raster.advance(200.0);
    rec.clear();
    expect(!raster.animating() && raster.update().changed && has_x(rec.drawn, bar.rect.x - 2.0f),
           "the held hover is drawn at full emphasis though the tween is idle");
    expect(!raster.update().changed, "a held hover redraws nothing more");
    expect(fingerprint(rec.drawn) != static_fingerprint(bar_spec(true)),
           "and it differs from static");

    expect(raster.set_hover_point({0.0f, 0.0f}) && !raster.hovered_key().has_value(),
           "a point off every bar clears the hover");
    (void)raster.advance(500.0);
    rec.clear();
    (void)raster.update();
    expect(!raster.tween().has_emphasis() &&
               fingerprint(rec.drawn) == static_fingerprint(bar_spec(true)),
           "after the fade out the scene equals the static chart bit for bit");
    expect(!raster.clear_hover(), "clearing an absent hover is a no-op");
}

void scatter_hover() {
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(scatter_spec(true)));
    settle(raster);
    const chart::OptionsChartScene& scene = raster.scene();
    const std::size_t pick = scene.marks.size() - 1; // series B's last point
    const std::size_t key =
        chart::options_chart_key(scene.mark_series[pick], scene.marks[pick].index);
    expect(scene.mark_series[pick] == 1U && raster.set_hover_point(scene.marks[pick].center) &&
               raster.hovered_key() == key,
           "the probe maps a mark to its series and point key");
    (void)raster.advance(150.0);
    rec.clear();
    (void)raster.update();
    const chart::ChartScatterMark& mark = scene.marks[pick];
    expect(near(emphasis_of(raster, key), 1.0) &&
               has_x(rec.drawn, mark.center.x + mark.radius + 2.0f),
           "the hovered mark's radius grows by 2 px at full emphasis");
    expect(raster.set_hover_point(scene.marks[0].center) && raster.hovered_key() != key,
           "moving to another mark retargets the hover");
    (void)raster.advance(500.0);
    expect(near(emphasis_of(raster, key), 0.0) &&
               near(emphasis_of(raster, raster.hovered_key().value()), 1.0),
           "the old mark fades out while the new one fades in");
}

void hover_with_animation_off() {
    RecordingRasterizer rec;
    chart::OptionsChartRaster raster(rec, config_for(bar_spec(false)));
    (void)raster.update();
    const chart::ChartBarRect bar = raster.scene().bars[0];
    expect(raster.set_hover_point({bar.rect.x + 1.0f, bar.rect.y + 1.0f}) && !raster.animating(),
           "hover with animation off is instant and wants no frames");
    rec.clear();
    expect(raster.update().changed && has_x(rec.drawn, bar.rect.x - 2.0f),
           "the emphasis shows at once");
    expect(raster.clear_hover() && !raster.animating(), "leaving is instant too");
    rec.clear();
    (void)raster.update();
    expect(fingerprint(rec.drawn) == static_fingerprint(bar_spec(false)),
           "the static scene is restored exactly");
}

void surface_entry_points() {
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    RecordingRasterizer rec;
    auto bars = chart::ChartSurface::make_options(*device, rec, config_for(bar_spec(true)), "bars");
    expect(bars->update().changed, "the options surface draws");
    (void)bars->advance(5000.0);
    (void)bars->update();
    chart::OptionsChartRaster probe(rec, config_for(bar_spec(true)));
    settle(probe);
    const chart::ChartBarRect target = probe.scene().bars[2];
    expect(bars->set_hover_point(target.rect.x + 1.0f, target.rect.y + 1.0f) && bars->animating(),
           "ChartSurface::set_hover_point hovers a bar and starts the tween");
    expect(bars->opacity() == 1.0f, "an options surface is opaque");
    expect(bars->clear_hover() && !bars->clear_hover(), "clear_hover reports the change once");

    chart::PieChartConfig pie;
    pie.width = 100;
    pie.height = 100;
    pie.colors = {path::Rgba8{255, 0, 0, 255}, path::Rgba8{0, 255, 0, 255}};
    pie.animations = linear_animations();
    auto slices = chart::ChartSurface::make_pie(*device, rec, pie, "pie");
    (void)slices->set_value(0, 3.0f);
    (void)slices->set_value(1, 1.0f);
    expect(!slices->set_hover_point(70.0f, 30.0f), "no hover before the first update");
    expect(slices->update().changed && slices->animating(), "the pie surface sweeps in");
    (void)slices->advance(5000.0);
    (void)slices->update();
    expect(slices->set_hover_point(70.0f, 30.0f) && slices->animating() && slices->clear_hover(),
           "ChartSurface hovers a pie slice");
}

void host_damages_only_while_hover_runs() {
    using tessera::ui::Dirty;
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    RecordingRasterizer rec;
    auto surface =
        chart::ChartSurface::make_options(*device, rec, config_for(bar_spec(false)), "c");
    tessera::ui::Node root{1};
    root.set_bounds({0, 0, 400, 200});
    tessera::ui::Node& node = root.add_child(std::make_unique<tessera::ui::Node>(2));
    node.set_bounds({0, 0, kW, kH});
    chart::ChartSurfaceHost host;
    expect(host.attach(node, *surface), "the surface attaches");
    (void)host.tick(0.0);
    node.clear_dirty(Dirty::All);
    expect(host.tick(0.016).damaged == 0 && !host.animating(), "an idle chart damages nothing");

    chart::OptionsChartRaster probe(rec, config_for(bar_spec(false)));
    (void)probe.update();
    const chart::ChartBarRect bar = probe.scene().bars[0];
    expect(surface->set_hover_point(bar.rect.x + 1.0f, bar.rect.y + 1.0f), "hover a bar");
    expect(host.tick(0.016).damaged == 1 && tessera::ui::has_flag(node.dirty(), Dirty::Paint),
           "the hover redraws the box once");
    node.clear_dirty(Dirty::All);
    expect(host.tick(0.016).damaged == 0 && !tessera::ui::has_flag(node.dirty(), Dirty::Paint),
           "a held hover with animation off damages nothing more");
}

} // namespace

int main() {
    bar_hover();
    scatter_hover();
    hover_with_animation_off();
    surface_entry_points();
    host_damages_only_while_hover_runs();
    return finish("chart_hover");
}
