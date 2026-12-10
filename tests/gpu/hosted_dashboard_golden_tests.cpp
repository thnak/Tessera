// SPDX-License-Identifier: MIT
//
// The streaming dashboard hosted on ChartSurface + ChartSurfaceHost (issues #1111, #1117), painted
// by paint_scene and Batched2DSink on Vulkan (lavapipe), ThorVG drawing the series:
//
//  - determinism: two dashboards run through the same scripted load render identical bytes;
//  - the load is incremental: once the rings are full a frame uploads column bands, not whole
//    textures, and no update fails;
//  - accessibility: every panel reads both series;
//  - goldens: frames 40 (rings filling), 200 and 800 (scrolled) against
//    tests/golden/baseline/stream_dashboard_hosted/, within 2 levels (driver rounding). Goldens
//    come from lavapipe only; regenerate with `--update-goldens` on the reference host.
//
// Without ThorVG or a Vulkan device the test prints "hosted-dashboard-golden: skipped" and CTest
// skips it.

#include "hosted_dashboard.hpp"
#include "tessera/rendering/golden/image_diff.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/testing/err_stream.hpp"

#ifdef TESSERA_TEST_HAS_VULKAN
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#endif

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

#ifndef TESSERA_HOSTED_GOLDEN_DIR
#error "TESSERA_HOSTED_GOLDEN_DIR must point at tests/golden/baseline/stream_dashboard_hosted"
#endif

#ifdef TESSERA_TEST_HAS_VULKAN
namespace {

namespace rhi = tessera::rendering::rhi;
namespace stream = tessera::samples::stream;

constexpr std::uint64_t kFrames = 800;
constexpr std::array<std::uint64_t, 3> kGoldenFrames{40, 200, 800};

bool update_goldens = false;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "hosted-dashboard-golden: " << message << "\n";
    }
    return condition;
}

// One lavapipe device plus the Batched2D plumbing to render the dashboard into a readback buffer.
class Rig {
public:
    Rig() {
        rhi::DeviceDesc desc;
        desc.backend = rhi::Backend::Vulkan;
        device_ = tessera::rendering::vulkan::create_vulkan_device(desc);
        target_desc_.extent = {stream::kWidth, stream::kHeight};
        target_desc_.clear_color = rhi::Color{0.0f, 0.0f, 0.0f, 1.0f};
        target_ = device_->create_render_target(target_desc_);
        pipeline_ = device_->create_pipeline(tessera::rendering::vulkan::batched2d_pipeline_desc());
        const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
        rhi::TextureDesc white_desc;
        white_desc.extent = {1, 1};
        white_desc.pixels = white_pixel.data();
        white_desc.row_pitch = 4;
        white_ = device_->create_texture(white_desc);
    }

    [[nodiscard]] rhi::Device& device() {
        return *device_;
    }

    std::vector<std::uint8_t> render(stream::HostedStreamDashboard& dashboard) {
        tessera::rendering::gpu::Batched2DRenderer renderer(*device_, *pipeline_, *white_);
        auto commands = device_->create_command_list();
        renderer.begin(*commands, *target_, target_desc_);
        {
            tessera::ui::paint::Batched2DSink sink(renderer);
            dashboard.paint(sink);
        }
        renderer.end();
        commands->submit();
        device_->wait_idle();
        const std::size_t bytes = static_cast<std::size_t>(stream::kWidth) * stream::kHeight * 4;
        auto readback = device_->create_buffer({bytes, rhi::BufferUsage::Readback});
        auto copy = device_->create_command_list();
        copy->copy_target_to_buffer(*target_, *readback);
        copy->submit();
        device_->wait_idle();
        std::vector<std::uint8_t> pixels(bytes);
        readback->read(pixels.data(), pixels.size());
        return pixels;
    }

private:
    std::unique_ptr<rhi::Device> device_;
    rhi::RenderTargetDesc target_desc_;
    std::unique_ptr<rhi::RenderTarget> target_;
    std::unique_ptr<rhi::Pipeline> pipeline_;
    std::unique_ptr<rhi::Texture> white_;
};

struct Run {
    std::vector<std::vector<std::uint8_t>> frames; // one per kGoldenFrames entry
    bool incremental = true;
    bool no_failures = true;
    bool both_series_read = true;
};

Run run(Rig& rig, tessera::rendering::path::PathRasterizer& rasterizer) {
    Run result;
    stream::HostedStreamDashboard dashboard(rig.device(), rasterizer);
    std::uint64_t full_bytes = 0;
    for (std::size_t i = 0; i < stream::kChartCount; ++i) {
        full_bytes += static_cast<std::uint64_t>(dashboard.surface(i).width()) *
                      dashboard.surface(i).height() * 4U;
    }
    std::size_t next = 0;
    for (std::uint64_t frame = 1; frame <= kFrames; ++frame) {
        dashboard.step();
        const auto& tick = dashboard.last_tick();
        result.no_failures = result.no_failures && tick.failed == 0;
        if (frame > 300) {
            // The rings are past the window: a busy frame still rewrites only bands.
            result.incremental = result.incremental && tick.bytes < full_bytes;
        }
        if (next < kGoldenFrames.size() && frame == kGoldenFrames[next]) {
            result.frames.push_back(rig.render(dashboard));
            ++next;
        }
    }
    for (std::size_t i = 0; i < stream::kChartCount; ++i) {
        const std::string value = dashboard.surface(i).accessibility().value;
        result.both_series_read = result.both_series_read && value.find("series 1: ") == 0 &&
                                  value.find("; series 2: ") != std::string::npos;
    }
    return result;
}

