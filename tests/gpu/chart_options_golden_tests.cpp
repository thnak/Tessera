// SPDX-License-Identifier: MIT
//
// Options-object chart pixels (docs/design/chart-options-api.md): bars (grouped with a negative,
// stacked, 100%, horizontal) and scatter / bubble through the ThorVG CPU rasterizer:
//
//  - analytic: a bar's interior and a scatter dot's centre are exactly the series colour, the
//    margin outside the plot is exactly the background;
//  - determinism: two independent runs produce identical bytes;
//  - golden: bar and scatter in the light and dark theme modes, and the bar variants, against
//    tests/golden/baseline/chart_options/*.png, bit-exact. Regenerate with `--update-goldens`;
//  - with Vulkan (lavapipe in CI): the same specs as hosted ChartSurfaces painted in-pass through
//    paint_scene and Batched2DSink equal the CPU composite within a small tolerance.
//
// With ThorVG compiled out the test prints "chart-options-golden: skipped" and CTest skips it.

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
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <stb_image.h>
#include <stb_image_write.h>

#ifndef TESSERA_CHART_OPTIONS_GOLDEN_DIR
#error "TESSERA_CHART_OPTIONS_GOLDEN_DIR must point at tests/golden/baseline/chart_options"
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
    // Animation contact sheet: cell n is drawn after this many milliseconds of animation (cell 0
    // right after the first draw). Empty means every cell is the static, end-state chart.
    std::vector<double> instants_ms;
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

chart::ChartSpec bar_spec(bool dark) {
    chart::ChartSpec s;
    s.type = chart::ChartType::Bar;
    s.options.xaxis.categories = {"Q1", "Q2", "Q3", "Q4"};
    s.series = {{"Revenue", {40, -15, 55, 30}, {}}, {"Cost", {25, 20, 35, -10}, {}}};
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    return s;
}

chart::ChartSpec scatter_spec(bool dark, bool bubble) {
    chart::ChartSpec s;
    s.type = bubble ? chart::ChartType::Bubble : chart::ChartType::Scatter;
    s.series = {{"Group A", {}, {{1, 2, 4}, {2, 5, 9}, {3, 3, 16}, {4, 7, 6}, {5, 6, 25}}},
                {"Group B", {}, {{1.5, 6, 9}, {2.5, 1, 4}, {3.5, 5, 12}, {4.5, 2, 3}}}};
    s.options.theme.mode = dark ? chart::ChartThemeMode::Dark : chart::ChartThemeMode::Light;
    return s;
}

chart::ChartSpec variant(const chart::ChartSpec& base, bool stacked, bool full, bool horizontal) {
    chart::ChartSpec s = base;
    s.options.bar.stacked = stacked;
    s.options.bar.stack_type = full ? chart::ChartStackType::Full : chart::ChartStackType::Normal;
    s.options.bar.horizontal = horizontal;
    return s;
}

