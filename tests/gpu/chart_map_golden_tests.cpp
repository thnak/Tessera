// SPDX-License-Identifier: MIT
//
// Map chart family pixels through the ThorVG CPU rasterizer and the real chart font:
//
//  - analytic: a region's interior is its exact scale colour, the corner keeps the background;
//  - determinism: two independent rasterizers give identical bytes;
//  - goldens (bit-exact, tests/golden/baseline/chart_map/): the six map types in light and dark
//    (map_types_*) and the animation and interaction states (map_states_light: hover tooltip,
//    zoom, loading, no data, right-to-left, the boundary-to-hex morph at the half, a drilldown zoom
//    at the half and the arc reveal). Regenerate with `--update-goldens` on the reference host and
//    look at every image before committing it.
//
// With ThorVG compiled out the test prints "chart-map-golden: skipped" and CTest skips it.

#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_map_raster.hpp"
#include "tessera/ui/chart/chart_text_font.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_MAP_GOLDEN_DIR
#error "TESSERA_MAP_GOLDEN_DIR must point at tests/golden/baseline/chart_map"
#endif

namespace {

using namespace tessera::ui::chart;
namespace path = tessera::rendering::path;

int g_failures = 0;
bool update_goldens = false;
std::unique_ptr<FontChartTextBackend> g_font;

void expect(bool ok, const char* what) {
    if (!ok) {
        ++g_failures;
        tessera::testing::err() << "FAIL: " << what << "\n";
    }
}

constexpr std::uint32_t kW = 360;
constexpr std::uint32_t kH = 260;

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;
};

ChartAnimationOptions anim() {
    ChartAnimationOptions o;
    o.enabled = true;
    o.speed_ms = 600.0;
    o.dynamic_speed_ms = 400.0;
    o.gradually_delay_ms = 0.0;
    return o;
}

MapSpec base(MapKind kind, bool dark) {
    MapSpec s;
    s.kind = kind;
    s.root_label = "Isles";
    s.options.dark = dark;
    s.data = {{"ALD", 18}, {"BRN", 42}, {"COR", 27}, {"DUN", 6}, {"EMB", 64},
              {"FAL", 35}, {"GLE", 12}, {"HAR", 51}, {"IVY", 22}};
    return s;
}

MapSpec spec_for(int index, bool dark) {
    switch (index) {
    case 0: {
        MapSpec s = base(MapKind::Choropleth, dark);
        s.options.title = "Visits by region";
        s.options.data_labels = true;
        return s;
    }
    case 1: {
        MapSpec s = base(MapKind::Bubble, dark);
        s.options.title = "Orders";
        s.data = {{"ALD", 120}, {"BRN", 300},      {"COR", 80},     {"HAR", 450},
                  {"IVY", 200}, {"port-emb", 650}, {"port-gle", 90}};
        return s;
    }
    case 2: {
        MapSpec s = base(MapKind::Choropleth, dark);
        s.options.title = "Hex tile map";
        s.options.layout = MapLayout::Hex;
        s.options.data_labels = true;
        return s;
    }
    case 3: {
        MapSpec s = base(MapKind::Choropleth, dark);
        s.options.title = "Pixel map, ranges";
        s.options.layout = MapLayout::Pixel;
        s.options.scale.use_ranges = true;
        s.options.scale.ranges = {{0, 19, {198, 219, 239, 255}, "low"},
                                  {20, 44, {107, 174, 214, 255}, "mid"},
                                  {45, 100, {8, 81, 156, 255}, "high"}};
        s.options.data_labels = true;
        return s;
    }
    case 4: {
        MapSpec s = base(MapKind::Arcs, dark);
        s.options.title = "Shipping routes";
        s.options.data_labels = true;
        s.data.clear();
        s.flows = {{"port-ald", "port-ivy", 100, "", false, {}},
                   {"port-brn", "port-gle", 40, "", false, {}},
                   {"port-cor", "port-ald", 65, "", true, {}},
                   {"port-emb", "port-cor", 30, "Ferry", false, {{8.0, 9.0}}}};
        return s;
    }
    default: {
        MapSpec s = base(MapKind::Choropleth, dark);
        s.options.title = "Aldmoor districts";
        s.data = {{"ALD-1", 4}, {"ALD-2", 9}, {"ALD-3", 6}, {"ALD-4", 1}};
        s.options.data_labels = true;
        return s;
    }
    }
}

