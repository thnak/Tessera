// SPDX-License-Identifier: MIT
//
// AreaChart pixels (issue #1110) and in-pass chart paint ordering (issue #1112), through the ThorVG
// CPU rasterizer:
//
//  - exactness: after every sampled append, the incrementally updated area raster (fill under the
//    stroke) is byte-identical to a raster drawn from scratch;
//  - golden: the CPU composite of a scrolled area chart against tests/golden/baseline/chart_line/
//    area_scrolled.png, bit-exact. Regenerate with `--update-goldens` on the reference host;
//  - with Vulkan (lavapipe in CI): a ChartSurface made with make_area, hosted in-pass through
//    paint_scene and Batched2DSink, equals the CPU composite where nothing covers it, and a later
//    sibling that covers part of the chart box paints OVER the chart (the overlay route could not).
//
// With ThorVG compiled out the test prints "chart-area-golden: skipped" and CTest skips it.

#include "chart_line_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/chart/line_chart.hpp"

#ifdef TESSERA_TEST_HAS_VULKAN
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#endif

#include <algorithm>
#include <array>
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

#ifndef TESSERA_CHART_GOLDEN_DIR
#error "TESSERA_CHART_GOLDEN_DIR must point at tests/golden/baseline/chart_line"
#endif

namespace {

using namespace tessera::test::chart_line;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kPanelWidth = 340;
constexpr std::uint32_t kPanelHeight = 116;
constexpr std::uint32_t kChartX = 10;
constexpr std::uint32_t kChartY = 10;
constexpr std::array<std::uint8_t, 4> kBackground{18, 22, 30, 255};

bool update_goldens = false;

chart::LineChartConfig area_config() {
    chart::LineChartConfig c;
    c.width = 320;
    c.height = 96;
    c.pixels_per_second = 40.0;
    c.value_min = 0.0f;
    c.value_max = 1.4f;
    c.stroke = path::StrokeStyle{path::Rgba8{96, 200, 255, 255}, 2.0f, path::LineCap::round,
                                 path::LineJoin::round, 4.0f};
    c.fill = path::Rgba8{96, 200, 255, 72};
    return c;
}

void blend(std::vector<std::uint8_t>& image, std::uint32_t x, std::uint32_t y,
           const std::uint8_t* src) {
    std::uint8_t* dst = image.data() + (static_cast<std::size_t>(y) * kPanelWidth + x) * 4U;
    const unsigned alpha = src[3];
    for (int channel = 0; channel < 3; ++channel) {
        dst[channel] = static_cast<std::uint8_t>(
            (src[channel] * alpha + dst[channel] * (255U - alpha) + 127U) / 255U);
    }
}

std::vector<std::uint8_t> composite(const chart::LineChartRaster& raster) {
    std::vector<std::uint8_t> image(static_cast<std::size_t>(kPanelWidth) * kPanelHeight * 4U);
    for (std::size_t i = 0; i < image.size(); i += 4) {
        std::copy(kBackground.begin(), kBackground.end(),
                  image.begin() + static_cast<std::ptrdiff_t>(i));
    }
    const auto pixels = raster.pixels();
    const std::uint32_t width = raster.width();
    for (std::uint32_t y = 0; y < raster.height(); ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::uint32_t source = (x + raster.wrap()) % width;
            blend(image, kChartX + x, kChartY + y,
                  pixels.data() + (static_cast<std::size_t>(y) * width + source) * 4U);
        }
    }
    return image;
}

bool check_golden(const std::string& name, const std::vector<std::uint8_t>& pixels) {
    const std::filesystem::path baseline =
        std::filesystem::path(TESSERA_CHART_GOLDEN_DIR) / (name + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote = stbi_write_png(baseline.string().c_str(), static_cast<int>(kPanelWidth),
                                         static_cast<int>(kPanelHeight), 4, pixels.data(),
                                         static_cast<int>(kPanelWidth) * 4);
        tessera::testing::out() << "chart-area-golden: wrote " << baseline.string() << "\n";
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
        {kPanelWidth, kPanelHeight}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 0);
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  (name + " matches the baseline bit-exactly").c_str());
}

// Two series on one raster (issue #1117): the area series first, a plain line over it.
chart::LineChartConfig multi_config() {
    chart::LineChartConfig c = area_config();
    chart::LineSeriesStyle second;
    second.stroke = path::StrokeStyle{path::Rgba8{250, 160, 90, 255}, 2.0f, path::LineCap::round,
                                      path::LineJoin::round, 4.0f};
    c.extra_series.push_back(second);
    return c;
}