// The ApexCharts-default animation (800 ms, 150 ms stagger, ease-in-out), switched on.
chart::ChartSpec animated(chart::ChartSpec spec) {
    spec.options.animations = chart::ChartAnimationOptions{};
    return spec;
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
        if (n < panel.instants_ms.size() && panel.instants_ms[n] > 0.0) {
            if (!expect(raster.advance(panel.instants_ms[n]), "the animation advances")) {
                return {};
            }
            update = raster.update();
            if (!expect(update.changed && !update.failed, "the animated frame draws")) {
                return {};
            }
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

bool analytic(path::PathRasterizer& rasterizer) {
    bool ok = true;
    for (const bool dark : {false, true}) {
        chart::OptionsChartRaster bars(rasterizer, config_for(bar_spec(dark)));
        (void)bars.update();
        const auto palette = chart::options_chart_palette(bar_spec(dark).options);
        const chart::ChartBarRect& first = bars.scene().bars[0];
        const auto cx = static_cast<std::uint32_t>(first.rect.x + first.rect.width * 0.5f);
        const auto cy = static_cast<std::uint32_t>(first.rect.y + first.rect.height * 0.5f);
        ok = expect(
                 is_color(bars.pixels().data() + (static_cast<std::size_t>(cy) * kChartW + cx) * 4U,
                          palette.series[0]),
                 "a bar's interior is exactly the series colour") &&
             ok;
        ok = expect(bars.pixels()[3] == 0 && bars.pixels()[(kChartW * kChartH - 1) * 4U + 3] == 0,
                    "the margin outside the plot is the transparent background") &&
             ok;
        chart::OptionsChartRaster dots(rasterizer, config_for(scatter_spec(dark, false)));
        (void)dots.update();
        const chart::ChartScatterMark& mark = dots.scene().marks[0];
        const auto mx = static_cast<std::uint32_t>(std::lround(mark.center.x));
        const auto my = static_cast<std::uint32_t>(std::lround(mark.center.y));
        ok = expect(
                 is_color(dots.pixels().data() + (static_cast<std::size_t>(my) * kChartW + mx) * 4U,
                          palette.series[0]),
                 "a scatter dot's centre is exactly the series colour") &&
             ok;
    }
    return ok;
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels,
                  const Panel& panel) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHART_OPTIONS_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(panel.width()),
                                         static_cast<int>(panel.height()), 4, pixels.data(),
                                         static_cast<int>(panel.width()) * 4);
        tessera::testing::out() << "chart-options-golden: wrote " << baseline.string() << "\n";
        return expect(wrote != 0, "baseline written");
    }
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
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  (name + " matches the baseline bit-exactly").c_str());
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
        tessera::testing::out() << "chart-options-golden: Vulkan skipped (" << error.what()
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
        tessera::testing::out() << "chart-options-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(rasterizer != nullptr && second != nullptr, "ThorVG rasterizers exist")) {
        return 1;
    }
    bool ok = analytic(*rasterizer);
    std::vector<std::pair<std::string, Panel>> panels;
    panels.push_back({"bar_light", {{bar_spec(false)}, false, {}}});
    panels.push_back({"bar_dark", {{bar_spec(true)}, true, {}}});
    panels.push_back({"scatter_light", {{scatter_spec(false, false)}, false, {}}});
    panels.push_back({"scatter_dark", {{scatter_spec(true, false)}, true, {}}});
    panels.push_back({"bubble_light", {{scatter_spec(false, true)}, false, {}}});
    {
        const chart::ChartSpec base = bar_spec(false);
        panels.push_back({"bar_variants_light",
                          {{variant(base, true, false, false), variant(base, true, true, false),
                            variant(base, false, false, true)},
                           false,
                           {}}});
    }
    {
        // Contact sheets: the same chart at fixed instants of its initial draw (start, 300 ms,
        // 600 ms, finished). The last cell must equal the static chart of the same spec.
        constexpr double kInstants[] = {0.0, 300.0, 600.0, 5000.0};
        for (const auto& [name, spec] :
             {std::pair<std::string, chart::ChartSpec>{"anim_bar_light", bar_spec(false)},
              std::pair<std::string, chart::ChartSpec>{"anim_scatter_light",
                                                       scatter_spec(false, false)}}) {
            Panel sheet;
            sheet.specs.assign(4, animated(spec));
            sheet.instants_ms.assign(std::begin(kInstants), std::end(kInstants));
            panels.push_back({name, sheet});

            Panel still;
            still.specs.assign(1, spec);
            const auto end_cell = composite(*rasterizer, still);
            Panel sheet_end;
            sheet_end.specs.assign(1, animated(spec));
            sheet_end.instants_ms.assign(1, 5000.0);
            ok = expect(!end_cell.empty() && end_cell == composite(*rasterizer, sheet_end),
                        "the animation's final frame equals the static render, bit for bit") &&
                 ok;
        }
    }
    for (const auto& [name, panel] : panels) {
        const auto image = composite(*rasterizer, panel);
        ok = expect(!image.empty() && image == composite(*second, panel),
                    "two independent runs produce identical bytes") &&
             ok;
        ok = check_golden(name, image, panel) && ok;
#ifdef TESSERA_TEST_HAS_VULKAN
        if (name == "bar_light" || name == "scatter_dark" || name == "bar_variants_light") {
            ok = vulkan_hosted(*rasterizer, panel, image) && ok;
        }
#endif
    }
    return ok ? 0 : 1;
}