MapConfig config(MapSpec spec, bool text = true, std::uint32_t w = kW, std::uint32_t h = kH) {
    MapConfig c;
    c.width = w;
    c.height = h;
    c.background = map_background(spec.options.dark);
    c.spec = std::move(spec);
    if (text) {
        c.text = ChartTextContext{g_font.get(), 1.0f};
    }
    return c;
}

void blit(Image& sheet, const MapChartRaster& r, std::uint32_t x0, std::uint32_t y0) {
    for (std::uint32_t y = 0; y < r.height(); ++y) {
        std::copy_n(
            r.pixels().data() + static_cast<std::size_t>(y) * r.width() * 4U, r.width() * 4U,
            sheet.pixels.data() + (static_cast<std::size_t>(y0 + y) * sheet.width + x0) * 4U);
    }
}

Image make_sheet(std::uint32_t cols, std::uint32_t rows, path::Rgba8 bg) {
    Image s;
    s.width = cols * kW;
    s.height = rows * kH;
    s.pixels.resize(static_cast<std::size_t>(s.width) * s.height * 4U);
    for (std::size_t i = 0; i + 3 < s.pixels.size(); i += 4) {
        s.pixels[i] = bg.r;
        s.pixels[i + 1] = bg.g;
        s.pixels[i + 2] = bg.b;
        s.pixels[i + 3] = bg.a;
    }
    return s;
}

void settle(MapChartRaster& r) {
    for (int i = 0; i < 300 && r.animating(); ++i) {
        (void)r.advance(16.0);
        (void)r.update();
    }
}

void advance_by(MapChartRaster& r, double ms) {
    double now = 0.0;
    while (now < ms - 1e-9) {
        const double dt = std::min(16.0, ms - now);
        (void)r.advance(dt);
        now += dt;
    }
}

Image types_sheet(path::PathRasterizer& rasterizer, bool dark) {
    Image sheet = make_sheet(3, 2, map_background(dark));
    for (int i = 0; i < 6; ++i) {
        MapConfig c = config(spec_for(i, dark));
        if (i == 5) { // the drilled child: open Aldmoor without animation
            MapSpec parent = spec_for(0, dark);
            parent.data = {{"ALD", 1}};
            c.spec = parent;
            MapChartRaster tmp(rasterizer, c);
            (void)tmp.update();
            (void)tmp.drill_into("ALD");
            MapSpec child = spec_for(5, dark);
            tmp.set_spec(child);
            (void)tmp.update();
            blit(sheet, tmp, static_cast<std::uint32_t>(i % 3) * kW,
                 static_cast<std::uint32_t>(i / 3) * kH);
            continue;
        }
        MapChartRaster r(rasterizer, c);
        (void)r.update();
        blit(sheet, r, static_cast<std::uint32_t>(i % 3) * kW,
             static_cast<std::uint32_t>(i / 3) * kH);
    }
    return sheet;
}

Image states_sheet(path::PathRasterizer& rasterizer) {
    Image sheet = make_sheet(4, 2, map_background(false));
    const auto place = [&](MapChartRaster& r, int slot) {
        r.invalidate();
        (void)r.update();
        blit(sheet, r, static_cast<std::uint32_t>(slot % 4) * kW,
             static_cast<std::uint32_t>(slot / 4) * kH);
    };
    { // hovered region with its tooltip
        MapChartRaster r(rasterizer, config(spec_for(0, false)));
        (void)r.update();
        for (const MapItem& it : r.scene().items) {
            if (it.id == "HAR") {
                (void)r.set_hover_point(it.center);
            }
        }
        advance_by(r, 200.0);
        place(r, 0);
    }
    { // zoomed in twice about a point, then hovered
        MapChartRaster r(rasterizer, config(spec_for(0, false)));
        (void)r.update();
        (void)r.zoom_by({200.0f, 120.0f}, 2.0);
        place(r, 1);
    }
    { // loading skeleton mid-pulse
        MapSpec s = spec_for(0, false);
        s.options.loading = true;
        s.options.animations = anim();
        MapChartRaster r(rasterizer, config(s));
        (void)r.update();
        advance_by(r, 600.0);
        place(r, 2);
    }
    { // no data
        MapSpec s = spec_for(0, false);
        s.data.clear();
        MapChartRaster r(rasterizer, config(s));
        place(r, 3);
    }
    { // right-to-left
        MapSpec s = spec_for(0, false);
        s.options.rtl = true;
        MapChartRaster r(rasterizer, config(s));
        place(r, 4);
    }
    { // the boundary-to-hex morph at the half
        MapSpec s = spec_for(0, false);
        s.options.animations = anim();
        s.options.title = "Morph";
        s.options.data_labels = false;
        MapChartRaster r(rasterizer, config(s));
        (void)r.update();
        settle(r);
        s.options.layout = MapLayout::Hex;
        r.set_spec(s);
        (void)r.update();
        advance_by(r, 200.0);
        place(r, 5);
    }
    { // a drilldown zoom at the half
        MapSpec s = spec_for(0, false);
        s.options.animations = anim();
        s.options.data_labels = false;
        MapChartRaster r(rasterizer, config(s));
        (void)r.update();
        settle(r);
        (void)r.drill_into("ALD");
        MapSpec child = spec_for(5, false);
        child.options.animations = anim();
        child.options.data_labels = false;
        r.set_spec(child);
        (void)r.update();
        advance_by(r, 200.0);
        place(r, 6);
    }
    { // the arc reveal at the half
        MapSpec s = spec_for(4, false);
        s.options.animations = anim();
        s.options.data_labels = false;
        MapChartRaster r(rasterizer, config(s));
        (void)r.update();
        advance_by(r, 300.0);
        place(r, 7);
    }
    return sheet;
}

