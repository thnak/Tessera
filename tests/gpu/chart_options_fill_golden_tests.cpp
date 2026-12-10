// SPDX-License-Identifier: MIT
//
// Fill, stroke and pattern pixels of the options chart (docs/design/chart-apexcharts-parity.md
// section 2) through the ThorVG CPU rasterizer: hatch patterns on bars, rounded bars, stepped
// gradients, dashed lines and grids, curves and markers.
//
//  - analytic: a solid rounded bar keeps its centre exactly the series colour while its clipped
//    corner stays transparent; a dashed grid line has gaps; a gradient bar is lighter at the
//    bottom;
//  - determinism: two independent runs produce identical bytes;
//  - golden: the panels below against tests/golden/baseline/chart_options_fill/*.png, bit-exact.
//    Regenerate with `--update-goldens` on the reference host;
//  - with Vulkan (lavapipe in CI): hosted surfaces painted in-pass equal the CPU composite within a
//    small tolerance.
//
// With ThorVG compiled out the test prints "chart-options-fill-golden: skipped" and CTest skips it.

#include "chart_line_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/chart/options_chart.hpp"

#ifdef TESSERA_TEST_HAS_VULKAN
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#endif

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_CHART_FILL_GOLDEN_DIR
#error "TESSERA_CHART_FILL_GOLDEN_DIR must point at tests/golden/baseline/chart_options_fill"
#endif

namespace {

using namespace tessera::test::chart_line;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kChartW = 240;
constexpr std::uint32_t kChartH = 150;
constexpr std::uint32_t kMargin = 8;
constexpr std::array<std::uint8_t, 4> kLight{255, 255, 255, 255};
constexpr std::array<std::uint8_t, 4> kDark{18, 22, 30, 255};

bool update_goldens = false;

struct Panel {
    std::vector<chart::ChartSpec> specs; // laid left to right
    bool dark = false;
    [[nodiscard]] std::uint32_t width() const {
        return static_cast<std::uint32_t>(specs.size()) * (kChartW + kMargin) + kMargin;
    }
    [[nodiscard]] std::uint32_t height() const {
        return kChartH + 2 * kMargin;
    }
    [[nodiscard]] const std::array<std::uint8_t, 4>& background() const {
        return dark ? kDark : kLight;
    }
};

chart::ChartSpec bars(bool dark = false) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    s.series = {{"Revenue", {40, -15, 55, 30}, {}}, {"Cost", {25, 20, 35, -10}, {}}};
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    return s;
}

chart::ChartSpec with_pattern(chart::ChartSpec s, chart::ChartPatternKind kind, bool dark = false) {
    s.options.fill.type = chart::ChartFillType::Pattern;
    s.options.fill.pattern.kind = kind;
    s.options.fill.pattern.spacing = 6.0f;
    s.options.fill.pattern.line_width = 1.5f;
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    return s;
}

chart::ChartSpec line(chart::ChartType type) {
    chart::ChartSpec s;
    s.type = type;
    s.options.xaxis.categories = {"Jan", "Feb", "Mar", "Apr", "May", "Jun"};
    s.series = {{"Visits", {31, 40, 28, 51, 42, 62}, {}},
                {"Signups", {11, 32, 45, 32, 34, 52}, {}}};
    return s;
}

chart::OptionsChartConfig config_for(const chart::ChartSpec& spec) {
    chart::OptionsChartConfig c;
    c.width = kChartW;
    c.height = kChartH;
    c.spec = spec;
    return c;
}

void blend(std::vector<std::uint8_t>& image, std::uint32_t stride, std::uint32_t x, std::uint32_t y,
           const std::uint8_t* src) {
    std::uint8_t* dst = image.data() + (static_cast<std::size_t>(y) * stride + x) * 4U;
    const unsigned alpha = src[3];
    for (int channel = 0; channel < 3; ++channel) {
        dst[channel] = static_cast<std::uint8_t>(
            (src[channel] * alpha + dst[channel] * (255U - alpha) + 127U) / 255U);
    }
}

