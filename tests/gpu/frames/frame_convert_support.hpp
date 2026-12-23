// SPDX-License-Identifier: MIT
//
// Running a conversion on a device and reading the texture back: it is drawn 1:1 with a nearest
// sampler into a render target.

#pragma once

#include "frame_convert_reference.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdlib>
#include <memory>
#include <string>

namespace tessera::tests::frame_convert {

namespace gpu = tessera::rendering::gpu;

inline int failures = 0;

inline void expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "frame_convert: " << message << "\n";
        ++failures;
    }
}

struct Harness {
    explicit Harness(rhi::Device& owner)
        : device(owner) {
        rhi::PipelineDesc desc;
        desc.shader_id = gpu::kBatched2dShaderId;
        desc.vertex_layout.stride = gpu::kVertex2DStride;
        desc.vertex_layout.attributes = gpu::kVertex2DAttributes;
        desc.vertex_layout.attribute_count = gpu::kVertex2DAttributeCount;
        desc.color_format = rhi::TextureFormat::R8G8B8A8Unorm;
        desc.push_constant_size = sizeof(gpu::Batched2DPushConstants);
        desc.storage_buffer = true;
        desc.blend = rhi::BlendMode::Opaque;
        pipeline = device.create_pipeline(desc);
        const std::array<std::uint8_t, 4> pixel{255, 255, 255, 255};
        rhi::TextureDesc white_desc;
        white_desc.extent = {1, 1};
        white_desc.pixels = pixel.data();
        white_desc.row_pitch = 4;
        white = device.create_texture(white_desc);
    }

    [[nodiscard]] std::unique_ptr<rhi::Texture> texture(std::uint32_t width,
                                                        std::uint32_t height) const {
        rhi::TextureDesc desc;
        desc.extent = {width, height};
        desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
        desc.filter = rhi::Filter::Nearest;
        return device.create_texture(desc);
    }

    [[nodiscard]] Pixels read(rhi::Texture& source, std::uint32_t x, std::uint32_t y,
                              std::uint32_t width, std::uint32_t height) {
        rhi::RenderTargetDesc desc;
        desc.extent = {width, height};
        desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
        auto target = device.create_render_target(desc);
        const float full_width = static_cast<float>(source.extent().width);
        const float full_height = static_cast<float>(source.extent().height);
        gpu::Batched2DRenderer renderer(device, *pipeline, *white);
        auto commands = device.create_command_list();
        renderer.begin(*commands, *target, desc);
        renderer.push_texture(
            {0.0F, 0.0F, static_cast<float>(width), static_cast<float>(height)}, source,
            {static_cast<float>(x) / full_width, static_cast<float>(y) / full_height,
             static_cast<float>(width) / full_width, static_cast<float>(height) / full_height},
            rhi::rgba8(255, 255, 255));
        renderer.end();
        commands->submit();
        device.wait_idle();
        const std::size_t bytes = std::size_t{width} * height * 4;
        auto readback = device.create_buffer({bytes, rhi::BufferUsage::Readback});
        auto copy = device.create_command_list();
        copy->copy_target_to_buffer(*target, *readback);
        copy->submit();
        device.wait_idle();
        Pixels pixels(bytes);
        readback->read(pixels.data(), pixels.size());
        return pixels;
    }

    void compare(const std::string& name, const Pixels& got, const Pixels& want, int tolerance) {
        if (got.size() != want.size()) {
            expect(false, name + ": size");
            return;
        }
        for (std::size_t i = 0; i < got.size(); ++i) {
            if (std::abs(int{got[i]} - int{want[i]}) > tolerance) {
                expect(false, name + ": byte " + std::to_string(i) + " is " +
                                  std::to_string(got[i]) + ", expected " +
                                  std::to_string(want[i]));
                return;
            }
        }
    }

    void check(const std::string& name, frames::FrameConverter& converter,
               const frames::ImageDesc& desc, const frames::DisplaySettings& settings,
               int tolerance) {
        const std::vector<std::uint8_t> bytes = synthetic(desc);
        frames::ImagePool pool(1, 0);
        const frames::ImageHandle frame = pool.borrow(desc, {}, bytes.data(), nullptr, nullptr);
        if (converter.prepare(desc, settings) != frames::ConvertSupport::Supported ||
            !converter.write(frame)) {
            expect(false, name + ": not prepared");
            return;
        }
        auto output = texture(desc.width, desc.height);
        auto commands = device.create_command_list();
        converter.record(*commands, *output);
        commands->submit();
        device.wait_idle();
        compare(name, read(*output, 0, 0, desc.width, desc.height),
                reference(desc, bytes, settings), tolerance);
    }

    void check(const std::string& name, const frames::ImageDesc& desc,
               const frames::DisplaySettings& settings, int tolerance) {
        frames::FrameConverter converter(device);
        check(name, converter, desc, settings, tolerance);
    }

    rhi::Device& device;
    std::unique_ptr<rhi::Pipeline> pipeline;
    std::unique_ptr<rhi::Texture> white;
};

} // namespace tessera::tests::frame_convert
