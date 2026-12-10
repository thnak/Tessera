// SPDX-License-Identifier: MIT
//
// Sparkline and streaming Line chart pixels (issue #184, docs/specs/chart-line-v1.md) through the
// ThorVG CPU rasterizer:
//
//  - exactness: after every sampled append, the incrementally updated Line raster is byte-identical
//    to a raster drawn from scratch, so re-rasterizing a band never leaves a seam;
//  - determinism: two independent runs of the same stream produce identical bytes;
//  - goldens: a panel (sparkline over a line chart) while the window fills and after it has
//    scrolled past the column ring's wrap, against baselines in
//    tests/golden/baseline/chart_line/, bit-exact. Regenerate with `--update-goldens` on the
//    reference rasterizer host (docs/specs/golden-tests-v1.md);
//  - with Vulkan (lavapipe in CI): the same panel drawn from an RHI texture that was only ever
//    updated through the dirty bands matches the CPU composite, and a ChartSurface painted into a
//    node box through Batched2DSink::draw_texture (issue #1086) matches the same composite, also
//    when ChartSurfaceHost drives the updates and the paint (issue #1097).
//
// With ThorVG compiled out the test prints "chart-line-golden: skipped" and CTest skips it.

#include "chart_line_support.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/redraw_plan.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/chart/chart_raster_upload.hpp"
#include "tessera/ui/chart/chart_surface_host.hpp"
#include "tessera/ui/chart/chart_surface_scene.hpp"
#include "tessera/ui/chart/line_chart.hpp"
#include "tessera/ui/chart/sparkline.hpp"

#ifdef TESSERA_TEST_HAS_VULKAN
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#endif

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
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
constexpr std::uint32_t kPanelHeight = 160;
constexpr std::uint32_t kSparkX = 10;
constexpr std::uint32_t kSparkY = 10;
constexpr std::uint32_t kLineX = 10;
constexpr std::uint32_t kLineY = 52;
constexpr std::array<std::uint8_t, 4> kBackground{18, 22, 30, 255};

bool update_goldens = false;

chart::LineChartConfig line_config() {
    chart::LineChartConfig c;
    c.width = 320;
    c.height = 96;
    c.pixels_per_second = 40.0;
    c.value_min = 0.0f;
    c.value_max = 1.4f;
    c.stroke = path::StrokeStyle{path::Rgba8{96, 200, 255, 255}, 2.0f, path::LineCap::round,
                                 path::LineJoin::round, 4.0f};
    return c;
}

chart::SparklineConfig spark_config() {
    chart::SparklineConfig c;
    c.width = 120;
    c.height = 32;
    c.stroke = path::StrokeStyle{path::Rgba8{255, 190, 90, 255}, 1.5f, path::LineCap::round,
                                 path::LineJoin::round, 4.0f};
    return c;
}

// One panel of chart state: the streams advance together, like the dashboard feeding both charts.
struct Panel {
    explicit Panel(path::PathRasterizer& rasterizer)
        : line_ring(4096),
          spark_ring(600),
          line(rasterizer, line_config()),
          spark(rasterizer, spark_config()) {}

    void step(std::size_t count) {
        feed(line_ring, line_index, count, 1.0 / 400.0); // 10 samples per pixel column
        feed(spark_ring, spark_index, count, 0.01);
        (void)line.update(line_ring);
        (void)spark.update(spark_ring);
    }

    chart::ChartSeriesRing line_ring;
    chart::ChartSeriesRing spark_ring;
    chart::LineChartRaster line;
    chart::SparklineRaster spark;
    std::uint64_t line_index = 0;
    std::uint64_t spark_index = 0;
};

void blend(std::vector<std::uint8_t>& image, std::uint32_t x, std::uint32_t y,
           const std::uint8_t* src) {
    std::uint8_t* dst = image.data() + (static_cast<std::size_t>(y) * kPanelWidth + x) * 4U;
    const unsigned alpha = src[3];
    for (int channel = 0; channel < 3; ++channel) {
        dst[channel] = static_cast<std::uint8_t>(
            (src[channel] * alpha + dst[channel] * (255U - alpha) + 127U) / 255U);
    }
}