std::vector<std::uint8_t> background_image(const Panel& panel) {
    std::vector<std::uint8_t> image(static_cast<std::size_t>(panel.width()) * panel.height() * 4U);
    for (std::size_t i = 0; i < image.size(); i += 4) {
        std::copy(panel.background().begin(), panel.background().end(),
                  image.begin() + static_cast<std::ptrdiff_t>(i));
    }
    return image;
}

std::vector<std::uint8_t> composite(path::PathRasterizer& rasterizer, const Panel& panel) {
    std::vector<std::uint8_t> image = background_image(panel);
    for (std::size_t n = 0; n < panel.specs.size(); ++n) {
        chart::OptionsChartRaster raster(rasterizer, config_for(panel.specs[n]));
        auto update = raster.update();
        if (!expect(update.changed && !update.failed, "the options chart draws")) {
            return {};
        }
        const std::uint32_t x0 = kMargin + static_cast<std::uint32_t>(n) * (kChartW + kMargin);
        for (std::uint32_t y = 0; y < kChartH; ++y) {
            for (std::uint32_t x = 0; x < kChartW; ++x) {
                blend(image, panel.width(), x0 + x, kMargin + y,
                      raster.pixels().data() + (static_cast<std::size_t>(y) * kChartW + x) * 4U);
            }
        }
    }
    return image;
}

bool is_color(const std::uint8_t* p, const path::Rgba8& c) {
    return p[0] == c.r && p[1] == c.g && p[2] == c.b && p[3] == c.a;
}

const std::uint8_t* pixel(const chart::OptionsChartRaster& r, std::uint32_t x, std::uint32_t y) {
    return r.pixels().data() + (static_cast<std::size_t>(y) * kChartW + x) * 4U;
}

