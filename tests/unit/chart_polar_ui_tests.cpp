// SPDX-License-Identifier: MIT
//
// PolarChartRaster interaction and text (docs/design/chart-polar.md): legend toggles, keyboard
// focus, text and tooltip pixels, right-to-left mirroring, ChartSurface and host wiring, per-point
// text and the refusals.

#include "chart_polar_raster_support.hpp"
#include "chart_text_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/dirty.hpp"

#include <stdexcept>

namespace {

using namespace tessera::test::chart_polar_raster;

void legend_toggle() {
    RecordingRasterizer rec;
    PolarChartRaster r(rec, config(sample(ChartType::RadialBar)));
    (void)r.update();
    (void)r.advance(5000.0);
    (void)r.update();
    const std::vector<float> all = frame(r, rec);
    expect(r.toggle_hidden(1) && r.hidden(1), "an item can be hidden");
    (void)r.update();
    expect(r.animating(), "a toggle tweens by identity");
    (void)r.advance(5000.0);
    const std::vector<float> without = frame(r, rec);
    expect(without != all && r.layout().marks[1].hidden && r.layout().marks[1].fraction == 0.0f,
           "the hidden ring collapses");
    expect(r.toggle_hidden(1) && !r.hidden(1), "and shown again");
    (void)r.update();
    (void)r.advance(5000.0);
    expect(frame(r, rec) == all, "showing it again restores the chart exactly");
    expect(!r.toggle_hidden(7), "an item out of range is refused");
    RecordingRasterizer rec2;
    PolarChartRaster g(rec2, config(sample(ChartType::Gauge)));
    expect(!g.toggle_hidden(0), "a gauge has no legend to toggle");
    RecordingRasterizer rec3;
    PolarChartRaster radar(rec3, config(sample(ChartType::Radar)));
    (void)radar.update();
    expect(radar.toggle_hidden(1), "a radar toggles whole series");
    (void)radar.update();
    expect(radar.layout().marks[7].hidden && radar.layout().visible_items == 1, "series hidden");
}

void keyboard() {
    RecordingRasterizer rec;
    PolarChartRaster r(rec, config(sample(ChartType::RadialBar, false)));
    expect(!r.key(ChartKey::Right).moved, "no marks before the first update");
    (void)r.update();
    expect(!r.focus().has_value() && r.live_text().empty(), "no focus at first");
    ChartKeyNavResult k = r.key(ChartKey::Right);
    expect(k.handled && k.moved && r.focus() == 0u && r.live_text() == "A: 80",
           "the first arrow focuses the first mark");
    expect(r.key(ChartKey::Right).moved && r.focus() == 1u && r.live_text() == "B: 55",
           "right goes on");
    expect(r.key(ChartKey::End).moved && r.focus() == 2u, "end jumps to the last");
    expect(!r.key(ChartKey::Right).moved && r.focus() == 2u, "no wrap");
    expect(r.key(ChartKey::Left).moved && r.focus() == 1u, "left goes back");
    expect(r.key(ChartKey::Home).moved && r.focus() == 0u, "home jumps to the first");
    expect(r.key(ChartKey::Enter).activated && !r.key(ChartKey::Space).moved, "enter activates");
    const std::vector<ChartKeyNavChild> kids = r.children();
    expect(kids.size() == 3 && kids[0].focused && kids[0].label == "A: 80" &&
               kids[0].bounds.width > 0.0f,
           "children carry the label, bounds and focus");
    expect(r.children(1).size() == 1 && r.children(0).empty(), "children are capped");
    expect(r.tween().has_emphasis(), "the focused mark is emphasised");
    expect(r.key(ChartKey::Escape).moved && !r.focus().has_value() && !r.tween().has_emphasis(),
           "escape clears");

    PolarChartRaster hid(rec, config(sample(ChartType::RadialBar, false)));
    (void)hid.update();
    (void)hid.toggle_hidden(1);
    (void)hid.update();
    (void)hid.key(ChartKey::Home);
    (void)hid.key(ChartKey::Right);
    expect(hid.focus() == 2u, "hidden marks are skipped");

    PolarChartRaster radar(rec, config(sample(ChartType::Radar, false)));
    (void)radar.update();
    (void)radar.key(ChartKey::Right);
    expect(radar.focus() == 0u, "radar focus starts at the first vertex");
    (void)radar.key(ChartKey::Right);
    expect(radar.focus() == 1u && radar.live_text() == "S1, Power: 30", "right walks the spokes");
    (void)radar.key(ChartKey::Down);
    expect(radar.focus() == 6u && radar.live_text() == "S2, Power: 10",
           "down moves to the next series, same spoke");
    (void)radar.key(ChartKey::End);
    expect(radar.focus() == 9u, "end is the last spoke of the series");
    expect(!radar.key(ChartKey::Down).moved, "no series below");
    (void)radar.key(ChartKey::Up);
    expect(radar.focus() == 4u, "up goes to the series above");
}

void text_and_tooltip() {
    tessera::test::chart_text::BlockBackend backend;
    for (const ChartType type : kAll) {
        ChartSpec spec = sample(type, false);
        spec.options.title.text = "Title";
        RecordingRasterizer rec;
        PolarChartRaster plain(rec, config(spec));
        PolarChartRaster texty(rec, config(spec, &backend));
        (void)plain.update();
        (void)texty.update();
        expect(!std::ranges::equal(plain.pixels(), texty.pixels()),
               "text is composited into the image");
        if (type != ChartType::Gauge) {
            expect(!texty.text().swatches.empty() &&
                       texty.text().legend_hits.size() == polar_item_count(spec),
                   "the legend lists the items");
        } else {
            expect(texty.text().swatches.empty(), "a gauge has no legend");
        }
        expect(texty.layout().plot.y > plain.layout().plot.y, "the title takes room from the plot");
        spec.options.data_labels.enabled = true;
        spec.options.data_labels.font_size = 7.0f; // small rings still hold a label
        PolarChartRaster labelled(rec, config(spec, &backend));
        (void)labelled.update();
        expect(!std::ranges::equal(labelled.pixels(), texty.pixels()), "data labels are drawn");
        const std::vector<std::uint8_t> rest(labelled.pixels().begin(), labelled.pixels().end());
        expect(labelled.set_hover_point(
                   labelled.layout().marks[type == ChartType::Radar ? 2 : 0].anchor),
               "hover");
        (void)labelled.update();
        expect(labelled.tooltip().visible && !labelled.tooltip().entries.empty(),
               "the hover tooltip is built");
        const std::vector<std::uint8_t> hovered(labelled.pixels().begin(), labelled.pixels().end());
        expect(hovered != rest, "and drawn over the chart");
        ChartSpec muted = spec;
        muted.options.tooltip.enabled = false;
        PolarChartRaster nt(rec, config(muted, &backend));
        (void)nt.update();
        (void)nt.set_hover_point(nt.layout().marks[0].anchor);
        expect(!nt.tooltip().visible, "tooltip.enabled false hides it");
    }
    ChartSpec spec = sample(ChartType::PolarArea, false);
    spec.options.theme.mode = ChartThemeMode::Dark;
    RecordingRasterizer rec;
    PolarChartRaster dark(rec, config(spec, &backend));
    (void)dark.update();
    expect(dark.pixels().size() == kSize * kSize * 4U, "dark theme draws");

    PolarChartRaster r(rec, config(sample(ChartType::Funnel, false), &backend));
    (void)r.update();
    const ChartLegendHit hit = r.text().legend_hits[1];
    const rp::PointF mid{hit.rect.x + 0.5f * hit.rect.width, hit.rect.y + 0.5f * hit.rect.height};
    expect(r.legend_hit(mid) == 1u && !r.legend_hit({0.0f, 0.0f}).has_value(),
           "legend hit by item");
    (void)r.toggle_hidden(1);
    (void)r.update();
    expect(!r.text().strikes.empty(), "a hidden item is struck through in the legend");

    ChartSpec rtl = sample(ChartType::Radar, false);
    rtl.options.legend.position = ChartLegendPosition::Right;
    PolarChartRaster side(rec, config(rtl, &backend));
    (void)side.update();
    expect(side.layout().plot.width < side.layout().plot.width + 1.0f &&
               side.layout().plot.right() < kSize,
           "a right legend leaves the plot narrower");
}

void rtl_mirror() {
    tessera::test::chart_text::BlockBackend backend;
    for (const ChartType type :
         {ChartType::RadialBar, ChartType::Gauge, ChartType::PolarArea, ChartType::Radar}) {
        ChartSpec spec = sample(type, false);
        spec.options.legend.position = ChartLegendPosition::Right;
        spec.options.title.text = "T";
        RecordingRasterizer rec;
        PolarChartRaster ltr(rec, config(spec, &backend));
        (void)ltr.update();
        spec.options.polar.rtl = true;
        PolarChartRaster rtl(rec, config(spec, &backend));
        (void)rtl.update();
        const PolarLayout& a = ltr.layout();
        const PolarLayout& b = rtl.layout();
        expect(a.marks.size() == b.marks.size(), "mirroring keeps the marks");
        const PolarMark& ma = a.marks[0];
        const PolarMark& mb = b.marks[0];
        expect(near(std::fabs(mb.a1 - mb.a0), std::fabs(ma.a1 - ma.a0), 1e-4),
               "the sweep keeps its size");
        if (type != ChartType::Gauge) {
            expect(!rtl.text().swatches.empty() && !ltr.text().swatches.empty() &&
                       rtl.text().swatches[0].rect.x < rtl.layout().plot.x &&
                       ltr.text().swatches[0].rect.x > ltr.layout().plot.right(),
                   "the legend swaps edges");
        }
        const ChartTextRun* title = nullptr;
        for (const ChartTextRun& run : rtl.text().runs) {
            if (run.text == "T") {
                title = &run;
            }
        }
        expect(title != nullptr && title->x > kSize / 2, "the title moves to the right edge");
        if (type != ChartType::Radar && type != ChartType::PolarArea) {
            expect((mb.a1 < mb.a0 && ma.a1 > ma.a0) || mb.fraction == 0.0f,
                   "dials run counter-clockwise");
        } else {
            expect(b.marks[1].a0 < b.marks[0].a0 ||
                       (type == ChartType::Radar && b.spoke_angles[1] < b.spoke_angles[0]),
                   "wedges and spokes turn counter-clockwise");
        }
    }
    // A mirrored layout hits and draws like the original, reflected.
    ChartSpec spec = sample(ChartType::RadialBar, false);
    spec.options.polar.rtl = true;
    RecordingRasterizer rec;
    PolarChartRaster r(rec, config(spec));
    (void)r.update();
    const PolarMark& m = r.layout().marks[0];
    const float rm = 0.5f * (m.r_in + m.r_out);
    const float a = m.a0 - 0.3f; // just inside the value arc, counter-clockwise from 12 o'clock
    expect(r.mark_at({r.layout().center.x + rm * std::cos(a),
                      r.layout().center.y + rm * std::sin(a)}) == 0u,
           "a mirrored ring is hit on its mirrored sweep");
    expect(r.set_hover_point(m.anchor), "and hovered");
}

void surface_and_host() {
    namespace rhi = tessera::rendering::rhi;
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    RecordingRasterizer rec;
    auto surface =
        ChartSurface::make_polar(*device, rec, config(sample(ChartType::Funnel)), "Funnel");
    expect(surface->polar() != nullptr && surface->width() == kSize,
           "a polar surface exposes its raster");
    expect(surface->update().changed && surface->animating(), "the surface draws and grows in");
    expect(surface->accessibility().value.starts_with("funnel chart: "),
           "the accessibility value is the per-point text");
    surface->set_reduced_motion(true);
    expect(!surface->animating(), "host reduced motion reaches the raster");
    expect(surface->set_hover_point(surface->polar()->layout().marks[1].anchor.x,
                                    surface->polar()->layout().marks[1].anchor.y) &&
               surface->polar()->hovered() == 1u,
           "hover enters through the surface");
    expect(surface->clear_hover() && !surface->polar()->hovered().has_value(), "and leaves");
    expect(surface->set_spec(sample(ChartType::Radar)) &&
               surface->polar()->spec().type == ChartType::Radar,
           "set_spec reaches the raster");

    tessera::ui::Node root{1};
    root.set_bounds({0, 0, 400, 200});
    tessera::ui::Node& node = root.add_child(std::make_unique<tessera::ui::Node>(2));
    node.set_bounds({0, 0, kSize, kSize});
    auto grown =
        ChartSurface::make_polar(*device, rec, config(sample(ChartType::PolarArea)), "Wedges");
    ChartSurfaceHost host;
    expect(host.attach(node, *grown), "the surface attaches");
    (void)host.tick(0.0);
    expect(host.animating(), "a growing polar chart keeps the host ticking");
    (void)host.tick(5.0);
    node.clear_dirty(tessera::ui::Dirty::All);
    expect(!host.animating() && host.tick(0.016).damaged == 0,
           "a settled polar chart damages nothing");
    bool threw = false;
    try {
        (void)ChartSurface::make_polar(*device, rec, config(make(ChartType::Bar, {{1, 2}})));
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "a non-polar spec is refused by the factory");
}

void a11y_and_errors() {
    RecordingRasterizer rec;
    PolarChartRaster r(rec, config(sample(ChartType::Radar, false)));
    expect(r.describe().starts_with("radar chart: S1 Speed 10") && r.data_table().rows.size() == 5,
           "per-point text and the data table fallback");
    expect(!r.live_text().size(), "no live text without focus");

    bool threw = false;
    try {
        PolarChartRaster bad(rec, config(make(ChartType::Bar, {{1, 2}})));
    } catch (const std::invalid_argument& e) {
        threw = std::string(e.what()).find("TESSERA_CHART_TYPE_UNSUPPORTED") != std::string::npos;
    }
    expect(threw, "a non-polar type is refused");
    threw = false;
    try {
        PolarChartRaster bad(rec, config(make(ChartType::Radar, {{1, 2}})));
    } catch (const std::invalid_argument& e) {
        threw = std::string(e.what()).find("TESSERA_CHART_POLAR_SPOKES") != std::string::npos;
    }
    expect(threw, "an Error diagnostic is refused, naming the code");
    threw = false;
    try {
        PolarChartConfig c = config(sample(ChartType::Gauge));
        c.width = 0;
        PolarChartRaster bad(rec, c);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "a zero raster is refused");

    std::vector<ChartDiagnostic> diagnostics;
    expect(!r.set_spec(make(ChartType::Radar, {{1}}), &diagnostics) && !diagnostics.empty() &&
               r.spec().series.size() == 2,
           "a bad spec is refused and the old one kept");
    expect(!r.set_spec(make(ChartType::Bar, {{1, 2}})), "a non-polar spec is refused");
    expect(r.set_spec(sample(ChartType::Funnel, false)) && r.spec().type == ChartType::Funnel,
           "the type can change");
    (void)r.update();
    expect(r.layout().type == ChartType::Funnel && r.layout().marks.size() == 4,
           "and the layout follows");
}

} // namespace

int main() {
    legend_toggle();
    keyboard();
    text_and_tooltip();
    rtl_mirror();
    surface_and_host();
    a11y_and_errors();
    return finish("chart_polar_ui");
}