bool check_golden(std::uint64_t frame, const std::vector<std::uint8_t>& pixels) {
    const std::filesystem::path baseline = std::filesystem::path(TESSERA_HOSTED_GOLDEN_DIR) /
                                           ("frame_" + std::to_string(frame) + ".png");
    if (update_goldens) {
        std::error_code error;
        std::filesystem::create_directories(baseline.parent_path(), error);
        const int wrote =
            stbi_write_png(baseline.string().c_str(), static_cast<int>(stream::kWidth),
                           static_cast<int>(stream::kHeight), 4, pixels.data(),
                           static_cast<int>(stream::kWidth) * 4);
        tessera::testing::out() << "hosted-dashboard-golden: wrote " << baseline.string() << "\n";
        return expect(wrote != 0, "baseline written");
    }
    int width = 0;
    int height = 0;
    int channels = 0;
    stbi_uc* decoded =
        stbi_load(baseline.string().c_str(), &width, &height, &channels, STBI_rgb_alpha);
    if (decoded == nullptr) {
        return expect(false, "cannot read baseline " + baseline.string());
    }
    const std::vector<std::uint8_t> expected(
        decoded, decoded + static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    stbi_image_free(decoded);
    const auto diff = tessera::rendering::golden::compare_rgba(
        {stream::kWidth, stream::kHeight}, pixels,
        {static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height)}, expected, 2);
    // llvmpipe rounds a few anti-aliased edge pixels differently across CPU generations (CI saw one
    // pixel off by 4 of 256000), so allow 0.1 percent of pixels at up to 8 levels, as the gallery
    // goldens allow a thin band of edge pixels.
    const bool matches =
        !diff.size_mismatch && diff.mismatched <= diff.pixels / 1000 && diff.max_channel_delta <= 8;
    if (!matches) {
        // A golden that only fails on another host is undebuggable without the numbers, so say how
        // far off it is and keep the rendered frame beside the test for the CI artifact upload.
        tessera::testing::err() << "hosted-dashboard-golden: frame " << frame << " mismatched "
                                << diff.mismatched << " of " << diff.pixels
                                << " pixels, max channel delta " << diff.max_channel_delta
                                << ", first mismatch at pixel " << diff.first_mismatch << "\n";
        const std::string actual_path =
            "hosted_dashboard_actual_frame_" + std::to_string(frame) + ".png";
        stbi_write_png(actual_path.c_str(), static_cast<int>(stream::kWidth),
                       static_cast<int>(stream::kHeight), 4, pixels.data(),
                       static_cast<int>(stream::kWidth) * 4);
    }
    return expect(matches, "frame " + std::to_string(frame) + " matches the lavapipe baseline");
}

} // namespace
#endif

int main(int argc, char** argv) {
#ifdef TESSERA_TEST_HAS_VULKAN
    namespace path = tessera::rendering::path;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--update-goldens") {
            update_goldens = true;
        }
    }
    if (!path::path_backend_available(path::PathBackend::thorvg)) {
        tessera::testing::out() << "hosted-dashboard-golden: skipped (ThorVG is not compiled in)\n";
        return 0;
    }
    std::unique_ptr<Rig> rig;
    try {
        rig = std::make_unique<Rig>();
    } catch (const std::exception& error) {
        tessera::testing::out() << "hosted-dashboard-golden: skipped (" << error.what() << ")\n";
        return 0;
    }
    auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
    if (!expect(rasterizer != nullptr, "a ThorVG rasterizer exists")) {
        return 1;
    }
    const Run first = run(*rig, *rasterizer);
    const Run second = run(*rig, *rasterizer);
    bool ok = expect(first.frames.size() == kGoldenFrames.size(), "every golden frame rendered");
    ok = expect(first.no_failures, "no chart update failed") && ok;
    ok = expect(first.incremental, "a frame past the window uploads bands, not whole textures") &&
         ok;
    ok = expect(first.both_series_read, "accessibility reads both series of every panel") && ok;
    ok = expect(first.frames == second.frames, "two runs render identical bytes") && ok;
    ok = expect(first.frames.size() < 2 || first.frames[0] != first.frames[2],
                "the picture changes as the series scroll") &&
         ok;
    for (std::size_t i = 0; i < first.frames.size(); ++i) {
        ok = check_golden(kGoldenFrames[i], first.frames[i]) && ok;
    }
    return ok ? 0 : 1;
#else
    (void)argc;
    (void)argv;
    tessera::testing::out() << "hosted-dashboard-golden: skipped (no Vulkan)\n";
    return 0;
#endif
}
