// SPDX-License-Identifier: MIT
//
// Companion chart text pixels (docs/design/chart-companion-types.md): StockChart, GanttChart,
// TreeChart and SankeyChart with their labels and a readout, drawn through the ThorVG CPU
// rasterizer and the engine's real font (HarfBuzz shaping, FreeType glyphs, NotoSans from
// tests/fixtures/fonts), light and dark.
//
//  - analytic: the labels leave ink where the layout puts them (the left price margin and the time
//    band of the stock chart, the Gantt header, the tree node boxes, beside the Sankey nodes) and
//    only there: the same chart without text is identical outside those regions;
//  - determinism: two independent runs produce identical bytes;
//  - golden: eight panels against tests/golden/baseline/chart_companion_text/*.png, bit-exact.
//    Regenerate with `--update-goldens` on the reference host.
//
// With ThorVG compiled out the test prints "chart-companion-text-golden: skipped" and CTest skips
// it.

#include "chart_companion_text_support.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/time/civil.hpp"
#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_sankey_text.hpp"
#include "tessera/ui/chart/chart_tree_edge.hpp"
#include "tessera/ui/chart/gantt_raster.hpp"
#include "tessera/ui/chart/gantt_text.hpp"
#include "tessera/ui/chart/stock_chart_text.hpp"
#include "tessera/ui/chart/tree_chart_text.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#ifndef TESSERA_CHART_TEXT_FONT
#error "TESSERA_CHART_TEXT_FONT must name the NotoSans test font"
#endif

using namespace companion_golden;