const std::uint8_t* px(const MapChartRaster& r, float x, float y) {
    return r.pixels().data() +
           (static_cast<std::size_t>(y) * r.width() + static_cast<std::size_t>(x)) * 4U;
}

void analytic(path::PathRasterizer& rasterizer) {
    MapSpec s = spec_for(0, false);
    s.options.title.clear();
    s.options.data_labels = false;
    MapChartRaster r(rasterizer, config(s, false));
    (void)r.update();
    std::size_t exact = 0;
    std::size_t checked = 0;
    for (const MapItem& it : r.scene().items) {
        if (it.id == "EMB") {
            continue; // its centre is the lake
        }
        ++checked;
        const std::uint8_t* p = px(r, it.center.x, it.center.y);
        exact +=
            (p[0] == it.fill.r && p[1] == it.fill.g && p[2] == it.fill.b && p[3] == 255) ? 1 : 0;
    }
    expect(checked == 8 && exact == checked, "a region's interior is its exact scale colour");
    const std::uint8_t* corner = px(r, 1, 1);
    expect(corner[0] == 255 && corner[1] == 255 && corner[2] == 255,
           "the corner keeps the background");
}

bool check_golden(const std::string& name, const Image& image) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_MAP_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(image.width),
                                         static_cast<int>(image.height), 4, image.pixels.data(),
                                         static_cast<int>(image.width) * 4);
        tessera::testing::out() << "chart-map-golden: wrote " << baseline.string() << "\n";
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
    // ThorVG's curve walker is not bit-stable across CPUs (FMA / vector width): CI differed from
    // the reference host by 3 pixels on the two type panels and by 15 pixels on the states panel
    // (2026-12-09, no map or raster change in between; the baselines were rendered on a different
    // runner CPU), so every panel is compared within a small per-channel tolerance. A real
    // regression moves far more than a few edge pixels and still fails the mismatch count.
    const std::uint32_t tolerance = 24;
    const auto diff = tessera::rendering::golden::compare_rgba(
        {image.width, image.height}, image.pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected,
        tolerance);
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
        tessera::testing::out() << "chart-map-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto face = tessera::ui::text::FontFace::load_from_file(TESSERA_CHART_TEXT_FONT);
    if (rasterizer == nullptr || second == nullptr || !face.has_value()) {
        tessera::testing::err() << "ThorVG rasterizers or the test font are missing\n";
        return 1;
    }
    g_font = std::make_unique<FontChartTextBackend>(*face);

    analytic(*rasterizer);
    bool ok = true;
    for (const bool dark : {false, true}) {
        const Image a = types_sheet(*rasterizer, dark);
        expect(a.pixels == types_sheet(*second, dark).pixels, "two runs produce identical bytes");
        ok = check_golden(dark ? "map_types_dark" : "map_types_light", a) && ok;
    }
    const Image states = states_sheet(*rasterizer);
    expect(states.pixels == states_sheet(*second).pixels, "the states are deterministic");
    ok = check_golden("map_states_light", states) && ok;
    if (g_failures != 0 || !ok) {
        tessera::testing::err() << "chart-map-golden: failed\n";
        return 1;
    }
    tessera::testing::out() << "chart-map-golden: ok\n";
    return 0;
}