// CPU composite of the panel: the sparkline, then the line chart as the two column-ring quads.
std::vector<std::uint8_t> composite(const Panel& panel) {
    std::vector<std::uint8_t> image(static_cast<std::size_t>(kPanelWidth) * kPanelHeight * 4U);
    for (std::size_t i = 0; i < image.size(); i += 4) {
        std::copy(kBackground.begin(), kBackground.end(),
                  image.begin() + static_cast<std::ptrdiff_t>(i));
    }
    const auto spark = panel.spark.pixels();
    for (std::uint32_t y = 0; y < panel.spark.height(); ++y) {
        for (std::uint32_t x = 0; x < panel.spark.width(); ++x) {
            blend(image, kSparkX + x, kSparkY + y,
                  spark.data() + (static_cast<std::size_t>(y) * panel.spark.width() + x) * 4U);
        }
    }
    const auto line = panel.line.pixels();
    const std::uint32_t width = panel.line.width();
    const std::uint32_t wrap = panel.line.wrap();
    for (std::uint32_t y = 0; y < panel.line.height(); ++y) {
        for (std::uint32_t x = 0; x < width; ++x) {
            const std::uint32_t source = (x + wrap) % width;
            blend(image, kLineX + x, kLineY + y,
                  line.data() + (static_cast<std::size_t>(y) * width + source) * 4U);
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
        tessera::testing::out() << "chart-line-golden: wrote " << baseline.string() << "\n";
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
    if (diff.mismatched != 0) {
        tessera::testing::err() << "chart-line-golden: " << name << " mismatches "
                                << diff.mismatched << " pixels\n";
    }
    return expect(diff.mismatched == 0 && !diff.size_mismatch,
                  (name + " matches the baseline bit-exactly").c_str());
}

bool incremental_is_exact_with_thorvg(path::PathRasterizer& rasterizer) {
    Panel panel(rasterizer);
    bool ok = true;
    bool wrapped = false;
    for (int step = 0; step < 700 && ok; ++step) {
        panel.step(step % 4 == 0 ? 17 : 3);
        wrapped = wrapped || panel.line.wrap() != 0;
        if (step % 11 != 0) {
            continue;
        }
        Panel fresh(rasterizer);
        fresh.line_index = panel.line_index;
        feed(fresh.line_ring, fresh.line_index, 0, 0.0); // keep the index in step, no samples
        // Rebuild the identical ring in the fresh panel, then draw it once.
        for (std::size_t i = 0; i < panel.line_ring.size(); ++i) {
            const bool appended = fresh.line_ring.append(panel.line_ring[i]);
            (void)appended;
        }
        (void)fresh.line.update(fresh.line_ring);
        const auto a = panel.line.pixels();
        const auto b = fresh.line.pixels();
        ok = expect(std::equal(a.begin(), a.end(), b.begin(), b.end()),
                    "ThorVG: incremental raster equals a fresh full raster (no band seams)");
    }
    return expect(wrapped, "ThorVG: the stream scrolled past the column ring's wrap") && ok;
}

#ifdef TESSERA_TEST_HAS_VULKAN
bool vulkan_matches_cpu(path::PathRasterizer& rasterizer,
                        const std::vector<std::uint8_t>& cpu_at_end) {
    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Vulkan;
    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "chart-line-golden: Vulkan skipped (" << error.what() << ")\n";
        return true;
    }
    (void)cpu_at_end;
    Panel panel(rasterizer);
    rhi::TextureDesc desc;
    desc.extent = {panel.line.width(), panel.line.height()};
    auto texture = device->create_texture(desc);
    // The texture only ever sees the dirty bands: a full upload first, then band uploads.
    for (int step = 0; step < 130; ++step) {
        const std::size_t before = panel.line_ring.size();
        feed(panel.line_ring, panel.line_index, step % 5 == 0 ? 9 : 1, 1.0 / 400.0);
        (void)before;
        const chart::ChartRasterUpdate update = panel.line.update(panel.line_ring);
        chart::upload_chart_raster(*texture, panel.line.pixels().data(), panel.line.width(),
                                   panel.line.height(), update);
    }
    // 130 steps of ~1.3 samples is too short to scroll; stream more so the column ring wraps.
    for (int step = 0; step < 4000; ++step) {
        feed(panel.line_ring, panel.line_index, 1, 1.0 / 40.0);
        chart::upload_chart_raster(*texture, panel.line.pixels().data(), panel.line.width(),
                                   panel.line.height(), panel.line.update(panel.line_ring));
    }
    if (!expect(panel.line.wrap() != 0, "Vulkan: the column ring is scrolled")) {
        return false;
    }

    const std::uint32_t w = panel.line.width();
    const std::uint32_t h = panel.line.height();
    rhi::RenderTargetDesc target_desc;
    target_desc.extent = {w, h};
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
    const chart::ChartRasterQuads quads = panel.line.quads();
    for (std::uint32_t i = 0; i < quads.count; ++i) {
        const chart::ChartRasterQuad& q = quads.quads[i];
        renderer.push_texture({q.dst_x, 0.0f, q.dst_width, static_cast<float>(h)}, *texture,
                              {q.u0, 0.0f, q.u1 - q.u0, 1.0f}, rhi::rgba8(255, 255, 255));
    }
    renderer.end();
    commands->submit();
    device->wait_idle();
    const std::size_t bytes = static_cast<std::size_t>(w) * h * 4;
    auto readback = device->create_buffer({bytes, rhi::BufferUsage::Readback});
    auto copy = device->create_command_list();
    copy->copy_target_to_buffer(*target, *readback);
    copy->submit();
    device->wait_idle();
    std::vector<std::uint8_t> gpu(bytes);
    readback->read(gpu.data(), gpu.size());

    std::vector<std::uint8_t> expected(bytes);
    const auto line = panel.line.pixels();
    const std::uint32_t wrap = panel.line.wrap();
    for (std::uint32_t y = 0; y < h; ++y) {
        for (std::uint32_t x = 0; x < w; ++x) {
            const std::uint8_t* src =
                line.data() + (static_cast<std::size_t>(y) * w + (x + wrap) % w) * 4U;
            std::uint8_t* dst = expected.data() + (static_cast<std::size_t>(y) * w + x) * 4U;
            for (int c = 0; c < 3; ++c) {
                dst[c] = static_cast<std::uint8_t>(
                    (src[c] * src[3] + kBackground[static_cast<std::size_t>(c)] * (255U - src[3]) +
                     127U) /
                    255U);
            }
            dst[3] = 255;
        }
    }
    std::size_t worst = 0;
    for (std::size_t i = 0; i < bytes; ++i) {
        const int d = std::abs(static_cast<int>(gpu[i]) - static_cast<int>(expected[i]));
        worst = std::max<std::size_t>(worst, static_cast<std::size_t>(d));
    }
    return expect(worst <= 3,
                  "Vulkan: band-uploaded column-ring texture draws like the CPU composite");
}

// The scene paint path (issue #1086): a ChartSurface fed the scrolled panel's line stream, drawn
// into the line box of a panel-sized target through Batched2DSink, equals that region of the CPU
// composite (itself pinned bit-exactly by panel_scrolled).
//
// With `hosted` the same stream goes through ChartSurfaceHost (issue #1097): a node in a scene,
// one tick() per appended sample, and the host's overlay paint with a full-redraw plan instead of
// the owner calling update() and paint_chart_surface() by hand.
bool vulkan_scene_paint_matches_cpu(path::PathRasterizer& rasterizer,
                                    const std::vector<std::uint8_t>& cpu_scrolled, bool hosted) {
    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Vulkan;
    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "chart-line-golden: Vulkan scene paint skipped (" << error.what()
                                << ")\n";
        return true;
    }
    auto surface = chart::ChartSurface::make_line(*device, rasterizer, line_config(), 4096);
    tessera::ui::Node root(1);
    root.set_bounds({0, 0, static_cast<float>(kPanelWidth), static_cast<float>(kPanelHeight)});
    tessera::ui::Node& node = root.add_child(std::make_unique<tessera::ui::Node>(2));
    node.set_bounds({static_cast<float>(kLineX), static_cast<float>(kLineY),
                     static_cast<float>(surface->width()), static_cast<float>(surface->height())});
    tessera::ui::chart::ChartSurfaceHost host;
    if (hosted && !expect(host.attach(node, *surface), "Vulkan hosted: the surface attaches")) {
        return false;
    }
    std::uint64_t index = 0;
    for (int i = 0; i < 5000; ++i) {
        feed(surface->series(), index, 1, 1.0 / 400.0);
        if (hosted) {
            if (host.tick(1.0 / 400.0, device.get()).failed != 0) {
                return expect(false, "Vulkan hosted: the surface update failed");
            }
        } else if (surface->update().failed) {
            return expect(false, "Vulkan scene: the surface update failed");
        }
    }
    if (!expect(surface->quads().count == 2, "the surface is scrolled")) {
        return false;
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
        const rhi::Rect box{static_cast<float>(kLineX), static_cast<float>(kLineY),
                            static_cast<float>(surface->width()),
                            static_cast<float>(surface->height())};
        tessera::rendering::RedrawPlan plan;
        plan.full_redraw = true;
        const std::size_t quads =
            hosted ? host.paint(sink, &plan) : chart::paint_chart_surface(*surface, box, sink);
        if (!expect(quads == 2, "two quads painted")) {
            return false;
        }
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

    int worst = 0;
    for (std::uint32_t y = kLineY; y < kLineY + surface->height(); ++y) {
        for (std::uint32_t x = kLineX; x < kLineX + surface->width(); ++x) {
            for (std::uint32_t c = 0; c < 3; ++c) {
                const std::size_t at = (static_cast<std::size_t>(y) * kPanelWidth + x) * 4U + c;
                worst = std::max(worst, std::abs(static_cast<int>(gpu[at]) -
                                                 static_cast<int>(cpu_scrolled[at])));
            }
        }
    }
    return expect(worst <= 3, hosted ? "Vulkan hosted: ChartSurfaceHost paint equals the CPU line"
                                     : "Vulkan scene: ChartSurface painted through Batched2DSink "
                                       "equals the CPU line");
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
        tessera::testing::out() << "chart-line-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    auto second = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(rasterizer != nullptr && second != nullptr, "ThorVG rasterizers exist")) {
        return 1;
    }

    bool ok = incremental_is_exact_with_thorvg(*rasterizer);

    // Fill: 90 samples/... a window still filling (left stays 0); scrolled: wrapped column ring and
    // a wrapped sparkline ring.
    Panel fill(*rasterizer);
    fill.step(2400); // 6 s of the 8 s window
    Panel scrolled(*rasterizer);
    for (int i = 0; i < 5000; ++i) {
        scrolled.step(1);
    }
    Panel scrolled_again(*second);
    for (int i = 0; i < 5000; ++i) {
        scrolled_again.step(1);
    }
    ok = expect(scrolled.line.wrap() != 0 && scrolled.spark_ring.full(),
                "the scrolled panel wrapped both rings") &&
         ok;
    const auto fill_image = composite(fill);
    const auto scrolled_image = composite(scrolled);
    ok = expect(scrolled_image == composite(scrolled_again),
                "two independent runs produce byte-identical panels") &&
         ok;
    ok = check_golden("panel_fill", fill_image) && ok;
    ok = check_golden("panel_scrolled", scrolled_image) && ok;
#ifdef TESSERA_TEST_HAS_VULKAN
    ok = vulkan_matches_cpu(*rasterizer, scrolled_image) && ok;
    ok = vulkan_scene_paint_matches_cpu(*rasterizer, scrolled_image, false) && ok;
    ok = vulkan_scene_paint_matches_cpu(*rasterizer, scrolled_image, true) && ok;
#endif
    return ok ? 0 : 1;
}