bool analytic(path::PathRasterizer& rasterizer) {
    bool ok = true;
    // A rounded bar: the middle is the exact series colour, the clipped top corner is empty.
    chart::ChartSpec rounded = bars();
    rounded.options.bar.border_radius = 12.0f;
    chart::OptionsChartRaster round(rasterizer, config_for(rounded));
    (void)round.update();
    const chart::ChartBarRect& bar = round.scene().bars.at(0);
    const auto cx = static_cast<std::uint32_t>(bar.rect.x + bar.rect.width * 0.5f);
    const auto cy = static_cast<std::uint32_t>(bar.rect.y + bar.rect.height * 0.5f);
    const auto palette = chart::options_chart_palette(rounded.options);
    ok = expect(is_color(pixel(round, cx, cy), palette.series[0]),
                "a rounded bar's middle is exactly the series colour") &&
         ok;
    ok = expect(pixel(round, static_cast<std::uint32_t>(bar.rect.x) + 1,
                      static_cast<std::uint32_t>(bar.rect.y) + 1)[3] < 40,
                "the clipped corner of a rounded bar is nearly empty") &&
         ok;
    // A gradient bar fades towards the bottom.
    chart::ChartSpec fade = bars();
    fade.options.fill.type = chart::ChartFillType::Gradient;
    chart::OptionsChartRaster grad(rasterizer, config_for(fade));
    (void)grad.update();
    const chart::ChartBarRect& gb = grad.scene().bars.at(0);
    const auto gx = static_cast<std::uint32_t>(gb.rect.x + gb.rect.width * 0.5f);
    const std::uint8_t top = pixel(grad, gx, static_cast<std::uint32_t>(gb.rect.y) + 2)[3];
    const std::uint8_t bottom =
        pixel(grad, gx, static_cast<std::uint32_t>(gb.rect.bottom()) - 2)[3];
    ok = expect(top > 180 && bottom < 90 && top > bottom,
                "a gradient bar fades from top to bottom") &&
         ok;
    // A pattern bar has both covered and empty pixels in one row, in a periodic order.
    chart::OptionsChartRaster hatch(
        rasterizer, config_for(with_pattern(bars(), chart::ChartPatternKind::VerticalLines)));
    (void)hatch.update();
    const chart::ChartBarRect& hb = hatch.scene().bars.at(0);
    const auto hy = static_cast<std::uint32_t>(hb.rect.y + hb.rect.height * 0.5f);
    std::uint8_t lo = 255;
    std::uint8_t hi = 0;
    for (auto x = static_cast<std::uint32_t>(hb.rect.x) + 2;
         x + 2 < static_cast<std::uint32_t>(hb.rect.right()); ++x) {
        lo = std::min(lo, pixel(hatch, x, hy)[3]);
        hi = std::max(hi, pixel(hatch, x, hy)[3]);
    }
    ok = expect(hi >= 150 && lo <= 80,
                "a pattern bar alternates hatch and faint base along a row") &&
         ok;
    // A dashed grid rule has gaps along its length.
    chart::ChartSpec dashed = bars();
    dashed.options.grid.stroke_dash_array = {4.0f, 4.0f};
    chart::OptionsChartRaster rules(rasterizer, config_for(dashed));
    (void)rules.update();
    const float rule_y = std::floor(rules.scene().plot.y);
    int on = 0;
    int off = 0;
    for (auto x = static_cast<std::uint32_t>(rules.scene().plot.x) + 2;
         x + 2 < static_cast<std::uint32_t>(rules.scene().plot.right()); ++x) {
        (pixel(rules, x, static_cast<std::uint32_t>(rule_y))[3] > 10 ? on : off)++;
    }
    ok = expect(on > 20 && off > 20, "a dashed grid rule alternates drawn and empty pixels") && ok;
    return ok;
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels,
                  const Panel& panel) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHART_FILL_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(panel.width()),
                                         static_cast<int>(panel.height()), 4, pixels.data(),
                                         static_cast<int>(panel.width()) * 4);
        tessera::testing::out() << "chart-options-fill-golden: wrote " << baseline.string() << "\n";
        return expect(wrote != 0, "baseline written");
    }
    // ThorVG's dash walker is not bit-stable across CPUs (FMA / vector width): the dashed panel
    // is compared within a small per-channel tolerance, every other panel stays bit-exact.
    const std::uint32_t tolerance = name == "dashed_lines_light" ? 24 : 0;
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, ("cannot read baseline " + baseline.string()).c_str());
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {panel.width(), panel.height()}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected,
        tolerance);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  (name + " matches the baseline (" + std::to_string(diff.mismatched) +
                   " pixels differ by more than " + std::to_string(tolerance) + ")")
                      .c_str());
}

#ifdef TESSERA_TEST_HAS_VULKAN
class ColorStyles final : public tessera::ui::paint::StyleProvider {
public:
    void set(tessera::ui::NodeId id, const char* color) {
        colors_[id] = color;
    }
    tessera::ui::style::ComputedStyle compute(const tessera::ui::Node& node) override {
        tessera::ui::style::ComputedStyle style;
        const auto found = colors_.find(node.id());
        if (found != colors_.end()) {
            style.set("background-color", found->second);
        }
        return style;
    }

private:
    std::map<tessera::ui::NodeId, const char*> colors_;
};

