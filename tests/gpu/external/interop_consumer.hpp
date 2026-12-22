// SPDX-License-Identifier: MIT
//
// The renderer half of the external-interop tests: a real device with the app's renderer, one
// recorded frame, and the comparison of its pixels with the CPU conversion.

#pragma once

#include "d3d11_producer.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/testing/err_stream.hpp"
#include "yuv_reference.hpp"

#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace tessera::testing::external {

namespace gpu = tessera::rendering::gpu;
namespace vulkan = tessera::rendering::vulkan;

inline constexpr rhi::Extent2D kExtent{64, 48};
inline constexpr rhi::Rect kWhole{0.0f, 0.0f, 1.0f, 1.0f};
inline constexpr rhi::Color kWhite{1.0f, 1.0f, 1.0f, 1.0f};
inline constexpr std::uint64_t kTimeoutMs = 5000;
inline constexpr std::uint64_t kUnblock = 1000;

inline int failures = 0;
inline std::string backend_name;

inline bool expect(bool condition, const std::string& what) {
    if (!condition) {
        tessera::testing::err() << "external_interop: FAIL " << backend_name << ": " << what
                                << "\n";
        ++failures;
    }
    return condition;
}

// One backend under test with the renderer the app draws with.
struct Consumer {
    std::unique_ptr<rhi::Device> device;
    rhi::ExternalTextureCaps caps;
    std::unique_ptr<rhi::Pipeline> pipeline;
    std::unique_ptr<rhi::Pipeline> nv12_pipeline;
    std::unique_ptr<rhi::Texture> white;
    std::unique_ptr<gpu::Batched2DRenderer> renderer;

    explicit Consumer(std::unique_ptr<rhi::Device> made)
        : device(std::move(made)),
          caps(device->external_texture_caps()) {
        rhi::PipelineDesc desc = vulkan::batched2d_pipeline_desc();
        desc.second_sampled = desc.second_sampled && device->supports_second_sampled_target();
        pipeline = device->create_pipeline(desc);
        const std::uint32_t texel = 0xFFFFFFFFu;
        rhi::TextureDesc white_desc;
        white_desc.extent = {1, 1};
        white_desc.pixels = &texel;
        white = device->create_texture(white_desc);
        gpu::Batched2DConfig config;
        config.golden_mode = true;
        renderer = std::make_unique<gpu::Batched2DRenderer>(*device, *pipeline, *white, config);
        if (caps.nv12_sampling) {
            nv12_pipeline = device->create_pipeline(vulkan::batched2d_nv12_pipeline_desc());
            renderer->set_nv12_pipeline(nv12_pipeline.get());
        }
    }
    // What a decoder needs: its adapter, both formats and the fence.
    [[nodiscard]] bool usable() const {
        return caps.d3d11_texture && caps.bgra8 && (caps.nv12 || caps.nv12_split) &&
               caps.nv12_sampling && caps.fence_sync && caps.adapter_luid != 0;
    }
    // A producer of NV12 pictures in a form this device takes, as a decoder chooses it.
    [[nodiscard]] std::unique_ptr<D3d11Producer> nv12_producer(rhi::Extent2D extent) const {
        return D3d11Producer::create(caps.adapter_luid, rhi::ExternalTextureFormat::Nv12, extent,
                                     !caps.nv12);
    }
};

// One recorded frame: red rect, the texture over the whole target, a green corner on top, so the
// batches around the external quad are checked for restored state too.
struct Shot {
    std::unique_ptr<rhi::RenderTarget> target;
    std::unique_ptr<rhi::Buffer> readback;
    std::unique_ptr<rhi::CommandList> list;

    [[nodiscard]] std::vector<std::uint8_t> pixels() const {
        std::vector<std::uint8_t> out(readback->size());
        readback->read(out.data(), out.size());
        return out;
    }
};

inline Shot record(Consumer& consumer, const rhi::ExternalTexture& texture,
                   rhi::Extent2D extent = kExtent, const rhi::Rect& uv = kWhole,
                   gpu::QuarterTurn turn = gpu::QuarterTurn::None) {
    Shot shot;
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    shot.target = consumer.device->create_render_target(desc);
    shot.readback = consumer.device->create_buffer(
        {static_cast<std::size_t>(extent.width) * extent.height * 4, rhi::BufferUsage::Readback});
    shot.list = consumer.device->create_command_list();
    const rhi::Rect all{0.0f, 0.0f, static_cast<float>(extent.width),
                        static_cast<float>(extent.height)};
    consumer.renderer->begin(*shot.list, *shot.target, desc);
    consumer.renderer->push_rect(all, {1.0f, 0.0f, 0.0f, 1.0f});
    expect(consumer.renderer->push_external_texture(all, texture, uv, kWhite, turn),
           "the quad records");
    consumer.renderer->push_rect({0.0f, 0.0f, 2.0f, 2.0f}, {0.0f, 1.0f, 0.0f, 1.0f});
    consumer.renderer->end();
    shot.list->copy_target_to_buffer(*shot.target, *shot.readback);
    return shot;
}

inline Rgb pixel(const std::vector<std::uint8_t>& image, std::uint32_t x, std::uint32_t y,
                 std::uint32_t width = kExtent.width) {
    const std::size_t at = (static_cast<std::size_t>(y) * width + x) * 4;
    return {image[at], image[at + 1], image[at + 2]};
}

// The largest channel difference to the CPU conversion, without the corner record() draws over.
inline int worst_nv12(const std::vector<std::uint8_t>& image, const Nv12Frame& frame,
                      rhi::YuvColorInfo info, std::uint32_t step = 1) {
    int worst = 0;
    for (std::uint32_t y = 0; y < frame.height; y += step) {
        for (std::uint32_t x = 0; x < frame.width; x += step) {
            if (x < 2 && y < 2) {
                continue;
            }
            worst =
                std::max(worst, pixel_error(pixel(image, x, y, frame.width), frame, x, y, info));
        }
    }
    return worst;
}

} // namespace tessera::testing::external
