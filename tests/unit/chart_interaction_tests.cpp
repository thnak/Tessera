// SPDX-License-Identifier: MIT
//
// ChartInteraction: legend toggles and highlight, zoom / pan / pinch / brush, events with scalar
// payloads, keyboard focus and the live region, and the wiring through ChartSurface and
// ChartSurfaceHost (null device, recording rasterizer). Explicit dt, no wall clock.

#include "chart_anim_support.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/gesture.hpp"

#include <cmath>
#include <memory>
#include <vector>

namespace {

using namespace tessera::test::chart_anim;
using chart::ChartInteraction;
using chart::ChartSpec;
using tessera::ui::Modifier;
using PointF = tessera::rendering::path::PointF;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kW = 200;
constexpr std::uint32_t kH = 108;

ChartSpec bar_spec() {
    ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.series = {{"Sales", {10, 20, 15, 5, 8, 12}, {}}, {"Cost", {5, 8, 12, 3, 9, 4}, {}}};
    s.options.xaxis.categories = {"a", "b", "c", "d", "e", "f"};
    s.options.zoom.enabled = true;
    s.options.selection.enabled = true;
    return s;
}

// A controller with a stand-in raster: whatever it pushes (effective_spec) is laid out and fed
// back.
struct Rig {
    ChartInteraction in;
    ChartSpec drawn;
    chart::OptionsChartScene scene;