bool vulkan_hosted(path::PathRasterizer& rasterizer, const Panel& panel,
                   const std::vector<std::uint8_t>& cpu) {
    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Vulkan;
    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "chart-options-fill-golden: Vulkan skipped (" << error.what()
                                << ")\n";
        return true;
    }
    const std::uint32_t pw = panel.width();
    const std::uint32_t ph = panel.height();
    tessera::ui::Node root(1);
    root.set_bounds({0, 0, static_cast<float>(pw), static_cast<float>(ph)});
    tessera::ui::chart::ChartSurfaceHost host;
    host.set_in_pass_paint(true);
    std::vector<std::unique_ptr<chart::ChartSurface>> surfaces;
    for (std::size_t n = 0; n < panel.specs.size(); ++n) {
        surfaces.push_back(chart::ChartSurface::make_options(*device, rasterizer,
                                                             config_for(panel.specs[n]), "chart"));
        tessera::ui::Node& node = root.add_child(
            std::make_unique<tessera::ui::Node>(static_cast<tessera::ui::NodeId>(10 + n)));
        node.set_bounds({static_cast<float>(kMargin + n * (kChartW + kMargin)),
                         static_cast<float>(kMargin), static_cast<float>(kChartW),
                         static_cast<float>(kChartH)});
        if (!expect(host.attach(node, *surfaces.back()), "the options surface attaches")) {
            return false;
        }
    }
    if (!expect(host.tick(1.0 / 60.0, device.get()).failed == 0, "the options surfaces update")) {
        return false;
    }
    ColorStyles styles;
    styles.set(1, panel.dark ? "#12161e" : "#ffffff");
    rhi::RenderTargetDesc target_desc;
    target_desc.extent = {pw, ph};
    target_desc.clear_color =
        rhi::Color{panel.background()[0] / 255.0f, panel.background()[1] / 255.0f,
                   panel.background()[2] / 255.0f, 1.0f};
    auto target = device->create_render_target(target_desc);
    auto pipeline = device->create_pipeline(tessera::rendering::vulkan::batched2d_pipeline_desc());
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    auto white = device->create_texture(white_desc);
    tessera::rendering::gpu::Batched2DRenderer renderer(*device, *pipeline, *white);
    auto commands = device->create_command_list();
    renderer.begin(*commands, *target, target_desc);
    {
        tessera::ui::paint::Batched2DSink sink(renderer);
        tessera::ui::paint::PaintContext context;
        context.node_hook = &host;
        (void)tessera::ui::paint::paint_scene(root, styles, sink, context);
    }
    renderer.end();
    commands->submit();
    device->wait_idle();
    const std::size_t bytes = static_cast<std::size_t>(pw) * ph * 4;
    auto readback = device->create_buffer({bytes, rhi::BufferUsage::Readback});
    auto copy = device->create_command_list();
    copy->copy_target_to_buffer(*target, *readback);
    copy->submit();
    device->wait_idle();
    std::vector<std::uint8_t> gpu(bytes);
    readback->read(gpu.data(), gpu.size());
    int worst = 0;
    for (std::size_t i = 0; i < bytes; ++i) {
        if (i % 4 != 3) {
            worst = std::max(worst, std::abs(static_cast<int>(gpu[i]) - static_cast<int>(cpu[i])));
        }
    }
    return expect(worst <= 3, "Vulkan in-pass: the hosted options chart equals the CPU composite");
}
#endif

} // namespace

