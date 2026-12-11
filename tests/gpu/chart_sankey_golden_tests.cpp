// SPDX-License-Identifier: MIT
//
// Sankey pixels through the ThorVG CPU rasterizer:
//
//  - analytic: a node's middle is its exact (opaque) colour, the ribbon colour runs from the source
//    colour at its left end to the target colour at its right end, the background is untouched
//    where nothing is drawn;
//  - determinism: two independent runs produce identical bytes;
//  - golden: a gradient diagram and a hovered, looped, solid-ribbon diagram side by side against
//    tests/golden/baseline/chart_sankey/sankey_panel.png, bit-exact. Regenerate with
//    `--update-goldens` on the reference host;
//  - surface golden: the same budget through SankeyChartRaster (the make_sankey unit), plain and
//    hovered with solid ribbons, against sankey_surface.png.
//
// With ThorVG compiled out the test prints "chart-sankey-golden: skipped" and CTest skips it.

#include "chart_sankey_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_sankey_draw.hpp"
#include "tessera/ui/chart/sankey_chart.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_SANKEY_GOLDEN_DIR
#error "TESSERA_SANKEY_GOLDEN_DIR must point at tests/golden/baseline/chart_sankey"
#endif

namespace {

using namespace tessera::test::sankey;
namespace path = tessera::rendering::path;

constexpr std::uint32_t kW = 320;
constexpr std::uint32_t kH = 200;
constexpr path::Rgba8 kBackground{18, 22, 30, 255};
bool update_goldens = false;

chart::SankeyData budget(bool cycle) {
    chart::SankeyData d;
    const auto add = [&](const char* id, path::Rgba8 c) { d.nodes.push_back({id, id, c}); };
    add("invest", {163, 230, 53, 255});
    add("wages", {56, 189, 248, 255});
    add("budget", {250, 204, 21, 255});
    add("housing", {244, 114, 182, 255});
    add("food", {167, 139, 250, 255});
    add("savings", {52, 211, 153, 255});
    d.links = {{"wages", "budget", 60},
               {"invest", "budget", 20},
               {"budget", "housing", 35},
               {"budget", "food", 20},
               {"budget", "savings", 25}};
    if (cycle) {
        d.links.push_back({"savings", "invest", 8}); // savings feed investments: a cycle
    }
    return d;
}

chart::SankeyOptions layout_options(bool loops) {
    chart::SankeyOptions o;
    o.width = static_cast<float>(kW) - 8.0f;
    o.height = static_cast<float>(kH) - 8.0f;
    o.node_width = 12.0f;
    o.node_padding = 10.0f;
    o.loop_back_edges = loops;
    return o;
}

chart::SankeyLayout shifted(chart::SankeyLayout l) {
    for (auto& n : l.nodes) {
        n.x += 4.0f;
        n.y += 4.0f;
    }
    for (auto& k : l.links) {
        k.source_y += 4.0f;
        k.target_y += 4.0f;
    }
    return l;
}

const std::uint8_t* px(const chart::SankeyRaster& r, float x, float y) {
    return r.pixels().data() +
           (static_cast<std::size_t>(y) * r.width() + static_cast<std::size_t>(x)) * 4U;
}

bool analytic(path::PathRasterizer& rasterizer) {
    const auto layout = shifted(chart::layout_sankey(budget(false), layout_options(false)));
    chart::SankeyRaster raster(rasterizer, kW, kH, kBackground);
    const auto u = raster.draw(chart::make_sankey_scene(layout));
    expect(u.changed && !u.failed, "the diagram draws");
    for (const auto& n : layout.nodes) {
        const std::uint8_t* p = px(raster, n.x + 6.0f, n.y + 0.5f * n.height);
        expect(p[0] == n.color.r && p[1] == n.color.g && p[2] == n.color.b && p[3] == 255,
               "a node's middle is its exact colour");
    }
    expect(px(raster, 1, 1)[0] == kBackground.r && px(raster, kW - 2, kH - 2)[2] == kBackground.b,
           "the corners keep the background");
    // The wages -> budget ribbon (the first link): red-ish end near the source, budget colour near
    // the target.
    const chart::SankeyRibbon r = chart::sankey_ribbon(layout, layout.links[0]);
    const float ly = r.y0 + 0.5f * r.width;
    const std::uint8_t* left = px(raster, r.x0 + 4.0f, ly);
    const std::uint8_t* right = px(raster, r.x1 - 4.0f, r.y1 + 0.5f * r.width);
    expect(left[2] > right[2] + 20 && right[0] > left[0] + 20,
           "the ribbon goes from the source colour (blue-ish) to the target colour (yellow-ish)");
    expect(left[3] == 255 && right[3] == 255, "an opaque background stays opaque");
    return g_failures == 0;
}

std::vector<std::uint8_t> panel(path::PathRasterizer& rasterizer) {
    std::vector<std::uint8_t> image(static_cast<std::size_t>(2 * kW) * kH * 4U);
    const auto place = [&](const chart::SankeyRaster& r, std::uint32_t x0) {
        for (std::uint32_t y = 0; y < kH; ++y) {
            std::copy_n(r.pixels().data() + static_cast<std::size_t>(y) * kW * 4U, kW * 4U,
                        image.data() + (static_cast<std::size_t>(y) * 2 * kW + x0) * 4U);
        }
    };
    chart::SankeyRaster left(rasterizer, kW, kH, kBackground);
    (void)left.draw(chart::make_sankey_scene(
        shifted(chart::layout_sankey(budget(false), layout_options(false)))));
    place(left, 0);
    const auto looped = shifted(chart::layout_sankey(budget(true), layout_options(true)));
    const auto hover = chart::sankey_highlight(looped, {chart::SankeyHit::Kind::Node, 2}, 0.2f);
    chart::SankeyDrawOptions solid;
    solid.gradient = false;
    solid.link_opacity = 0.6f;
    chart::SankeyRaster right(rasterizer, kW, kH, kBackground);
    (void)right.draw(chart::make_sankey_scene(looped, &hover), solid);
    place(right, kW);
    return image;
}

// The same budget through SankeyChartRaster, the unit ChartSurface::make_sankey hosts (issue
// #1614): the plain diagram, then the same raster hovered on the housing node with solid ribbons
// (the links that do not reach housing dim).
std::vector<std::uint8_t> surface_panel(path::PathRasterizer& rasterizer) {
    std::vector<std::uint8_t> image(static_cast<std::size_t>(2 * kW) * kH * 4U);
    chart::SankeyChartConfig config;
    config.width = kW;
    config.height = kH;
    config.background = kBackground;
    config.spec.data = budget(false);
    config.spec.options.node_width = 12.0f;
    config.spec.options.node_padding = 10.0f;
    const auto place = [&](const chart::SankeyChartRaster& r, std::uint32_t x0) {
        for (std::uint32_t y = 0; y < kH; ++y) {
            std::copy_n(r.pixels().data() + static_cast<std::size_t>(y) * kW * 4U, kW * 4U,
                        image.data() + (static_cast<std::size_t>(y) * 2 * kW + x0) * 4U);
        }
    };
    chart::SankeyChartRaster left(rasterizer, config);
    (void)left.update();
    place(left, 0);
    config.spec.options.gradient = false;
    chart::SankeyChartRaster right(rasterizer, config);
    const chart::SankeyNodeLayout& housing = right.layout().nodes[3];
    (void)right.set_hover_point(
        {housing.x + 0.5f * housing.width, housing.y + 0.5f * housing.height});
    (void)right.update();
    place(right, kW);
    return image;
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_SANKEY_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote =
            stbi_write_png(baseline.string().c_str(), static_cast<int>(2 * kW),
                           static_cast<int>(kH), 4, pixels.data(), static_cast<int>(2 * kW) * 4);
        tessera::testing::out() << "chart-sankey-golden: wrote " << baseline.string() << "\n";
        return wrote != 0;
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        tessera::testing::err() << "cannot read baseline " << baseline.string() << "\n";
        return false;
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {2 * kW, kH}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    if (diff.mismatched != 0 || diff.size_mismatch) {
        tessera::testing::err() << name << " differs from the baseline in " << diff.mismatched
                                << " pixels\n";
        return false;
    }
    return true;
}

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    if (!path::path_backend_available(path::PathBackend::thorvg)) {
        tessera::testing::out() << "chart-sankey-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (rasterizer == nullptr || second == nullptr) {
        tessera::testing::err() << "ThorVG rasterizers are missing\n";
        return 1;
    }
    bool ok = analytic(*rasterizer);
    const auto image = panel(*rasterizer);
    expect(image == panel(*second), "two independent runs produce identical bytes");
    ok = check_golden("sankey_panel", image) && ok;
    const auto surface = surface_panel(*rasterizer);
    expect(surface == surface_panel(*second), "the surface raster is deterministic too");
    ok = check_golden("sankey_surface", surface) && ok;
    return ok && g_failures == 0 ? 0 : 1;
}