    explicit Rig(ChartSpec spec, chart::ChartEvents events = {})
        : in(std::move(spec), std::move(events)) {
        redraw();
    }
    void redraw() {
        (void)in.consume_dirty();
        drawn = in.effective_spec();
        scene = chart::build_options_chart_scene(drawn, kW, kH);
        in.set_drawn(&drawn, &scene);
    }
    [[nodiscard]] PointF bar_centre(std::size_t index) const {
        const rhi::Rect& r = scene.bars[index].rect;
        return {r.x + r.width * 0.5f, r.y + r.height * 0.5f};
    }
    [[nodiscard]] PointF plot_centre() const {
        return {scene.plot.x + scene.plot.width * 0.5f, scene.plot.y + scene.plot.height * 0.5f};
    }
};

void events_and_selection() {
    std::vector<chart::ChartPointEvent> clicks;
    std::vector<chart::ChartPointEvent> moves;
    std::vector<chart::ChartDataPointSelectionEvent> picks;
    chart::ChartEvents ev;
    ev.on_click = [&](const chart::ChartPointEvent& e) { clicks.push_back(e); };
    ev.on_mouse_move = [&](const chart::ChartPointEvent& e) { moves.push_back(e); };
    ev.on_data_point_selection = [&](const chart::ChartDataPointSelectionEvent& e) {
        picks.push_back(e);
    };
    Rig rig(bar_spec(), ev);
    const PointF on_bar = rig.bar_centre(2); // category 1, series 0
    expect(rig.in.pointer_move(on_bar) && rig.in.tooltip().visible, "hover shows the tooltip");
    expect(moves.size() == 1 && moves[0].series_index == 0 && moves[0].data_point_index == 1 &&
               near(moves[0].value, 20.0),
           "mouseMove carries the datum");
    expect(!rig.in.pointer_move(on_bar), "the same point changes nothing");
    expect(rig.in.pointer_leave() && !rig.in.tooltip().visible, "leave hides the tooltip");

    expect(rig.in.click(on_bar), "click selects");
    expect(clicks.size() == 1 && clicks[0].data_point_index == 1 && near(clicks[0].x, on_bar.x),
           "click event payload");
    expect(picks.size() == 1 && picks[0].selected && rig.in.is_selected(0, 1),
           "dataPointSelection on");
    expect(rig.in.click(on_bar) && picks.size() == 2 && !picks[1].selected &&
               !rig.in.is_selected(0, 1),
           "a second click deselects");
    const PointF miss{rig.scene.plot.x + 0.5f, rig.scene.plot.y + 0.5f};
    expect(!rig.in.click(miss) && clicks.size() == 3 && clicks[2].series_index == -1 &&
               clicks[2].data_point_index == -1,
           "a click on empty space reports -1 and selects nothing");
}

void legend_flow() {
    std::vector<chart::ChartLegendEvent> events;
    chart::ChartEvents ev;
    ev.on_legend_click = [&](const chart::ChartLegendEvent& e) { events.push_back(e); };
    Rig rig(bar_spec(), ev);
    expect(rig.in.effective_spec().series.size() == 2, "both series drawn");
    expect(rig.in.legend_click(0), "click hides a series");
    expect(events.size() == 1 && events[0].series_index == 0 && events[0].hidden,
           "legendClick payload");
    expect(rig.in.consume_dirty(), "the spec to draw changed");
    rig.redraw();
    expect(rig.in.effective_spec().series.size() == 1 && rig.scene.bars.size() == 6,
           "series filtered before layout");
    // Tooltips report the developer's series index, not the filtered one.
    expect(rig.in.pointer_move(rig.bar_centre(0)) && rig.in.tooltip().entries[0].series == 1 &&
               rig.in.tooltip().entries[0].series_name == "Cost",
           "tooltip uses the original series index and name");
    expect(!rig.in.legend_click(1), "the last visible series stays");
    expect(events.size() == 2 && !events[1].hidden,
           "the event still fires, with the unchanged state");
    expect(rig.in.legend_click(0) && !events[2].hidden, "click shows it again");
    expect(rig.in.legend_items().size() == 2, "legend items");

    ChartSpec none = bar_spec();
    none.options.legend.on_item_click = chart::ChartLegendItemClick::None;
    Rig inert(none, ev);
    expect(!inert.in.legend_click(0) && events.back().series_index == 0 && !events.back().hidden,
           "onItemClick none: no toggle, the event fires");
    expect(inert.in.legend_hover(1) && !inert.in.legend_hover(1), "hover highlights once");
    expect(inert.in.consume_dirty() && inert.in.effective_spec().options.colors[0].a < 255,
           "the other series dim");
    expect(inert.in.legend_leave() && inert.in.effective_spec().options.colors.empty(),
           "leaving restores the palette colours");
    ChartSpec off = bar_spec();
    off.options.legend.highlight_on_hover = false;
    Rig quiet(off);
    expect(!quiet.in.legend_hover(0), "hover highlight can be switched off");
}

void zoom_flow() {
    std::vector<chart::ChartZoomEvent> zooms;
    chart::ChartEvents ev;
    ev.on_zoomed = [&](const chart::ChartZoomEvent& e) { zooms.push_back(e); };
    Rig rig(bar_spec(), ev);
    ChartSpec off = bar_spec();
    off.options.zoom.enabled = false;
    Rig disabled(off);
    expect(!disabled.in.wheel(disabled.plot_centre(), 3.0), "zoom needs options.zoom.enabled");

    expect(rig.in.wheel(rig.plot_centre(), 3.0), "wheel zooms in");
    expect(zooms.size() == 1 && !zooms[0].reset && zooms[0].x_max - zooms[0].x_min < 6.0,
           "zoomed event");
    expect(rig.in.consume_dirty(), "the spec changed (no animation: at once)");
    rig.redraw();
    const std::size_t shown = rig.in.effective_spec().series[0].data.size();
    expect(shown < 6 && shown >= 2, "fewer categories are drawn");
    expect(rig.in.pointer_move(rig.bar_centre(0)) && rig.in.tooltip().entries[0].index >= 1,
           "tooltip indices map back to the developer's categories");
    expect(rig.in.reset_zoom() && zooms.size() == 2 && zooms[1].reset,
           "reset fires zoomed with reset");
    rig.redraw();
    expect(rig.in.effective_spec().series[0].data.size() == 6 && !rig.in.reset_zoom(),
           "back to the full data");
}

void zoom_animation() {
    ChartSpec s = bar_spec();
    s.options.animations = linear_animations();
    s.options.animations.dynamic_speed_ms = 400.0;
    Rig rig(s);
    expect(rig.in.wheel(rig.plot_centre(), 4.0) && rig.in.animating(), "an animated zoom runs");
    expect(!rig.in.consume_dirty(), "nothing to draw before the first frame");
    expect(rig.in.advance(100.0) && rig.in.consume_dirty(), "a frame moves the window");
    expect(rig.in.advance(1000.0) && !rig.in.animating() && !rig.in.advance(16.0),
           "finishes, then idle does nothing");
    rig.redraw();
    rig.in.set_reduced_motion(true);
    expect(rig.in.reset_zoom() && !rig.in.animating() && rig.in.consume_dirty(),
           "reduced motion snaps");
}

void pan_and_brush() {
    Rig rig(bar_spec());
    expect(!rig.in.drag_begin(rig.plot_centre()), "no pan while not zoomed");
    (void)rig.in.wheel(rig.plot_centre(), 5.0);
    rig.redraw();
    const double lo = rig.in.viewport().window_x().lo;
    PointF p = rig.plot_centre();
    expect(rig.in.drag_begin(p), "pan starts when zoomed");
    expect(rig.in.drag_move({p.x - 30.0f, p.y}), "dragging left pans toward later categories");
    expect(rig.in.viewport().window_x().lo > lo, "the window moved right");
    expect(rig.in.drag_end(p), "drag end");

    rig.in.set_drag_mode(chart::ChartDragMode::Select);
    std::vector<chart::ChartSelectionEvent> sel;
    chart::ChartEvents ev;
    ev.on_selection = [&](const chart::ChartSelectionEvent& e) { sel.push_back(e); };
    Rig b(bar_spec(), ev);
    b.in.set_drag_mode(chart::ChartDragMode::Select);
    const float y = b.scene.plot.y + 10.0f;
    expect(b.in.drag_begin({b.scene.plot.x + b.scene.plot.width * 0.25f, y}),
           "a selection drag starts");
    expect(b.in.drag_move({b.scene.plot.x + b.scene.plot.width * 0.75f, y}), "and grows");
    expect(b.in.drag_end({0, 0}) && sel.size() == 1 && near(sel[0].x_min, 1.5) &&
               near(sel[0].x_max, 4.5),
           "selection event in category units");
    const auto px = b.in.selection_pixels();
    expect(px && near(px->first, b.scene.plot.x + b.scene.plot.width * 0.25f, 0.01),
           "selection pixels");
    expect(b.in.zoom_to_selection() && b.in.viewport().zoomed(), "zoom to the selection");
    ChartSpec nosel = bar_spec();
    nosel.options.selection.enabled = false;
    Rig n(nosel);
    n.in.set_drag_mode(chart::ChartDragMode::Select);
    expect(!n.in.drag_begin(n.plot_centre()), "selection needs options.selection.enabled");

    ChartSpec init = bar_spec();
    init.options.selection.x_min = 1.0;
    init.options.selection.x_max = 3.0;
    Rig i(init);
    expect(i.in.brush().window() == chart::ChartWindow(1.0, 3.0), "the initial selection window");
}

void gestures() {
    std::vector<chart::ChartZoomEvent> zooms;
    chart::ChartEvents ev;
    ev.on_zoomed = [&](const chart::ChartZoomEvent& e) { zooms.push_back(e); };
    Rig rig(bar_spec(), ev);
    tessera::ui::GestureEvent pinch;
    pinch.kind = tessera::ui::GestureKind::Pinch;
    pinch.phase = tessera::ui::GesturePhase::Began;
    pinch.x = rig.plot_centre().x;
    pinch.y = rig.plot_centre().y;
    expect(rig.in.gesture(pinch), "pinch began");
    pinch.phase = tessera::ui::GesturePhase::Changed;
    pinch.scale = 2.0f;
    expect(rig.in.gesture(pinch) && near(rig.in.viewport().window_x().span(), 3.0, 1e-4),
           "pinch scale 2 halves the window");
    pinch.scale = 3.0f;
    expect(rig.in.gesture(pinch) && near(rig.in.viewport().window_x().span(), 2.0, 1e-4),
           "relative to the start");
    pinch.phase = tessera::ui::GesturePhase::Ended;
    expect(rig.in.gesture(pinch) && zooms.size() == 1 && !zooms[0].reset,
           "ended fires zoomed once");
    rig.redraw();

    tessera::ui::GestureEvent drag;
    drag.kind = tessera::ui::GestureKind::Drag;
    drag.phase = tessera::ui::GesturePhase::Began;
    drag.dx = -20.0f;
    const double lo = rig.in.viewport().window_x().lo;
    expect(rig.in.gesture(drag) && rig.in.viewport().window_x().lo > lo, "a drag gesture pans");
    drag.phase = tessera::ui::GesturePhase::Changed;
    drag.dx = -40.0f;
    const double mid = rig.in.viewport().window_x().lo;
    expect(rig.in.gesture(drag) && rig.in.viewport().window_x().lo > mid, "by the increment only");
    drag.phase = tessera::ui::GesturePhase::Ended;
    expect(rig.in.gesture(drag) && zooms.size() == 2, "drag end fires zoomed");
    drag.kind = tessera::ui::GestureKind::Tap;
    expect(!rig.in.gesture(drag), "other gestures are ignored");
}

void keyboard_flow() {
    std::vector<chart::ChartDataPointSelectionEvent> picks;
    std::vector<chart::ChartSelectionEvent> sel;
    chart::ChartEvents ev;
    ev.on_data_point_selection = [&](const chart::ChartDataPointSelectionEvent& e) {
        picks.push_back(e);
    };
    ev.on_selection = [&](const chart::ChartSelectionEvent& e) { sel.push_back(e); };
    Rig rig(bar_spec(), ev);
    expect(rig.in.live_text().empty() && !rig.in.focus(), "no focus yet");
    expect(rig.in.key(chart::ChartKey::Right) && rig.in.focus() &&
               rig.in.live_text() == "Sales, a: 10",
           "the first arrow focuses and announces");
    (void)rig.in.key(chart::ChartKey::Right);
    (void)rig.in.key(chart::ChartKey::Down);
    expect(rig.in.live_text() == "Cost, b: 8" && rig.in.focus()->series == 1, "arrows move");
    expect(rig.in.key(chart::ChartKey::Enter) && picks.size() == 1 && picks[0].series_index == 1 &&
               picks[0].data_point_index == 1 && picks[0].selected,
           "enter toggles the data point selection");
    const auto kids = rig.in.keynav_children(3);
    expect(kids.size() == 3 && kids[0].point.series == 1 && kids[1].focused &&
               kids[1].bounds.width > 0.0f,
           "accessibility children around the focus");
    // Hiding the focused series drops the focus; showing it does not bring it back.
    (void)rig.in.legend_click(1);
    rig.redraw();
    expect(!rig.in.focus(), "a focus on a hidden series is dropped");
    (void)rig.in.legend_click(1);
    rig.redraw();

    ChartSpec brushed = bar_spec();
    brushed.options.selection.x_min = 1.0;
    brushed.options.selection.x_max = 3.0;
    Rig b(brushed, ev);
    expect(!b.in.key(chart::ChartKey::Up, Modifier::Control), "ctrl+up means nothing to the brush");
    expect(b.in.key(chart::ChartKey::Right, Modifier::Control) && sel.size() == 1 &&
               near(sel[0].x_min, 1.3) && near(sel[0].x_max, 3.3),
           "ctrl+right moves the brush and fires selection");
    expect(b.in.key(chart::ChartKey::Right, Modifier::Control | Modifier::Shift) &&
               near(sel[1].x_max, 3.6),
           "ctrl+shift+right grows the upper edge");
    expect(b.in.key(chart::ChartKey::Left, Modifier::Control | Modifier::Alt) &&
               near(sel[2].x_min, 1.0),
           "ctrl+alt+left grows the lower edge");
    expect(b.in.key(chart::ChartKey::Home, Modifier::Control) && !b.in.brush().selected(),
           "ctrl+home selects all");
    expect(!b.in.focus(), "brush keys do not move the data focus");
}

struct Surf {
    std::unique_ptr<rhi::Device> device =
        tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    RecordingRasterizer rec;
    std::unique_ptr<chart::ChartSurface> surface;
    explicit Surf(ChartSpec spec) {
        chart::OptionsChartConfig c;
        c.width = kW;
        c.height = kH;
        c.spec = std::move(spec);
        surface = chart::ChartSurface::make_options(*device, rec, c, "Chart");
    }
};

void surface_wiring() {
    Surf s(bar_spec());
    ChartInteraction* in = s.surface->interaction();
    expect(in != nullptr, "an options surface owns an interaction controller");
    (void)s.surface->update();
    const chart::OptionsChartScene* scene = s.surface->options_scene();
    expect(scene != nullptr && scene->bars.size() == 12, "the drawn scene");
    const rhi::Rect& r = scene->bars[2].rect;
    expect(s.surface->set_hover_point(r.x + r.width * 0.5f, r.y + r.height * 0.5f) &&
               in->tooltip().visible,
           "set_hover_point feeds the tooltip");
    expect(s.surface->clear_hover() && !in->tooltip().visible, "clear_hover hides it");

    expect(in->legend_click(0), "legend click");
    const std::size_t calls = static_cast<std::size_t>(s.rec.calls);
    expect(s.surface->update().changed && static_cast<std::size_t>(s.rec.calls) > calls,
           "update redraws");
    expect(s.surface->options_scene()->bars.size() == 6, "the raster draws the filtered series");
    expect(s.surface->accessibility().live.empty(), "no live text without focus");
    (void)in->key(chart::ChartKey::Right);
    expect(s.surface->accessibility().live == "Cost, a: 5", "the live region follows the focus");

    ChartSpec replaced = bar_spec();
    replaced.series[1].data = {1, 1, 1, 1, 1, 1};
    expect(s.surface->set_spec(replaced), "set_spec replaces the base");
    expect(s.surface->update().changed && s.surface->options_scene()->bars.size() == 6,
           "the hidden series stays hidden across a data update");
    ChartSpec bad = bar_spec();
    bad.series.clear();
    std::vector<chart::ChartDiagnostic> diags;
    expect(!s.surface->set_spec(bad, &diags) && !diags.empty(),
           "an invalid spec is refused with diagnostics");

    // Idle: a settled surface schedules nothing.
    for (int i = 0; i < 4; ++i) {
        (void)s.surface->advance(100.0);
        (void)s.surface->update();
    }
    expect(!s.surface->animating(), "no zoom running: no wake");
    in->set_reduced_motion(false);
    ChartSpec z = bar_spec();
    z.options.animations = linear_animations();
    Surf anim(z);
    (void)anim.surface->update();
    (void)anim.surface->advance(5000.0);
    (void)anim.surface->update();
    const chart::OptionsChartScene* sc = anim.surface->options_scene();
    expect(anim.surface->interaction()->wheel(
               {sc->plot.x + sc->plot.width * 0.5f, sc->plot.y + 20.0f}, 3.0) &&
               anim.surface->animating(),
           "a zoom keeps the surface animating");
    (void)anim.surface->advance(5000.0);
    expect(!anim.surface->animating(), "until it ends");
}

void host_wiring() {
    Surf s(bar_spec());
    (void)s.surface->update();
    chart::ChartSurfaceHost host;
    tessera::ui::Node root{1};
    root.set_bounds({0, 0, 400, 300});
    tessera::ui::Node& node = root.add_child(std::make_unique<tessera::ui::Node>(2));
    node.set_bounds(
        {10, 20, static_cast<float>(kW) * 2.0f, static_cast<float>(kH) * 2.0f}); // a 2x box
    expect(host.attach(node, *s.surface), "attach");
    (void)host.tick(0.016, nullptr);
    const rhi::Rect& r = s.surface->options_scene()->bars[2].rect;
    const float wx = 10.0f + (r.x + r.width * 0.5f) * 2.0f;
    const float wy = 20.0f + (r.y + r.height * 0.5f) * 2.0f;
    expect(host.pointer_move(node, wx, wy), "the host maps world pixels into the raster");
    const chart::ChartTooltipOverlay overlay = host.tooltip_overlay(node);
    expect(overlay.visible && overlay.tooltip != nullptr &&
               overlay.tooltip->entries[0].series_name == "Sales",
           "the overlay record carries the tooltip");
    expect(near(overlay.anchor.x, 10.0f + s.surface->interaction()->tooltip().position.x * 2.0f),
           "the overlay anchor is in world pixels");
    expect(host.click(node, wx, wy), "click routes and selects");
    expect(host.wheel(node, wx, wy, 2.0) && host.tick(0.016, nullptr).updated >= 1,
           "a wheel zoom redraws on the next tick");
    expect(host.pointer_leave(node) && !host.tooltip_overlay(node).visible, "leave");
    tessera::ui::Node other{9};
    expect(!host.pointer_move(other, 0, 0) && !host.tooltip_overlay(other).visible,
           "a node with no chart");
    host.detach(node);
}

} // namespace

int main() {
    events_and_selection();
    legend_flow();
    zoom_flow();
    zoom_animation();
    pan_and_brush();
    gestures();
    keyboard_flow();
    surface_wiring();
    host_wiring();
    return finish("chart_interaction");
}