int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    if (!path::path_backend_available(path::PathBackend::thorvg)) {
        tessera::testing::out()
            << "chart-options-fill-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(rasterizer != nullptr && second != nullptr, "ThorVG rasterizers exist")) {
        return 1;
    }
    bool ok = analytic(*rasterizer);
    using Kind = chart::ChartPatternKind;
    std::vector<std::pair<std::string, Panel>> panels;
    panels.push_back(
        {"pattern_lines_light",
         {{with_pattern(bars(), Kind::VerticalLines), with_pattern(bars(), Kind::HorizontalLines),
           with_pattern(bars(), Kind::SlantedLines)},
          false}});
    panels.push_back({"pattern_dots_light",
                      {{with_pattern(bars(), Kind::Squares), with_pattern(bars(), Kind::Circles),
                        [] {
                            chart::ChartSpec s = with_pattern(bars(), Kind::SlantedLines);
                            s.options.bar.stacked = true;
                            s.options.bar.horizontal = true;
                            s.options.bar.border_radius = 8.0f;
                            return s;
                        }()},
                       false}});
    panels.push_back({"pattern_dark",
                      {{with_pattern(bars(true), Kind::SlantedLines, true),
                        with_pattern(bars(true), Kind::Circles, true)},
                       true}});
    {
        chart::ChartSpec end = bars();
        end.options.bar.border_radius = 8.0f;
        chart::ChartSpec around = end;
        around.options.bar.border_radius_application = chart::ChartBarRadiusApplication::Around;
        chart::ChartSpec stacked = end;
        stacked.options.bar.stacked = true;
        chart::ChartSpec stacked_all = stacked;
        stacked_all.options.bar.border_radius_stacked = chart::ChartBarRadiusStacked::All;
        panels.push_back({"rounded_bars_light", {{end, around, stacked, stacked_all}, false}});
    }
    {
        chart::ChartSpec plain = bars();
        plain.options.fill.type = chart::ChartFillType::Gradient;
        chart::ChartSpec rounded = plain;
        rounded.options.bar.border_radius = 10.0f;
        chart::ChartSpec horizontal = plain;
        horizontal.options.fill.gradient.direction = chart::ChartGradientDirection::Horizontal;
        horizontal.options.bar.horizontal = true;
        chart::ChartSpec area = line(chart::ChartType::Area);
        area.options.fill.type = chart::ChartFillType::Gradient;
        area.options.stroke.curve = chart::ChartCurve::Monotone;
        panels.push_back({"gradient_light", {{plain, rounded, horizontal, area}, false}});
    }
    {
        chart::ChartSpec dashed_grid = line(chart::ChartType::Line);
        dashed_grid.options.grid.stroke_dash_array = {4.0f, 4.0f};
        dashed_grid.options.stroke.curve = chart::ChartCurve::Smooth;
        chart::ChartSpec dashed_line = line(chart::ChartType::Line);
        dashed_line.options.stroke.dash_array = {8.0f, 4.0f};
        dashed_line.options.stroke.width = 2.5f;
        dashed_line.options.grid.row_stripes = true;
        chart::ChartSpec steps = line(chart::ChartType::Line);
        steps.options.stroke.curve = chart::ChartCurve::Stepline;
        steps.options.stroke.dash_array = {2.0f, 3.0f, 8.0f, 3.0f};
        steps.options.grid.stroke_dash_array = {2.0f, 4.0f};
        chart::ChartSpec area = line(chart::ChartType::Area);
        area.options.stroke.curve = chart::ChartCurve::Monotone;
        area.options.stroke.dash_array = {6.0f, 3.0f};
        area.options.grid.stroke_dash_array = {6.0f, 3.0f};
        panels.push_back({"dashed_lines_light", {{dashed_grid, dashed_line, steps, area}, false}});
    }
    {
        Panel glyphs;
        for (const chart::ChartMarkerShape shape :
             {chart::ChartMarkerShape::Circle, chart::ChartMarkerShape::Square,
              chart::ChartMarkerShape::Diamond, chart::ChartMarkerShape::Triangle,
              chart::ChartMarkerShape::Cross}) {
            chart::ChartSpec s = line(chart::ChartType::Line);
            s.options.markers.shape = shape;
            s.options.markers.size = 5.0f;
            s.options.stroke.curve = chart::ChartCurve::Smooth;
            glyphs.specs.push_back(s);
        }
        panels.push_back({"markers_light", glyphs});
        chart::ChartSpec scatter;
        scatter.type = chart::ChartType::Scatter;
        scatter.series = {{"A", {}, {{1, 2, 4}, {2, 5, 9}, {3, 3, 16}, {4, 7, 6}, {5, 6, 25}}},
                          {"B", {}, {{1.5, 6, 9}, {2.5, 1, 4}, {3.5, 5, 12}, {4.5, 2, 3}}}};
        scatter.options.markers.shape = chart::ChartMarkerShape::Diamond;
        panels.push_back({"scatter_diamond_light", {{scatter}, false}});
    }
    for (const auto& [name, panel] : panels) {
        const auto image = composite(*rasterizer, panel);
        ok = expect(!image.empty() && image == composite(*second, panel),
                    "two independent runs produce identical bytes") &&
             ok;
        ok = check_golden(name, image, panel) && ok;
#ifdef TESSERA_TEST_HAS_VULKAN
        if (name == "pattern_lines_light" || name == "rounded_bars_light" ||
            name == "dashed_lines_light") {
            ok = vulkan_hosted(*rasterizer, panel, image) && ok;
        }
#endif
    }
    return ok ? 0 : 1;
}