// Series 1 is the same signal shifted by a quarter of the signal period, so the lines cross.
void feed_pair(std::array<chart::ChartSeriesRing, 2>& rings, std::uint64_t& index,
               std::size_t count) {
    for (std::size_t i = 0; i < count; ++i, ++index) {
        const double at =
            rings[0].empty() ? 1.0 / 400.0 : rings[0].newest().timestamp + 1.0 / 400.0;
        (void)rings[0].append({at, signal(index)});
        (void)rings[1].append({at, signal(index + 1000)});
    }
}

bool multi_incremental_is_exact(path::PathRasterizer& rasterizer) {
    std::array<chart::ChartSeriesRing, 2> rings{chart::ChartSeriesRing(4096),
                                                chart::ChartSeriesRing(4096)};
    chart::LineChartRaster live(rasterizer, multi_config());
    std::uint64_t index = 0;
    bool ok = true;
    for (int step = 0; step < 900 && ok; ++step) {
        feed_pair(rings, index, step % 4 == 0 ? 17 : 3);
        (void)live.update(rings);
        if (step % 17 != 0) {
            continue;
        }
        chart::LineChartRaster fresh(rasterizer, multi_config());
        (void)fresh.update(rings);
        const auto a = live.pixels();
        const auto b = fresh.pixels();
        ok = expect(std::equal(a.begin(), a.end(), b.begin(), b.end()),
                    "ThorVG: incremental two-series raster equals a fresh one (no band seams)");
    }
    return ok;
}

std::vector<std::uint8_t> multi_scrolled_image(path::PathRasterizer& rasterizer) {
    std::array<chart::ChartSeriesRing, 2> rings{chart::ChartSeriesRing(4096),
                                                chart::ChartSeriesRing(4096)};
    chart::LineChartRaster raster(rasterizer, multi_config());
    std::uint64_t index = 0;
    for (int i = 0; i < 5000; ++i) {
        feed_pair(rings, index, 1);
        (void)raster.update(rings);
    }
    return composite(raster);
}

// Drives a raster to the scrolled state: 5000 samples, one per call, 10 samples per pixel column.
void stream(chart::LineChartRaster& raster, chart::ChartSeriesRing& ring, std::uint64_t& index,
            int steps) {
    for (int i = 0; i < steps; ++i) {
        feed(ring, index, 1, 1.0 / 400.0);
        (void)raster.update(ring);
    }
}

bool incremental_is_exact(path::PathRasterizer& rasterizer) {
    chart::ChartSeriesRing ring(4096);
    chart::LineChartRaster live(rasterizer, area_config());
    std::uint64_t index = 0;
    bool ok = true;
    for (int step = 0; step < 900 && ok; ++step) {
        feed(ring, index, step % 4 == 0 ? 17 : 3, 1.0 / 400.0);
        (void)live.update(ring);
        if (step % 17 != 0) {
            continue;
        }
        chart::LineChartRaster fresh(rasterizer, area_config());
        (void)fresh.update(ring);
        const auto a = live.pixels();
        const auto b = fresh.pixels();
        ok = expect(std::equal(a.begin(), a.end(), b.begin(), b.end()),
                    "ThorVG: incremental area raster equals a fresh one (no band seams)");
    }
    return ok;
}

#ifdef TESSERA_TEST_HAS_VULKAN
// Node id -> background colour; every other property is absent, so a node paints only that.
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

