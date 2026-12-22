// SPDX-License-Identifier: MIT
//
// The `batched2d_nv12` program on a real Vulkan device, without an import: the two planes are
// ordinary render targets bound where an NV12 texture's planes go. That runs every matrix, range,
// siting, gamut and transfer on lavapipe, where no external handle exists, and pins the crop clamp.
// The import path itself is external_interop_tests.cpp (Windows).

#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/clip_records.hpp"
#include "tessera/rendering/gpu/yuv_conversion.hpp"
#include "tessera/rendering/vulkan/batched2d_pipeline.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/testing/err_stream.hpp"
#include "yuv_reference.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace tessera::rendering;
using namespace tessera::testing::external;

int failures = 0;

void expect(bool condition, const std::string& what) {
    if (!condition) {
        tessera::testing::err() << "nv12_shader: FAIL " << what << "\n";
        ++failures;
    }
}

rhi::RenderTargetDesc target_desc(rhi::Extent2D extent) {
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    return desc;
}

// A target holding `texels` exactly: one plane of the frame.
std::unique_ptr<rhi::RenderTarget> plane_target(rhi::Device& device, rhi::Pipeline& pipeline,
                                                rhi::Texture& white, rhi::Extent2D extent,
                                                const std::vector<std::uint8_t>& texels) {
    rhi::TextureDesc texture_desc;
    texture_desc.extent = extent;
    texture_desc.pixels = texels.data();
    texture_desc.row_pitch = static_cast<std::size_t>(extent.width) * 4;
    auto texture = device.create_texture(texture_desc);
    auto target = device.create_render_target(target_desc(extent));
    gpu::Batched2DConfig config;
    config.golden_mode = true;
    gpu::Batched2DRenderer renderer(device, pipeline, white, config);
    auto list = device.create_command_list();
    renderer.begin(*list, *target, target_desc(extent));
    renderer.push_texture_exact(
        {0, 0, static_cast<float>(extent.width), static_cast<float>(extent.height)}, *texture,
        {1.0f, 1.0f, 1.0f, 1.0f});
    renderer.end();
    list->submit();
    return target;
}

struct Planes {
    std::unique_ptr<rhi::RenderTarget> luma;
    std::unique_ptr<rhi::RenderTarget> chroma;
};

Planes upload(rhi::Device& device, rhi::Pipeline& pipeline, rhi::Texture& white,
              const Nv12Frame& frame) {
    std::vector<std::uint8_t> luma;
    for (const std::uint8_t value : frame.luma) {
        luma.insert(luma.end(), {value, 0, 0, 255});
    }
    std::vector<std::uint8_t> chroma;
    for (std::size_t index = 0; index < frame.chroma.size(); index += 2) {
        chroma.insert(chroma.end(), {frame.chroma[index], frame.chroma[index + 1], 0, 255});
    }
    return {plane_target(device, pipeline, white, {frame.width, frame.height}, luma),
            plane_target(device, pipeline, white, {frame.width / 2, frame.height / 2}, chroma)};
}

// Draws the planes over a whole target of `extent`, showing `uv_bounds` of them.
std::vector<std::uint8_t> draw(rhi::Device& device, rhi::Pipeline& pipeline, const Planes& planes,
                               rhi::Extent2D extent, rhi::YuvColorInfo info,
                               const std::array<float, 4>& uv_bounds) {
    const float width = static_cast<float>(extent.width);
    const float height = static_cast<float>(extent.height);
    std::array<gpu::Vertex2D, 6> vertices{};
    constexpr std::array<std::array<int, 2>, 6> kCorners{
        {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}}};
    for (std::size_t index = 0; index < vertices.size(); ++index) {
        const bool right = kCorners[index][0] != 0;
        const bool bottom = kCorners[index][1] != 0;
        vertices[index].x = right ? width : 0.0f;
        vertices[index].y = bottom ? height : 0.0f;
        vertices[index].u = right ? uv_bounds[2] : uv_bounds[0];
        vertices[index].v = bottom ? uv_bounds[3] : uv_bounds[1];
        vertices[index].mode = 2.0f;
    }
    auto vertex_buffer = device.create_buffer({sizeof(vertices), rhi::BufferUsage::Vertex});
    vertex_buffer->write(vertices.data(), sizeof(vertices));
    const std::vector<std::uint8_t> zeros(gpu::clip::buffer_bytes(
        gpu::clip::kMaxClipRecords, gpu::clip::kMaxClipSets, gpu::clip::kMaxClipVertices));
    auto clips = device.create_buffer({zeros.size(), rhi::BufferUsage::Storage});
    clips->write(zeros.data(), zeros.size());

    gpu::Nv12PushConstants push;
    push.base.viewport_width = width;
    push.base.viewport_height = height;
    push.base.aa_radius = 0.0f;
    push.set_color(info);
    push.uv_bounds = uv_bounds;

    auto target = device.create_render_target(target_desc(extent));
    const std::size_t bytes = static_cast<std::size_t>(extent.width) * extent.height * 4;
    auto readback = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto list = device.create_command_list();
    // Sampled targets bind after the pipeline and outside a pass, and a pipeline binds only into an
    // open list; the empty pass opens it.
    list->begin_render_pass(*target, target_desc(extent));
    list->end_render_pass();
    list->bind_pipeline(pipeline);
    list->bind_sampled_target(0, *planes.luma);
    list->bind_sampled_target(1, *planes.chroma);
    list->bind_storage_buffer(1, *clips);
    list->begin_render_pass(*target, target_desc(extent));
    list->set_viewport({0.0f, 0.0f, width, height});
    list->set_scissor({0, 0, extent.width, extent.height});
    list->push_constants(&push, sizeof(push));
    list->bind_vertex_buffer(*vertex_buffer);
    list->draw(6);
    list->end_render_pass();
    list->copy_target_to_buffer(*target, *readback);
    list->submit();
    std::vector<std::uint8_t> pixels(bytes);
    readback->read(pixels.data(), bytes);
    return pixels;
}

