// SPDX-License-Identifier: MIT
//
// Matrix chart group pixels through the ThorVG CPU rasterizer and the real chart font:
//
//  - analytic: a heatmap cell's centre is its exact scale colour, a range bar's centre its series
//    colour, the corners keep the background;
//  - determinism: two independent rasterizers give identical bytes;
//  - goldens (bit-exact, tests/golden/baseline/chart_matrix/): the six types in light and dark
//    (matrix_types_*), the reveal at fixed instants (matrix_reveal_light), and the hover, keyboard
//    focus, drill-down, range scale and RTL states (matrix_states_light). Regenerate with
//    `--update-goldens` on the reference host and look at every image before committing it.
//
// With ThorVG compiled out the test prints "chart-matrix-golden: skipped" and CTest skips it.

#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_matrix_raster.hpp"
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

#ifndef TESSERA_MATRIX_GOLDEN_DIR
#error "TESSERA_MATRIX_GOLDEN_DIR must point at tests/golden/baseline/chart_matrix"
#endif

namespace {

using namespace tessera::ui::chart;
namespace path = tessera::rendering::path;
using tessera::rendering::rhi::Rect;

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
constexpr std::uint32_t kH = 240;

struct Image {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> pixels;
};

MatrixSpec heatmap_spec(bool dark) {
    MatrixSpec s;
    s.kind = MatrixKind::Heatmap;
    s.options.dark = dark;
    s.options.title = "Visits by hour";
    s.heatmap.rows = {"Mon", "Tue", "Wed", "Thu", "Fri"};
    s.heatmap.columns = {"8", "9", "10", "11", "12", "13", "14", "15"};
    for (int r = 0; r < 5; ++r) {
        std::vector<double> row;
        for (int c = 0; c < 8; ++c) {
            row.push_back(static_cast<double>(((r + 2) * 17 + c * c * 5 + (c % 3) * 11) % 63));
        }
        s.heatmap.values.push_back(row);
    }
    s.heatmap.values[2][4] = std::nan("");
    return s;
}

MatrixSpec ranged_heatmap(bool dark) {
    MatrixSpec s = heatmap_spec(dark);
    s.options.title = "Load bands";
    s.options.heat_scale.use_ranges = true;
    s.options.heat_scale.ranges = {{0, 20, {72, 160, 120, 255}, "low"},
                                   {20.0001, 40, {232, 184, 60, 255}, "medium"},
                                   {40.0001, 70, {214, 84, 84, 255}, "high"}};
    return s;
}

MatrixSpec treemap_spec(bool dark) {
    MatrixSpec s;
    s.kind = MatrixKind::Treemap;
    s.options.dark = dark;
    s.options.title = "Disk usage (GB)";
    s.treemap.name = "disk";
    const auto leaf = [](const char* n, double v) { return TreemapNode{n, v, {}, std::nullopt}; };
    TreemapNode media{
        "media", 0, {leaf("video", 120), leaf("photos", 70), leaf("music", 35)}, std::nullopt};
    TreemapNode code{"code",
                     0,
                     {leaf("repos", 60), leaf("builds", 45), leaf("deps", 30), leaf("docs", 8)},
                     std::nullopt};
    TreemapNode sys{
        "system", 0, {leaf("apps", 55), leaf("cache", 25), leaf("logs", 6)}, std::nullopt};
    s.treemap.children = {media, code, sys, leaf("trash", 18)};
    return s;
}

MatrixSpec boxplot_spec(bool dark) {
    MatrixSpec s;
    s.kind = MatrixKind::BoxPlot;
    s.options.dark = dark;
    s.options.title = "Response time (ms)";
    s.boxes = {
        {"API", {12, 14, 15, 16, 18, 19, 21, 22, 24, 26, 55}, std::nullopt, std::nullopt},
        {"Web", {20, 24, 25, 28, 30, 33, 35, 38, 41, 44}, std::nullopt, std::nullopt},
        {"DB", {8, 9, 10, 10, 11, 12, 13, 14, 15, 15, 16, 2, 40}, std::nullopt, std::nullopt},
        {"Cache", {}, BoxPlotSummary{3, 4, 5, 6, 9, {}, 0}, std::nullopt}};
    return s;
}

MatrixSpec range_bar_spec(bool dark) {
    MatrixSpec s;
    s.kind = MatrixKind::RangeBar;
    s.options.dark = dark;
    s.options.title = "Planned and actual";
    s.bars.categories = {"Design", "Build", "Test", "Ship"};
    s.bars.series = {{"plan",
                      {{0, 0, 8, "", std::nullopt},
                       {1, 6, 22, "", std::nullopt},
                       {2, 18, 30, "", std::nullopt},
                       {3, 28, 34, "", std::nullopt}}},
                     {"actual",
                      {{0, 0, 10, "", std::nullopt},
                       {1, 8, 27, "", std::nullopt},
                       {2, 24, 33, "", std::nullopt},
                       {3, 33, 38, "", std::nullopt}}}};
    return s;
}

MatrixSpec range_area_spec(bool dark) {
    MatrixSpec s;
    s.kind = MatrixKind::RangeArea;
    s.options.dark = dark;
    s.options.title = "Temperature range";
    s.options.curve = ChartCurve::Smooth;
    s.area.categories = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul"};
    s.area.series = {
        {"Oslo", {-8, -7, -3, 2, 7, 11, 14}, {-1, 0, 5, 10, 16, 20, 23}, std::nullopt},
        {"Rome", {3, 4, 6, 9, 13, 17, 20}, {12, 14, 17, 20, 25, 30, 33}, std::nullopt}};
    return s;
}

MatrixSpec timeline_spec(bool dark) {
    MatrixSpec s;
    s.kind = MatrixKind::Timeline;
    s.options.dark = dark;
    s.options.title = "Release schedule";
    s.options.axis.time = true;
    constexpr double kDay = 86'400'000'000.0;
    const double t0 = 1'767'571'200'000'000.0; // 2026-01-05T00:00:00Z
    s.bars.categories = {"Backend", "Frontend", "QA"};
    const auto bar = [&](std::size_t c, double a, double b, const char* label) {
        return RangeBarItem{c, t0 + a * kDay, t0 + b * kDay, label, std::nullopt};
    };
    s.bars.series = {{"build",
                      {bar(0, 0, 9, "API"), bar(0, 7, 14, "Auth"), bar(0, 16, 24, "Sync"),
                       bar(1, 2, 12, "UI"), bar(1, 14, 22, "Polish")}},
                     {"verify", {bar(2, 10, 15, "Smoke"), bar(2, 20, 28, "Regress")}}};
    return s;
}

MatrixSpec spec_for(int index, bool dark) {
    switch (index) {
    case 0:
        return heatmap_spec(dark);
    case 1:
        return treemap_spec(dark);
    case 2:
        return boxplot_spec(dark);
    case 3:
        return range_bar_spec(dark);
    case 4:
        return range_area_spec(dark);
    default:
        return timeline_spec(dark);
    }
}

MatrixConfig config(MatrixSpec spec, std::uint32_t w = kW, std::uint32_t h = kH, bool text = true) {
    MatrixConfig c;
    c.width = w;
    c.height = h;
    c.background = matrix_background(spec.options.dark);
    c.spec = std::move(spec);
    if (text) {
        c.text = ChartTextContext{g_font.get(), 1.0f};
    }
    return c;
}

void blit(Image& sheet, const MatrixChartRaster& r, std::uint32_t x0, std::uint32_t y0) {
    for (std::uint32_t y = 0; y < r.height(); ++y) {
        std::copy_n(
            r.pixels().data() + static_cast<std::size_t>(y) * r.width() * 4U, r.width() * 4U,
            sheet.pixels.data() + (static_cast<std::size_t>(y0 + y) * sheet.width + x0) * 4U);
    }
}

Image make_sheet(std::uint32_t cols, std::uint32_t rows, std::uint32_t w, std::uint32_t h,
                 path::Rgba8 bg) {
    Image s;
    s.width = cols * w;
    s.height = rows * h;
    s.pixels.resize(static_cast<std::size_t>(s.width) * s.height * 4U);
    for (std::size_t i = 0; i + 3 < s.pixels.size(); i += 4) {
        s.pixels[i] = bg.r;
        s.pixels[i + 1] = bg.g;
        s.pixels[i + 2] = bg.b;
        s.pixels[i + 3] = bg.a;
    }
    return s;
}

Image types_sheet(path::PathRasterizer& rasterizer, bool dark) {
    Image sheet = make_sheet(3, 2, kW, kH, matrix_background(dark));
    for (int i = 0; i < 6; ++i) {
        MatrixChartRaster r(rasterizer, config(spec_for(i, dark)));
        (void)r.update();
        blit(sheet, r, static_cast<std::uint32_t>(i % 3) * kW,
             static_cast<std::uint32_t>(i / 3) * kH);
    }
    return sheet;
}

ChartAnimationOptions anim() {
    ChartAnimationOptions o;
    o.enabled = true;
    o.speed_ms = 800.0;
    o.gradually_delay_ms = 150.0;
    return o;
}

Image reveal_sheet(path::PathRasterizer& rasterizer) {
    constexpr std::uint32_t w = 270;
    constexpr std::uint32_t h = 180;
    constexpr double instants[] = {0.0, 200.0, 400.0, 1500.0};
    Image sheet = make_sheet(4, 3, w, h, matrix_background(false));
    const int kinds[] = {0, 1, 3};
    for (int row = 0; row < 3; ++row) {
        MatrixSpec s = spec_for(kinds[row], false);
        s.options.animations = anim();
        s.options.title.clear();
        MatrixChartRaster r(rasterizer, config(s, w, h));
        (void)r.update();
        double now = 0.0;
        for (int col = 0; col < 4; ++col) {
            while (now < instants[col] - 1e-9) {
                (void)r.advance(std::min(16.0, instants[col] - now));
                now += std::min(16.0, instants[col] - now);
            }
            r.invalidate();
            (void)r.update();
            blit(sheet, r, static_cast<std::uint32_t>(col) * w,
                 static_cast<std::uint32_t>(row) * h);
        }
    }
    return sheet;
}

Image states_sheet(path::PathRasterizer& rasterizer) {
    Image sheet = make_sheet(3, 2, kW, kH, matrix_background(false));
    const auto place = [&](MatrixChartRaster& r, int slot) {
        r.invalidate();
        (void)r.update();
        blit(sheet, r, static_cast<std::uint32_t>(slot % 3) * kW,
             static_cast<std::uint32_t>(slot / 3) * kH);
    };
    { // heatmap, hovered cell with its tooltip
        MatrixChartRaster r(rasterizer, config(heatmap_spec(false)));
        (void)r.update();
        const Rect c = r.scene().items[11].rect;
        (void)r.set_hover_point({c.x + c.width * 0.5f, c.y + c.height * 0.5f});
        for (int i = 0; i < 20; ++i) {
            (void)r.advance(16.0);
        }
        place(r, 0);
    }
    { // range-band heatmap with keyboard focus
        MatrixChartRaster r(rasterizer, config(ranged_heatmap(false)));
        (void)r.update();
        (void)r.key(ChartKey::Home);
        for (int i = 0; i < 9; ++i) {
            (void)r.key(ChartKey::Right);
        }
        (void)r.key(ChartKey::Down);
        place(r, 1);
    }
    { // treemap drilled into "code" with a breadcrumb
        MatrixChartRaster r(rasterizer, config(treemap_spec(false)));
        (void)r.update();
        (void)r.drill_into(5);
        (void)r.update();
        place(r, 2);
    }
    { // box plot, hovered outlier
        MatrixChartRaster r(rasterizer, config(boxplot_spec(true)));
        (void)r.update();
        for (std::size_t i = 0; i < r.scene().items.size(); ++i) {
            if (r.scene().items[i].shape == MatrixShape::Circle) {
                const Rect o = r.scene().items[i].rect;
                (void)r.set_hover_point({o.x + o.width * 0.5f, o.y + o.height * 0.5f});
                break;
            }
        }
        for (int i = 0; i < 20; ++i) {
            (void)r.advance(16.0);
        }
        place(r, 3);
    }
    { // range area, hovered band, dark
        MatrixChartRaster r(rasterizer, config(range_area_spec(true)));
        (void)r.update();
        const Rect q = r.scene().items[11].rect;
        (void)r.set_hover_point({q.x, q.y + q.height * 0.5f});
        for (int i = 0; i < 20; ++i) {
            (void)r.advance(16.0);
        }
        place(r, 4);
    }
    { // timeline in RTL
        MatrixSpec s = timeline_spec(false);
        s.options.rtl = true;
        MatrixChartRaster r(rasterizer, config(s));
        (void)r.update();
        place(r, 5);
    }
    return sheet;
}

const std::uint8_t* px(const MatrixChartRaster& r, float x, float y) {
    return r.pixels().data() +
           (static_cast<std::size_t>(y) * r.width() + static_cast<std::size_t>(x)) * 4U;
}

void analytic(path::PathRasterizer& rasterizer) {
    MatrixSpec s = heatmap_spec(false);
    s.options.title.clear();
    s.options.cell_gap = 0.0f;
    MatrixChartRaster r(rasterizer, config(s, kW, kH, false));
    (void)r.update();
    std::size_t exact = 0;
    for (const MatrixItem& it : r.scene().items) {
        const std::uint8_t* p =
            px(r, it.rect.x + it.rect.width * 0.5f, it.rect.y + it.rect.height * 0.5f);
        if (it.fill.a < 255) {
            ++exact; // a translucent no-data cell blends with the background
            continue;
        }
        exact +=
            (p[0] == it.fill.r && p[1] == it.fill.g && p[2] == it.fill.b && p[3] == 255) ? 1 : 0;
    }
    expect(exact == r.scene().items.size(), "a cell's centre is its exact colour");
    const std::uint8_t* corner = px(r, 1, 1);
    expect(corner[0] == 255 && corner[1] == 255 && corner[2] == 255,
           "the corner keeps the background");
    MatrixSpec b = range_bar_spec(true);
    b.options.title.clear();
    MatrixChartRaster rb(rasterizer, config(b, kW, kH, false));
    (void)rb.update();
    const MatrixItem& bar = rb.scene().items[1];
    const std::uint8_t* p =
        px(rb, bar.rect.x + bar.rect.width * 0.5f, bar.rect.y + bar.rect.height * 0.5f);
    expect(p[0] == bar.fill.r && p[1] == bar.fill.g && p[2] == bar.fill.b,
           "a range bar's centre is its series colour");
    expect(bar.fill.b != matrix_palette(MatrixOptions{}).front().b, "the dark palette is lifted");
}

bool check_golden(const std::string& name, const Image& image) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_MATRIX_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(image.width),
                                         static_cast<int>(image.height), 4, image.pixels.data(),
                                         static_cast<int>(image.width) * 4);
        tessera::testing::out() << "chart-matrix-golden: wrote " << baseline.string() << "\n";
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
        {image.width, image.height}, image.pixels,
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
        tessera::testing::out() << "chart-matrix-golden: skipped (ThorVG is not compiled in)\n";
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
        ok = check_golden(dark ? "matrix_types_dark" : "matrix_types_light", a) && ok;
    }
    ok = check_golden("matrix_reveal_light", reveal_sheet(*rasterizer)) && ok;
    ok = check_golden("matrix_states_light", states_sheet(*rasterizer)) && ok;
    if (g_failures != 0 || !ok) {
        tessera::testing::err() << "chart-matrix-golden: failed\n";
        return 1;
    }
    tessera::testing::out() << "chart-matrix-golden: ok\n";
    return 0;
}