bool vulkan_in_pass_ordering(path::PathRasterizer& rasterizer,
                             const std::vector<std::uint8_t>& cpu_scrolled) {
    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Vulkan;
    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "chart-area-golden: Vulkan skipped (" << error.what() << ")\n";
        return true;
    }
    auto surface = chart::ChartSurface::make_area(*device, rasterizer, area_config(), 4096, "Area");
    tessera::ui::Node root(1);
    root.set_bounds({0, 0, static_cast<float>(kPanelWidth), static_cast<float>(kPanelHeight)});
    tessera::ui::Node& chart_node = root.add_child(std::make_unique<tessera::ui::Node>(2));
    chart_node.set_bounds({static_cast<float>(kChartX), static_cast<float>(kChartY),
                           static_cast<float>(surface->width()),
                           static_cast<float>(surface->height())});
    // A later sibling over the chart's right quarter: it must end up on top of the chart.
    constexpr std::uint32_t kCoverX = 250;
    tessera::ui::Node& cover = root.add_child(std::make_unique<tessera::ui::Node>(3));
    cover.set_bounds({static_cast<float>(kCoverX), 0.0f, static_cast<float>(kPanelWidth - kCoverX),
                      static_cast<float>(kPanelHeight)});
    ColorStyles styles;
    styles.set(1, "#12161e");
    styles.set(3, "#c82828");

    tessera::ui::chart::ChartSurfaceHost host;
    host.set_in_pass_paint(true);
    if (!expect(host.attach(chart_node, *surface), "the area surface attaches")) {
        return false;
    }
    std::uint64_t index = 0;
    for (int i = 0; i < 5000; ++i) {
        feed(surface->series(), index, 1, 1.0 / 400.0);
        if (host.tick(1.0 / 400.0, device.get()).failed != 0) {
            return expect(false, "the area surface update failed");
        }
    }
    rhi::RenderTargetDesc target_desc;
    target_desc.extent = {kPanelWidth, kPanelHeight};
    target_desc.clear_color = rhi::Color{18.0f / 255.0f, 22.0f / 255.0f, 30.0f / 255.0f, 1.0f};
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
    const std::size_t bytes = static_cast<std::size_t>(kPanelWidth) * kPanelHeight * 4;
    auto readback = device->create_buffer({bytes, rhi::BufferUsage::Readback});
    auto copy = device->create_command_list();
    copy->copy_target_to_buffer(*target, *readback);
    copy->submit();
    device->wait_idle();
    std::vector<std::uint8_t> gpu(bytes);
    readback->read(gpu.data(), gpu.size());

    int worst_chart = 0;
    int worst_cover = 0;
    for (std::uint32_t y = 0; y < kPanelHeight; ++y) {
        for (std::uint32_t x = 0; x < kPanelWidth; ++x) {
            for (std::uint32_t c = 0; c < 3; ++c) {
                const std::size_t at = (static_cast<std::size_t>(y) * kPanelWidth + x) * 4U + c;
                if (x >= kCoverX) {
                    constexpr std::array<int, 3> cover_color{200, 40, 40};
                    worst_cover =
                        std::max(worst_cover, std::abs(static_cast<int>(gpu[at]) - cover_color[c]));
                } else {
                    worst_chart =
                        std::max(worst_chart, std::abs(static_cast<int>(gpu[at]) -
                                                       static_cast<int>(cpu_scrolled[at])));
                }
            }
        }
    }
    bool ok =
        expect(worst_chart <= 3, "Vulkan in-pass: the uncovered area equals the CPU composite");
    ok = expect(worst_cover <= 1, "Vulkan in-pass: the later sibling paints over the chart") && ok;
    return ok;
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
        tessera::testing::out() << "chart-area-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(rasterizer != nullptr && second != nullptr, "ThorVG rasterizers exist")) {
        return 1;
    }
    bool ok = incremental_is_exact(*rasterizer);

    chart::ChartSeriesRing ring(4096);
    chart::LineChartRaster scrolled(*rasterizer, area_config());
    std::uint64_t index = 0;
    stream(scrolled, ring, index, 5000);
    chart::ChartSeriesRing ring_again(4096);
    chart::LineChartRaster again(*second, area_config());
    std::uint64_t index_again = 0;
    stream(again, ring_again, index_again, 5000);
    ok = expect(scrolled.wrap() != 0, "the area chart scrolled past the wrap") && ok;
    const auto image = composite(scrolled);
    ok = expect(image == composite(again), "two independent runs produce identical bytes") && ok;
    ok = check_golden("area_scrolled", image) && ok;
    ok = multi_incremental_is_exact(*rasterizer) && ok;
    const auto multi = multi_scrolled_image(*rasterizer);
    ok = expect(multi == multi_scrolled_image(*second), "two-series runs are byte-identical") && ok;
    ok = expect(multi != image, "the second series changes the picture") && ok;
    ok = check_golden("multi_scrolled", multi) && ok;
#ifdef TESSERA_TEST_HAS_VULKAN
    ok = vulkan_in_pass_ordering(*rasterizer, image) && ok;
#endif
    return ok ? 0 : 1;
}