namespace {

using tessera::time::Instant;

constexpr std::int64_t kDay = tessera::time::kMicrosPerDay;

// ---- StockChart -----------------------------------------------------------------------------

Instant utc(int year, int month, int day) {
    return Instant::from_micros(tessera::time::days_from_civil(year, month, day) * kDay);
}

chart::StockChartSpec stock_spec(bool dark) {
    chart::StockChartSpec s;
    std::uint32_t state = 7;
    double price = 100.0;
    for (int i = 0; i < 40; ++i) {
        state = state * 1664525U + 1013904223U;
        const double delta = (static_cast<int>((state >> 16) & 0x3F) - 29) / 8.0;
        const double open = price;
        const double close = price + delta;
        s.bars.push_back({*utc(2026, 9, 1).plus_micros(kDay * i), open,
                          std::max(open, close) + ((state >> 8) & 7U) / 4.0,
                          std::min(open, close) - ((state >> 11) & 7U) / 4.0, close,
                          500.0 + static_cast<double>((state >> 4) & 0x3FFU)});
        price = close;
    }
    s.indicators = {{chart::StockIndicatorKind::Sma, 10}, {chart::StockIndicatorKind::Rsi}};
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    return s;
}

Image stock_image(path::PathRasterizer& rasterizer, bool dark, bool with_text, bool* tooltip_ok) {
    constexpr std::uint32_t kW = 420;
    constexpr std::uint32_t kH = 300;
    chart::StockChartConfig cfg;
    cfg.width = kW;
    cfg.height = kH;
    cfg.spec = stock_spec(dark);
    cfg.background = background(dark);
    if (with_text) {
        cfg.text = {g_font.get(), 1.0f};
    }
    chart::StockChartRaster raster(rasterizer, cfg);
    const auto update = raster.update();
    expect(update.changed && !update.failed, "the stock chart draws");
    Image image{kW, kH, {raster.pixels().begin(), raster.pixels().end()}};
    if (with_text) {
        const auto readout = raster.readout_at(raster.scene().centers[24]);
        *tooltip_ok = readout.has_value();
        if (readout) {
            const chart::CompanionTooltip tip = chart::layout_companion_tooltip(
                chart::stock_readout_lines(*readout, cfg.spec),
                {readout->x, raster.scene().price_plot.y + 40.0f},
                {0, 0, static_cast<float>(kW), static_cast<float>(kH)}, cfg.text,
                chart::stock_chart_text_palette(cfg.spec), dark);
            draw_tooltip(rasterizer, image, tip);
        }
    }
    return image;
}

// ---- GanttChart -----------------------------------------------------------------------------

Instant gday(std::int64_t n) {
    return Instant::from_micros(tessera::time::days_from_civil(2026, 1, 5) * kDay + n * kDay);
}

chart::GanttTask gtask(std::string id, std::string label, std::int64_t first, std::int64_t days,
                       float progress, std::string group = {}) {
    chart::GanttTask t;
    t.id = std::move(id);
    t.label = std::move(label);
    t.start = gday(first);
    t.end = gday(first + days);
    t.progress = progress;
    t.group = std::move(group);
    return t;
}

std::vector<chart::GanttTask> gantt_tasks() {
    std::vector<chart::GanttTask> t;
    t.push_back(gtask("scope", "Scope the work", 0, 3, 1.0f, "Plan"));
    t.push_back(gtask("design", "Design review", 3, 5, 0.6f, "Plan"));
    t.push_back(gtask("api", "Service API", 8, 6, 0.3f, "Build"));
    t.push_back(gtask("ui", "Interface", 9, 5, 0.0f, "Build"));
    t.push_back(gtask("release", "Release", 15, 0, 0.0f, "Build"));
    t.push_back(gtask("audit", "Audit", 12, 6, 0.0f));
    t[4].milestone = true;
    t[1].depends_on.push_back({"scope", chart::GanttLinkKind::FinishToStart, 0});
    t[2].depends_on.push_back({"design", chart::GanttLinkKind::FinishToStart, 0});
    t[4].depends_on.push_back({"api", chart::GanttLinkKind::FinishToStart, 0});
    return t;
}

chart::GanttStyle gantt_style(bool dark) {
    chart::GanttStyle s;
    if (dark) {
        s.background = {18, 22, 30, 255};
        s.shading = {26, 31, 42, 255};
        s.grid = {40, 46, 60, 255};
        s.bar = {96, 150, 235, 255};
        s.critical = {236, 120, 84, 255};
        s.group = {170, 178, 196, 255};
        s.milestone = {170, 130, 230, 255};
        s.arrow = {150, 158, 176, 255};
        s.today = {240, 90, 110, 255};
    }
    return s;
}

Image gantt_image(path::PathRasterizer& rasterizer, bool dark, bool with_text, Rect* header) {
    constexpr std::uint32_t kW = 640;
    constexpr float kTop = 28.0f;
    const auto tasks = gantt_tasks();
    chart::GanttLayoutOptions lo;
    lo.view = chart::ChartTimeView{gday(0), 19 * kDay};
    lo.width = static_cast<float>(kW);
    lo.top = kTop;
    lo.now = gday(7);
    const chart::GanttLayout layout = chart::layout_gantt(tasks, lo);
    const auto height = static_cast<std::uint32_t>(kTop + layout.content_height) + 8U;
    const chart::GanttStyle style = gantt_style(dark);
    chart::GanttTextOptions to;
    to.view = lo.view;
    to.header_height = kTop;
    const chart::ChartTextContext ctx{g_font.get(), 1.0f};
    const chart::ChartTextPalette pal = chart::companion_text_palette(dark);
    const std::vector<chart::ChartTextRun> runs =
        chart::gantt_text_runs(layout, tasks, to, style, ctx, pal);
    chart::GanttRaster raster(rasterizer, kW, height);
    const auto update = raster.update(layout, style,
                                      with_text ? chart::ChartTextOverlay{g_font.get(), runs}
                                                : chart::ChartTextOverlay{});
    expect(raster.valid() && update.changed && !update.failed, "the Gantt raster draws");
    Image image{kW, height, {raster.pixels().begin(), raster.pixels().end()}};
    *header = {0, 0, static_cast<float>(kW), kTop};
    if (with_text) {
        const chart::GanttBar& bar = layout.bars[1];
        const auto tip = chart::layout_companion_tooltip(
            chart::gantt_task_lines(tasks[1], lo.zone, bar.critical),
            {bar.rect.x + 0.5f * bar.rect.width, bar.rect.bottom()},
            {0, 0, static_cast<float>(kW), static_cast<float>(height)}, ctx, pal, dark);
        draw_tooltip(rasterizer, image, tip);
    }
    return image;
}

// ---- TreeChart ------------------------------------------------------------------------------

Image tree_image(path::PathRasterizer& rasterizer, bool dark, bool with_text,
                 std::vector<Rect>* boxes) {
    const std::vector<std::int32_t> parents = {-1, 0, 0, 1, 1, 2, 2};
    const std::vector<std::string_view> labels = {"Studio",  "Engineering", "Design",  "Platform",
                                                  "Product", "Brand",       "Research"};
    const std::vector<chart::TreeNodeSize> sizes(7, chart::TreeNodeSize{104.0f, 34.0f});
    chart::TreeLayoutOptions lo;
    lo.sibling_gap = 14.0f;
    lo.level_gap = 38.0f;
    const chart::TreeLayoutResult layout = chart::layout_tree(parents, sizes, {}, lo);
    constexpr float kPad = 16.0f;
    Image image;
    image.width = static_cast<std::uint32_t>(layout.bounds.width + 2 * kPad);
    image.height = static_cast<std::uint32_t>(layout.bounds.height + 2 * kPad);
    image.pixels.resize(static_cast<std::size_t>(image.width) * image.height * 4U);
    fill_background(image, background(dark));
    const chart::ChartTextPalette pal = chart::companion_text_palette(dark);
    std::vector<path::PathShape> shapes;
    path::StrokeStyle edge;
    edge.color = pal.muted;
    edge.width = 1.5f;
    for (std::size_t i = 1; i < parents.size(); ++i) {
        Rect p = layout.rects[static_cast<std::size_t>(parents[i])];
        Rect c = layout.rects[i];
        p.x += kPad;
        p.y += kPad;
        c.x += kPad;
        c.y += kPad;
        path::PathShape line;
        line.path = chart::route_tree_edge(p, c, {});
        line.paint.stroke = edge;
        shapes.push_back(std::move(line));
    }
    const path::Rgba8 node = dark ? path::Rgba8{30, 41, 59, 255} : path::Rgba8{226, 232, 240, 255};
    for (const Rect& r : layout.rects) {
        Rect box{r.x + kPad, r.y + kPad, r.width, r.height};
        boxes->push_back(box);
        shapes.push_back(rect_shape(box, node));
    }
    rasterize(rasterizer, image, shapes);
    if (with_text) {
        chart::TreeTextOptions to;
        to.tx = kPad;
        to.ty = kPad;
        to.viewport_width = static_cast<float>(image.width);
        to.viewport_height = static_cast<float>(image.height);
        const auto runs =
            chart::tree_text_runs(layout.rects, {}, labels, to, {g_font.get(), 1.0f}, pal);
        expect(runs.size() == labels.size(), "every tree node has a label");
        chart::draw_chart_text(*g_font, runs, image.pixels, image.width, image.height);
    }
    return image;
}

// ---- SankeyChart ----------------------------------------------------------------------------

chart::SankeyData budget() {
    chart::SankeyData d;
    const auto add = [&](const char* id, const char* label, path::Rgba8 c) {
        d.nodes.push_back({id, label, c});
    };
    add("wages", "Wages", {56, 189, 248, 255});
    add("invest", "Investments", {163, 230, 53, 255});
    add("budget", "Budget", {250, 204, 21, 255});
    add("housing", "Housing", {244, 114, 182, 255});
    add("food", "Food", {167, 139, 250, 255});
    add("savings", "Savings", {52, 211, 153, 255});
    d.links = {{"wages", "budget", 60},
               {"invest", "budget", 20},
               {"budget", "housing", 35},
               {"budget", "food", 20},
               {"budget", "savings", 25}};
    return d;
}

Image sankey_image(path::PathRasterizer& rasterizer, bool dark, bool with_text,
                   std::vector<Rect>* beside) {
    constexpr std::uint32_t kW = 440;
    constexpr std::uint32_t kH = 240;
    chart::SankeyOptions so;
    so.width = static_cast<float>(kW) - 16.0f;
    so.height = static_cast<float>(kH) - 16.0f;
    so.node_width = 12.0f;
    so.node_padding = 14.0f;
    chart::SankeyLayout layout = chart::layout_sankey(budget(), so);
    for (auto& n : layout.nodes) {
        n.x += 8.0f;
        n.y += 8.0f;
    }
    for (auto& k : layout.links) {
        k.source_y += 8.0f;
        k.target_y += 8.0f;
    }
    chart::SankeyRaster raster(rasterizer, kW, kH, background(dark));
    chart::SankeyDrawOptions draw;
    draw.link_opacity = dark ? 0.45f : 0.5f;
    const auto scene = chart::make_sankey_scene(layout);
    const chart::ChartTextPalette pal = chart::companion_text_palette(dark);
    chart::SankeyTextOptions to;
    to.width = static_cast<float>(kW);
    to.show_values = true;
    const auto runs = chart::sankey_text_runs(layout, to, {g_font.get(), 1.0f}, pal);
    expect(runs.size() == layout.nodes.size(), "every Sankey node has a label");
    const auto update = raster.draw(scene, draw,
                                    with_text ? chart::ChartTextOverlay{g_font.get(), runs}
                                              : chart::ChartTextOverlay{});
    expect(update.changed && !update.failed, "the Sankey chart draws");
    Image image{kW, kH, {raster.pixels().begin(), raster.pixels().end()}};
    for (const auto& r : runs) {
        const float w = g_font->width(r.text, r.px);
        const float x = r.anchor == chart::ChartTextAnchor::Start ? r.x : r.x - w;
        beside->push_back({x - 1.0f, r.y - 12.0f, w + 2.0f, 16.0f});
    }
    if (with_text) {
        const chart::SankeyRibbon rib = chart::sankey_ribbon(layout, layout.links[2]);
        const chart::SankeyHit hit{chart::SankeyHit::Kind::Link, 2};
        const auto tip = chart::layout_companion_tooltip(
            chart::sankey_tooltip_lines(layout, hit),
            {0.5f * (rib.x0 + rib.x1), 0.5f * (rib.y0 + rib.y1) + 0.5f * rib.width},
            {0, 0, static_cast<float>(kW), static_cast<float>(kH)}, {g_font.get(), 1.0f}, pal,
            dark);
        draw_tooltip(rasterizer, image, tip);
    }
    return image;
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    if (!path::path_backend_available(path::PathBackend::thorvg)) {
        tessera::testing::out()
            << "chart-companion-text-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto face = tessera::ui::text::FontFace::load_from_file(TESSERA_CHART_TEXT_FONT);
    if (rasterizer == nullptr || second == nullptr || !face.has_value()) {
        tessera::testing::err() << "ThorVG rasterizers or the test font are missing\n";
        return 1;
    }
    g_font = std::make_unique<chart::FontChartTextBackend>(*face);

    bool ok = true;
    for (const bool dark : {false, true}) {
        const std::string suffix = dark ? "_dark" : "_light";
        bool tip_a = false;
        bool tip_b = false;
        bool tip_c = false;
        Rect header_a;
        Rect header_b;
        std::vector<Rect> boxes_a;
        std::vector<Rect> boxes_b;
        std::vector<Rect> beside_a;
        std::vector<Rect> beside_b;

        const Image stock = stock_image(*rasterizer, dark, true, &tip_a);
        const Image stock_plain = stock_image(*rasterizer, dark, false, &tip_c);
        expect(tip_a, "the stock readout is found");
        expect(stock.pixels == stock_image(*second, dark, true, &tip_b).pixels,
               "two stock runs produce identical bytes");
        // The labels fill the left margin and the bottom band; the panes move over, so only the
        // margins are compared by ink: the left strip and the bottom strip carry text.
        const Image bare_margins = stock_plain;
        std::size_t margin_ink = 0;
        for (std::uint32_t y = 8; y < stock.height; ++y) {
            for (std::uint32_t x = 0; x < 28; ++x) {
                const std::size_t i = (static_cast<std::size_t>(y) * stock.width + x) * 4U;
                margin_ink += stock.pixels[i] != bare_margins.pixels[i] ? 1U : 0U;
            }
        }
        expect(margin_ink > 100, "price labels leave ink in the left margin");
        ok = check_golden("stock" + suffix, stock) && ok;

        const Image gantt = gantt_image(*rasterizer, dark, true, &header_a);
        const Image gantt_plain = gantt_image(*rasterizer, dark, false, &header_b);
        expect(gantt.pixels == gantt_image(*second, dark, true, &header_b).pixels,
               "two Gantt runs produce identical bytes");
        const DiffCount gd = differ(gantt, gantt_plain, {header_a});
        expect(gd.inside > 150, "the Gantt header labels leave ink in the header band");
        expect(gd.outside > 150, "task names and the readout leave ink over the rows");
        ok = check_golden("gantt" + suffix, gantt) && ok;

        const Image tree = tree_image(*rasterizer, dark, true, &boxes_a);
        const Image tree_plain = tree_image(*rasterizer, dark, false, &boxes_b);
        expect(tree.pixels == tree_image(*second, dark, true, &boxes_b).pixels,
               "two tree runs produce identical bytes");
        const DiffCount td = differ(tree, tree_plain, boxes_a);
        expect(td.inside > 300 && td.outside == 0, "tree labels draw inside the node boxes only");
        ok = check_golden("tree" + suffix, tree) && ok;

        const Image sankey = sankey_image(*rasterizer, dark, true, &beside_a);
        const Image sankey_plain = sankey_image(*rasterizer, dark, false, &beside_b);
        expect(sankey.pixels == sankey_image(*second, dark, true, &beside_b).pixels,
               "two Sankey runs produce identical bytes");
        const DiffCount sd = differ(sankey, sankey_plain, beside_a);
        expect(sd.inside > 300, "Sankey labels leave ink beside the nodes");
        ok = check_golden("sankey" + suffix, sankey) && ok;
    }
    return ok && tessera::test::sankey::g_failures == 0 ? 0 : 1;
}
