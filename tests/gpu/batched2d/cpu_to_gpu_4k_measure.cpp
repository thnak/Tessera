// SPDX-License-Identifier: MIT
//
// Manual measurement tool (not part of the CTest run): what the CPU-rasterize-then-upload paths
// cost at 4K on a real Vulkan device. It exists to put numbers behind the decision to move vector
// paths (and other CPU-produced pixels) onto the GPU, instead of guessing:
//
//   1. ThorVG CPU raster of a vector scene into a 3840x2160 RGBA8 buffer;
//   2. the RHI upload of that buffer (create_texture and Texture::write), split into the CPU-side
//      cost (the call returns, the copy is queued) and the time until the GPU has the pixels;
//   3. the image path: deterministic nearest resample + upload through ImageTextureCache;
//   4. glyph-atlas page style whole-page writes;
//   5. a plain memcpy of the same bytes, the host-bandwidth floor the staging copy cannot beat.
//
// Every row prints min/median/max over the iterations, then a budget table against 60/120/240 Hz.

#include "cpu_to_gpu_4k_measure.hpp"
#include "tessera/rendering/path/path_rasterizer.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

using namespace measure;

namespace {

// A closed rectangle path.
[[nodiscard]] path::Path rect_path(float x0, float y0, float x1, float y1) {
    path::Path result;
    result.segments.push_back({path::SegmentKind::move_to, {x0, y0}, {}, {}});
    result.segments.push_back({path::SegmentKind::line_to, {x1, y0}, {}, {}});
    result.segments.push_back({path::SegmentKind::line_to, {x1, y1}, {}, {}});
    result.segments.push_back({path::SegmentKind::line_to, {x0, y1}, {}, {}});
    result.segments.push_back({path::SegmentKind::close, {}, {}, {}});
    return result;
}

// A closed four-cubic blob (circle-like) centered at (cx, cy) with radius r.
[[nodiscard]] path::Path blob_path(float cx, float cy, float r) {
    constexpr float k = 0.5522847498f;
    const float c = r * k;
    path::Path result;
    result.segments.push_back({path::SegmentKind::move_to, {cx + r, cy}, {}, {}});
    result.segments.push_back(
        {path::SegmentKind::cubic_to, {cx + r, cy + c}, {cx + c, cy + r}, {cx, cy + r}});
    result.segments.push_back(
        {path::SegmentKind::cubic_to, {cx - c, cy + r}, {cx - r, cy + c}, {cx - r, cy}});
    result.segments.push_back(
        {path::SegmentKind::cubic_to, {cx - r, cy - c}, {cx - c, cy - r}, {cx, cy - r}});
    result.segments.push_back(
        {path::SegmentKind::cubic_to, {cx + c, cy - r}, {cx + r, cy - c}, {cx + r, cy}});
    result.segments.push_back({path::SegmentKind::close, {}, {}, {}});
    return result;
}

[[nodiscard]] path::PathShape filled(path::Path geometry, path::Rgba8 color) {
    path::PathShape shape;
    shape.path = std::move(geometry);
    shape.paint.fill = color;
    return shape;
}

[[nodiscard]] path::PathShape stroked(path::Path geometry, path::Rgba8 color, float width) {
    path::PathShape shape;
    shape.path = std::move(geometry);
    path::StrokeStyle stroke;
    stroke.color = color;
    stroke.width = width;
    stroke.cap = path::LineCap::round;
    stroke.join = path::LineJoin::round;
    shape.paint.stroke = stroke;
    return shape;
}

// "Sparse": icon/chart-like content, 15 small shapes. Raster cost should be dominated by clearing
// and compositing a small share of the 8.3M pixels.
[[nodiscard]] std::vector<path::PathShape> sparse_scene() {
    std::vector<path::PathShape> shapes;
    for (int i = 0; i < 15; ++i) {
        const float cx = 300.0f + static_cast<float>(i % 5) * 700.0f;
        const float cy = 400.0f + static_cast<float>(i / 5) * 650.0f;
        shapes.push_back(filled(blob_path(cx, cy, 120.0f), {40, 160, 220, 255}));
        shapes.push_back(stroked(blob_path(cx, cy, 150.0f), {220, 80, 60, 255}, 8.0f));
    }
    return shapes;
}

// "Dense": big-area content, the case the owner worries about. Large fills cover most of the
// frame, so raster cost scales with area rather than with shape count.
[[nodiscard]] std::vector<path::PathShape> dense_scene() {
    std::vector<path::PathShape> shapes;
    shapes.push_back(filled(rect_path(0, 0, k4kWidth, k4kHeight), {20, 24, 32, 255}));
    for (int i = 0; i < 6; ++i) {
        const float f = static_cast<float>(i);
        shapes.push_back(filled(blob_path(1920.0f + f * 40.0f, 1080.0f, 1000.0f - f * 120.0f),
                                {static_cast<std::uint8_t>(40 + i * 30), 120, 200, 200}));
        shapes.push_back(stroked(blob_path(1920.0f, 1080.0f + f * 30.0f, 1050.0f - f * 100.0f),
                                 {240, 200, 60, 220}, 14.0f));
    }
    return shapes;
}

struct Scene {
    const char* name;
    std::vector<path::PathShape> shapes;
};

} // namespace