// The largest channel difference between the drawn frame and the CPU conversion of `info`.
int worst_channel(const std::vector<std::uint8_t>& pixels, const Nv12Frame& frame,
                  rhi::YuvColorInfo info) {
    int worst = 0;
    for (std::uint32_t y = 0; y < frame.height; ++y) {
        for (std::uint32_t x = 0; x < frame.width; ++x) {
            const std::size_t at = (static_cast<std::size_t>(y) * frame.width + x) * 4;
            worst = std::max(worst, pixel_error({pixels[at], pixels[at + 1], pixels[at + 2]}, frame,
                                                x, y, info));
        }
    }
    return worst;
}

} // namespace

int main() {
    rhi::DeviceDesc desc;
    desc.validation = true;
    std::unique_ptr<rhi::Device> device;
    try {
        device = vulkan::create_vulkan_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "nv12_shader: skipped (" << error.what() << ")\n";
        return 0;
    }
    if (!device->supports_second_sampled_target() || !device->supports_storage_buffers()) {
        tessera::testing::out() << "nv12_shader: skipped (no second sampled image)\n";
        return 0;
    }
    auto pipeline = device->create_pipeline(vulkan::batched2d_pipeline_desc());
    auto nv12_pipeline = device->create_pipeline(vulkan::batched2d_nv12_pipeline_desc());
    const std::uint32_t white_texel = 0xFFFFFFFFu;
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = &white_texel;
    auto white = device->create_texture(white_desc);

    const Nv12Frame frame = nv12_pattern(64, 48, 1);
    const Planes planes = upload(*device, *pipeline, *white, frame);
    for (const rhi::YuvColorInfo info : kColorInfos) {
        const std::vector<std::uint8_t> pixels =
            draw(*device, *nv12_pipeline, planes, {64, 48}, info, {0.0f, 0.0f, 1.0f, 1.0f});
        const int worst = worst_channel(pixels, frame, info);
        tessera::testing::out() << "nv12_shader: " << color_label(info) << " worst " << worst
                                << "\n";
        expect(worst <= color_tolerance(info),
               color_label(info) + " is off by " + std::to_string(worst));
        // The pattern tells the sitings apart, or the check above would pass for a wrong one.
        for (const rhi::ChromaSiting siting :
             {rhi::ChromaSiting::Left, rhi::ChromaSiting::Center, rhi::ChromaSiting::TopLeft}) {
            rhi::YuvColorInfo other = info;
            other.siting = siting;
            expect(siting == info.siting || worst_channel(pixels, frame, other) > 10,
                   color_label(info) + " cannot be told from another siting");
        }
    }

    // The crop clamp: grey rows above decoder padding of a loud colour, magnified 4x. Without the
    // per-plane clamp the last rows blend towards the padding.
    Nv12Frame padded{32, 32, std::vector<std::uint8_t>(1024, 128),
                     std::vector<std::uint8_t>(512, 128)};
    std::fill(padded.luma.begin() + 32 * 24, padded.luma.end(), std::uint8_t{235});
    std::fill(padded.chroma.begin() + 32 * 12, padded.chroma.end(), std::uint8_t{250});
    const Planes padded_planes = upload(*device, *pipeline, *white, padded);
    const std::vector<std::uint8_t> cropped =
        draw(*device, *nv12_pipeline, padded_planes, {128, 96}, {}, {0.0f, 0.0f, 1.0f, 0.75f});
    const Rgb grey = reference_rgb(128, 128, 128, {});
    bool clean = true;
    for (std::size_t at = 0; at < cropped.size(); at += 4) {
        clean = clean && near_rgb({cropped[at], cropped[at + 1], cropped[at + 2]}, grey, 1);
    }
    expect(clean, "decoder padding bleeds into the cropped picture");
    if (failures == 0) {
        tessera::testing::out() << "nv12_shader: ok\n";
    }
    return failures == 0 ? 0 : 1;
}
