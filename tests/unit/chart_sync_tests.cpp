// SPDX-License-Identifier: MIT
// Synced charts and the brush chart (docs/design/chart-axes-composition.md section 6): the shared
// window and cursor of a ChartSyncGroup, and two ChartInteraction surfaces (a brush overview and a
// zoomable detail chart) following each other through sync_chart. No wall clock.

#include "chart_composed_support.hpp"
#include "tessera/ui/chart/chart_interaction.hpp"
#include "tessera/ui/chart/chart_sync.hpp"

#include <cmath>
#include <limits>

namespace {

using namespace tessera::ui::chart;
using namespace tessera::test::composed;
using tessera::rendering::path::PointF;

#define NEED(cond)                                                                                 \
    if (!(cond)) {                                                                                 \
        expect(false, "need: " #cond);                                                             \
        return;                                                                                    \
    }

void group_state() {
    ChartSyncGroup g;
    const auto a = g.join();
    const auto b = g.join();
    expect(a != b && g.members() == 2, "members are distinct");
    expect(g.window() == ChartWindow{0.0, 1.0} && g.version() == 0 && !g.take_window(a) &&
               !g.take_window(b),
           "the group starts on the whole domain, nothing to take");
    expect(g.publish_window(a, {0.2, 0.6}) && g.version() == 1 &&
               g.window() == ChartWindow{0.2, 0.6},
           "a window is published");
    expect(!g.take_window(a), "the publisher has seen it");
    const auto got = g.take_window(b);
    expect(got && *got == ChartWindow{0.2, 0.6} && !g.take_window(b),
           "another member takes it once");
    expect(!g.publish_window(a, {0.2, 0.6}), "the same window is not news");
    expect(!g.publish_window(a, {0.5, 0.5}) && !g.publish_window(a, {0.7, 0.3}) &&
               !g.publish_window(a, {std::nan(""), 0.5}),
           "empty, inverted and non-finite windows are refused");
    expect(g.publish_window(b, {-1.0, 0.5}) && g.window() == ChartWindow{0.0, 0.5},
           "a window is clamped into 0..1");
    expect(g.take_window(a) && !g.take_window(b), "the other side sees the latest only");
    expect(g.publish_window(a, {0.1, 0.2}) && g.publish_window(a, {0.3, 0.4}),
           "two publishes in a row");
    const auto latest = g.take_window(b);
    expect(latest && *latest == ChartWindow{0.3, 0.4}, "a member that missed one gets the newest");
    expect(!g.publish_window(99, {0.0, 0.1}) && !g.take_window(99), "an unknown member is ignored");

    expect(!g.cursor_for(a) && !g.cursor_for(b), "no cursor at first");
    g.publish_cursor(a, 0.25);
    expect(!g.cursor_for(a) && g.cursor_for(b) && *g.cursor_for(b) == 0.25,
           "a cursor is seen by the others only");
    g.publish_cursor(b, std::nullopt);
    expect(g.cursor_for(b).has_value(), "only the owner clears the cursor");
    g.publish_cursor(a, std::nullopt);
    expect(!g.cursor_for(b), "the owner clears it");
    g.publish_cursor(a, 7.0);
    expect(*g.cursor_for(b) == 1.0, "a cursor is clamped");
    g.leave(a);
    expect(g.members() == 1 && !g.cursor_for(b), "leaving drops the member and its cursor");
    const auto c = g.join();
    expect(c != a && c != b, "ids are not reused");
}

ChartSpec series_chart(ChartType type) {
    ChartSpec s;
    s.type = type;
    for (int i = 0; i < 10; ++i) {
        s.options.xaxis.categories.push_back(std::to_string(i));
    }
    s.series = {series("v", {3, 5, 4, 8, 7, 9, 6, 8, 10, 7})};
    s.options.legend.show = false;
    return s;
}

struct Pair {
    ChartSpec overview_spec = [] {
        ChartSpec s = series_chart(ChartType::Area);
        s.options.selection.enabled = true;
        return s;
    }();
    ChartSpec detail_spec = [] {
        ChartSpec s = series_chart(ChartType::Line);
        s.options.zoom.enabled = true;
        return s;
    }();
    ChartInteraction overview{overview_spec};
    ChartInteraction detail{detail_spec};
    OptionsChartScene overview_scene;
    OptionsChartScene detail_scene;
    ChartTextContext ctx = text_context();

    Pair() {
        overview.set_text_context(ctx);
        detail.set_text_context(ctx);
        redraw();
    }
    void redraw() {
        overview_scene = build_options_chart_scene(overview.effective_spec(), 400, 120, &ctx);
        detail_scene = build_options_chart_scene(detail.effective_spec(), 400, 300, &ctx);
        overview.set_drawn(&overview.effective_spec(), &overview_scene);
        detail.set_drawn(&detail.effective_spec(), &detail_scene);
    }
};

void brush_drives_detail() {
    Pair p;
    ChartSyncGroup g;
    const auto mo = g.join();
    const auto md = g.join();
    expect(!sync_chart(g, mo, ChartSyncRole::Brush, p.overview).any() &&
               !sync_chart(g, md, ChartSyncRole::View, p.detail, false).any(),
           "two charts on the whole domain have nothing to say");
    expect(p.overview.set_brush_window({2.0, 6.0}) && p.overview.brush().selected(),
           "the user brushes the overview");
    const ChartSyncResult published = sync_chart(g, mo, ChartSyncRole::Brush, p.overview);
    expect(published.published && !published.applied && g.window().lo > 0.19 &&
               g.window().hi < 0.61,
           "the brush window is published as fractions");
    const ChartSyncResult applied = sync_chart(g, md, ChartSyncRole::View, p.detail, false);
    expect(applied.applied && !applied.published, "the detail chart takes it");
    expect(near(p.detail.viewport().target_x().lo, 2.0, 1e-9) &&
               near(p.detail.viewport().target_x().hi, 6.0, 1e-9),
           "and zooms to the same categories");
    const std::size_t shown = p.detail.effective_spec().series[0].data.size();
    expect(shown >= 4 && shown < 10, "the detail chart draws the window only");
    expect(!sync_chart(g, md, ChartSyncRole::View, p.detail, false).any() &&
               !sync_chart(g, mo, ChartSyncRole::Brush, p.overview).any(),
           "a settled pair is quiet (no echo)");

    p.redraw();
    NEED(p.overview.overlay_model().selection.has_value());
    const auto sel = *p.overview.overlay_model().selection;
    expect(near(sel.first, p.overview_scene.plot.x + p.overview_scene.plot.width * 0.2f, 40.0f) &&
               sel.second > sel.first,
           "the overview draws the brush over the selected part");
}

void detail_drives_brush() {
    Pair p;
    ChartSyncGroup g;
    const auto mo = g.join();
    const auto md = g.join();
    expect(p.detail.set_view_window({4.0, 8.0}, false), "the user zooms the detail chart");
    expect(sync_chart(g, md, ChartSyncRole::View, p.detail, false).published,
           "its window is published");
    expect(sync_chart(g, mo, ChartSyncRole::Brush, p.overview).applied, "the overview takes it");
    expect(near(p.overview.brush().window().lo, 4.0, 1e-9) &&
               near(p.overview.brush().window().hi, 8.0, 1e-9) && p.overview.brush().selected(),
           "as its brush selection");
    expect(p.detail.reset_zoom(), "resetting the detail chart");
    expect(sync_chart(g, md, ChartSyncRole::View, p.detail, false).published,
           "publishes the whole domain");
    expect(sync_chart(g, mo, ChartSyncRole::Brush, p.overview).applied &&
               !p.overview.brush().selected(),
           "and the brush clears");

    ChartInteraction no_zoom(series_chart(ChartType::Line));
    ChartSyncGroup g2;
    const auto a = g2.join();
    const auto b = g2.join();
    expect(g2.publish_window(a, {0.1, 0.5}) &&
               !sync_chart(g2, b, ChartSyncRole::View, no_zoom).applied,
           "a view chart without zoom enabled cannot follow");
}

void cursor_sync() {
    Pair p;
    ChartSyncGroup g;
    const auto mo = g.join();
    const auto md = g.join();
    const PointF at{p.detail_scene.plot.x + p.detail_scene.plot.width * 0.5f,
                    p.detail_scene.plot.y + 40.0f};
    expect(p.detail.pointer_move(at), "the pointer is over the detail chart");
    expect(p.detail.pointer_fraction() && near(*p.detail.pointer_fraction(), 0.5, 1e-6),
           "as a fraction of its plot");
    expect(!sync_chart(g, md, ChartSyncRole::View, p.detail, false).cursor,
           "the owner publishes the cursor");
    const ChartSyncResult followed = sync_chart(g, mo, ChartSyncRole::Brush, p.overview);
    expect(followed.cursor && p.overview.tooltip().visible, "the overview shows the same position");
    expect(near(p.overview.tooltip().crosshair.x,
                p.overview_scene.plot.x + p.overview_scene.plot.width * 0.5f, 25.0f),
           "its crosshair is at the same fraction of its width");
    expect(!p.overview.pointer_fraction(), "a followed pointer is not a pointer of its own");
    expect(!sync_chart(g, mo, ChartSyncRole::Brush, p.overview).cursor &&
               p.overview.tooltip().visible,
           "following again changes nothing and publishes nothing back");
    expect(near(*g.cursor_for(mo), 0.5, 1e-6) && !g.cursor_for(md),
           "the group still holds the detail chart's cursor");
    expect(p.detail.pointer_leave(), "the pointer leaves the detail chart");
    (void)sync_chart(g, md, ChartSyncRole::View, p.detail, false);
    expect(sync_chart(g, mo, ChartSyncRole::Brush, p.overview).cursor &&
               !p.overview.tooltip().visible,
           "and the followed crosshair goes with it");
    expect(!p.overview.set_pointer_fraction(std::nullopt),
           "removing a pointer that is not there changes nothing");
    ChartInteraction bare(series_chart(ChartType::Line));
    expect(!bare.set_pointer_fraction(0.5) && !bare.pointer_fraction(),
           "a chart that has not drawn follows nothing");
}

} // namespace

int main() {
    group_state();
    brush_drives_detail();
    detail_drives_brush();
    cursor_sync();
    return finish("chart_sync");
}