int main(int argc, char** argv) {
    const std::uint64_t bytes_4k_early = static_cast<std::uint64_t>(k4kWidth) * k4kHeight * 4U;

    // `--cpu-only` runs the hypotheses that need no GPU and stops. It exists so the measurement in
    // issue #689 (the decode-target downscale's CPU cost) can be taken on a machine with no Vulkan
    // device - a laptop, a container, or the lavapipe lane - instead of only on the two GPUs.
    const bool cpu_only = argc > 1 && std::string_view(argv[1]) == "--cpu-only";
    if (cpu_only) {
        // A deterministic pattern, so two machines measure the same work rather than the same size.
        std::vector<std::uint8_t> source(bytes_4k_early);
        for (std::size_t i = 0; i < source.size(); ++i) {
            source[i] = static_cast<std::uint8_t>((i * 2654435761U) >> 24);
        }
        measure_downscale_box(source);
        return 0;
    }

    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Vulkan;

    try {
        const auto device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
        const std::uint64_t bytes_4k = static_cast<std::uint64_t>(k4kWidth) * k4kHeight * 4U;
        tessera::testing::out() << "cpu_to_gpu_4k: " << k4kWidth << "x" << k4kHeight
                                << " RGBA8 = " << (bytes_4k / (1024.0 * 1024.0))
                                << " MiB per frame, " << kIterations << " iterations after "
                                << kWarmup << " warm-up\n\n";

        std::vector<std::uint8_t> frame(bytes_4k, 0);
        std::vector<std::uint8_t> staging_probe(bytes_4k, 0);
        double raster_dense_ms = 0.0;
        double raster_sparse_ms = 0.0;

        // 5. Host-bandwidth floor.
        tessera::testing::out() << "[host floor]\n";
        const Sample memcpy_sample = time_it([&] {
            std::memcpy(staging_probe.data(), frame.data(), frame.size());
            // Keep the optimizer from dropping the copy.
            frame[0] = static_cast<std::uint8_t>(frame[0] + staging_probe[bytes_4k / 2]);
        });
        print_row("memcpy 4K RGBA8 (CPU->CPU)", memcpy_sample, bytes_4k);
        const Sample clear_sample =
            time_it([&] { std::fill(frame.begin(), frame.end(), static_cast<std::uint8_t>(0)); });
        print_row("clear 4K RGBA8", clear_sample, bytes_4k);

        // 1. ThorVG CPU raster.
        tessera::testing::out() << "\n[1. ThorVG CPU raster 4K]\n";
        const auto rasterizer = path::make_path_rasterizer(path::PathBackend::thorvg);
        if (rasterizer == nullptr || rasterizer->backend_name() != "thorvg-cpu") {
            tessera::testing::out()
                << "ThorVG backend unavailable in this build; skipping raster rows\n";
        } else {
            std::vector<Scene> scenes;
            scenes.push_back({"sparse (30 shapes, small area)", sparse_scene()});
            scenes.push_back({"dense (13 shapes, full-frame fills)", dense_scene()});
            for (Scene& scene : scenes) {
                const path::RasterTarget target{std::span<std::uint8_t>(frame), k4kWidth, k4kHeight,
                                                k4kWidth * 4U};
                const Sample sample = time_it([&] {
                    std::fill(frame.begin(), frame.end(), static_cast<std::uint8_t>(0));
                    const auto result = rasterizer->rasterize(scene.shapes, target);
                    if (!result.has_value()) {
                        throw std::runtime_error("rasterize failed");
                    }
                });
                print_row(std::string("raster+clear ") + scene.name, sample, bytes_4k);
                (scene.name[0] == 's' ? raster_sparse_ms : raster_dense_ms) = sample.median;
            }
        }

        // 2. RHI upload of the raster buffer.
        tessera::testing::out() << "\n[2. RHI upload 4K (create_texture / Texture::write)]\n";
        rhi::TextureDesc desc;
        desc.extent = {k4kWidth, k4kHeight};
        desc.pixels = frame.data();
        desc.row_pitch = static_cast<std::size_t>(k4kWidth) * 4U;
        desc.filter = rhi::Filter::Linear;

        std::vector<std::unique_ptr<rhi::Texture>> keep;
        const Sample create_cpu = time_it([&] {
            keep.push_back(device->create_texture(desc));
            if (keep.size() > 4) {
                device->wait_idle();
                keep.clear();
            }
        });
        device->wait_idle();
        keep.clear();
        print_row("create_texture 4K: CPU side (call returns)", create_cpu, bytes_4k);

        const Sample create_done = time_it([&] {
            auto texture = device->create_texture(desc);
            device->wait_idle();
        });
        print_row("create_texture 4K: until GPU has pixels", create_done, bytes_4k);

        auto target_texture = device->create_texture([&] {
            rhi::TextureDesc blank = desc;
            blank.pixels = nullptr;
            return blank;
        }());
        device->wait_idle();
        const Sample write_cpu =
            time_it([&] { target_texture->write(frame.data(), frame.size()); });
        device->wait_idle();
        print_row("Texture::write 4K: CPU side (call returns)", write_cpu, bytes_4k);
        const Sample write_done = time_it([&] {
            target_texture->write(frame.data(), frame.size());
            device->wait_idle();
        });
        print_row("Texture::write 4K: until GPU has pixels", write_done, bytes_4k);

        // 3. Image path.
        tessera::testing::out() << "\n[3. ImageTextureCache miss (resample_nearest + upload)]\n";
        image::DecodedImage source;
        source.width = source.source_width = k4kWidth;
        source.height = source.source_height = k4kHeight;
        source.format = image::ImageFormat::png;
        source.content_hash = 0xC0FFEEULL;
        source.rgba.assign(bytes_4k, 0x7F);
        image::ImageTextureCacheConfig cache_config;
        cache_config.max_bytes = 512ULL * 1024ULL * 1024ULL;
        image::ImageTextureCache cache(*device, cache_config);

        struct ImageCase {
            const char* name;
            std::uint32_t width;
            std::uint32_t height;
            std::uint32_t levels;
        };
        std::vector<ImageCase> cases = {
            {"4K -> 4K raster, 1 level", k4kWidth, k4kHeight, 1},
            {"4K -> 1080p raster, 1 level", 1920, 1080, 1},
        };
        if (cache.supports_mipmaps()) {
            cases.push_back({"4K -> 4K raster, full mip chain", k4kWidth, k4kHeight,
                             rhi::full_mip_levels({k4kWidth, k4kHeight})});
        }
        double image_4k_ms = 0.0;
        for (const ImageCase& image_case : cases) {
            image::ImageTextureKey key;
            key.content_hash = source.content_hash;
            key.width = image_case.width;
            key.height = image_case.height;
            key.levels = image_case.levels;
            const Sample sample = time_it([&] {
                cache.invalidate_all();
                const auto result = cache.acquire(source, key);
                if (!result.has_value()) {
                    throw std::runtime_error("image acquire failed");
                }
                device->wait_idle();
            });
            print_row(std::string("image ") + image_case.name + " (to GPU)", sample,
                      static_cast<std::uint64_t>(image_case.width) * image_case.height * 4U);
            if (image_case.levels == 1 && image_case.width == k4kWidth) {
                image_4k_ms = sample.median;
            }
        }

        // 4. Glyph-atlas style page writes.
        tessera::testing::out() << "\n[4. Whole-page writes (glyph atlas style)]\n";
        for (const std::uint32_t side : {512U, 1024U, 2048U}) {
            rhi::TextureDesc page_desc;
            page_desc.extent = {side, side};
            auto page = device->create_texture(page_desc);
            device->wait_idle();
            std::vector<std::uint8_t> page_pixels(static_cast<std::size_t>(side) * side * 4U, 0x55);
            const Sample sample = time_it([&] {
                page->write(page_pixels.data(), page_pixels.size());
                device->wait_idle();
            });
            print_row("page " + std::to_string(side) + "x" + std::to_string(side) +
                          " write (until GPU)",
                      sample, page_pixels.size());
        }

        // Hypothesis checks behind the issue plan (#681, #682, #683).
        measure_staging_hypothesis(*device, frame);
        measure_create_texture_tail(*device, frame);
        measure_resample_hypothesis(frame);
        measure_downscale_box(frame);
        measure_nearest_exactness(*device);
        measure_encode_hypothesis();

        // Per-step create_texture timers (issue #697, work item 1): the direct attribution of the
        // tail, read from the device's own counters over every create above.
        if (const auto timings = tessera::rendering::vulkan::texture_create_timings(*device)) {
            const auto ms = [](std::uint64_t ns) { return static_cast<double>(ns) / 1.0e6; };
            const double calls = timings->calls > 0 ? static_cast<double>(timings->calls) : 1.0;
            tessera::testing::out()
                << "\n[create_texture per-step timers, " << timings->calls << " calls]\n";
            std::printf("vmaCreateImage            avg=%8.3f  max=%8.3f ms\n",
                        ms(timings->image_ns) / calls, ms(timings->image_ns_max));
            std::printf("staging write (memcpy)    avg=%8.3f  max=%8.3f ms\n",
                        ms(timings->staging_write_ns) / calls, ms(timings->staging_write_ns_max));
            std::printf("submit_upload             avg=%8.3f  max=%8.3f ms\n",
                        ms(timings->submit_ns) / calls, ms(timings->submit_ns_max));
        }

        // 6. Per-frame budget summary.
        tessera::testing::out()
            << "\n[budget: what one animated 4K vector frame costs on this path]\n";
        const double upload_ms = write_cpu.median;
        if (raster_dense_ms > 0.0) {
            print_budget("dense raster + Texture::write (CPU side)", raster_dense_ms + upload_ms);
        }
        if (raster_sparse_ms > 0.0) {
            print_budget("sparse raster + Texture::write (CPU side)", raster_sparse_ms + upload_ms);
        }
        print_budget("image 4K miss (resample + upload, to GPU)", image_4k_ms);
    } catch (const std::exception& error) {
        tessera::testing::err() << "cpu_to_gpu_4k_measure: skipped (" << error.what() << ")\n";
        return 1;
    }
    return 0;
}
