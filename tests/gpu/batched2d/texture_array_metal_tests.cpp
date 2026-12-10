// SPDX-License-Identifier: MIT
//
// Real-Metal pixel test for the texture-array path (RHI 1.7, issue #480 part 2), the Metal twin of
// texture_array_gpu_tests.cpp. The batched renderer ends a batch whenever the sampled texture
// changes; with the array the textures are bound once and each vertex carries its slot.
//
// What this pins on a device that reports the capability:
//  - the draw-call count collapses (one draw for a scene that alternates two textures),
//  - the pixels are byte-identical to the one-set-per-texture path, which also proves each texture
//    reaches the shader with its own sampler state, and
//  - the two pages land as exactly the colours they hold (red and green, 256 pixels each).
//
// Skips without a Metal device or without the MSL table (TESSERA_SHADER_CROSS=OFF).

#include "tessera/testing/err_stream.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/metal/metal_device.hpp"
#include "tessera/rendering/metal/metal_shader_registry.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
using tessera::rendering::gpu::Batched2DConfig;
using tessera::rendering::gpu::Batched2DRenderer;

constexpr rhi::Extent2D kExtent{64, 64};
constexpr std::uint8_t kBackdrop = 24;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "texture_array_metal: " << message << "\n";
    }
    return condition;
}

rhi::RenderTargetDesc target_desc() {
    rhi::RenderTargetDesc desc;
    desc.extent = kExtent;
    desc.clear_color = rhi::rgba8(kBackdrop, kBackdrop, kBackdrop);
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    return desc;
}

// A page of one solid colour, so a wrong slot is visible as a wrong colour rather than as a subtle
// sampling difference.
std::unique_ptr<rhi::Texture> solid_page(rhi::Device& device, std::uint8_t r, std::uint8_t g,
                                         std::uint8_t b) {
    std::vector<std::uint8_t> texels;
    for (int index = 0; index < 4 * 4; ++index) {
        texels.insert(texels.end(), {r, g, b, 255});
    }
    rhi::TextureDesc desc;
    desc.extent = {4, 4};
    desc.pixels = texels.data();
    desc.row_pitch = 4 * 4;
    return device.create_texture(desc);
}

std::vector<std::uint8_t> read_target(rhi::Device& device, rhi::RenderTarget& target) {
    const std::size_t bytes =
        static_cast<std::size_t>(kExtent.width) * kExtent.height * sizeof(std::uint32_t);
    auto readback = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto commands = device.create_command_list();
    commands->copy_target_to_buffer(target, *readback);
    commands->submit();
    std::vector<std::uint8_t> pixels(bytes);
    readback->read(pixels.data(), pixels.size());
    return pixels;
}

// The scene: alternating quads over two textures, which is the interleaved image/text shape. Every
// quad is 8x8 at a distinct position, so a slot mix-up changes specific pixels.
void paint_scene(Batched2DRenderer& renderer, rhi::Texture& first, rhi::Texture& second) {
    const rhi::Rect uv{0, 0, 1, 1};
    const rhi::Color white = rhi::rgba8(255, 255, 255);
    for (std::uint32_t index = 0; index < 8; ++index) {
        rhi::Texture& texture = index % 2U == 0U ? first : second;
        renderer.push_texture({static_cast<float>(index) * 8.0f, 0.0f, 8.0f, 8.0f}, texture, uv,
                              white);
    }
}

// The descriptor the batched renderer needs. The push-constant size is exactly the batched2d block:
// Metal checks a push against the pipeline's size, where Vulkan sizes its range for the glass block
// too (this scene draws no glass).
rhi::PipelineDesc batched2d_desc(bool texture_array) {
    rhi::PipelineDesc desc;
    desc.shader_id = texture_array ? tessera::rendering::gpu::kBatched2dArrayShaderId
                                   : tessera::rendering::gpu::kBatched2dShaderId;
    desc.vertex_layout.stride = tessera::rendering::gpu::kVertex2DStride;
    desc.vertex_layout.attributes = tessera::rendering::gpu::kVertex2DAttributes;
    desc.vertex_layout.attribute_count = tessera::rendering::gpu::kVertex2DAttributeCount;
    desc.color_format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.push_constant_size = sizeof(tessera::rendering::gpu::Batched2DPushConstants);
    desc.storage_buffer = true;
    desc.blend = rhi::BlendMode::Alpha;
    desc.texture_array = texture_array;
    return desc;
}

struct Outcome {
    std::uint32_t draw_calls = 0;
    std::vector<std::uint8_t> pixels;
};

Outcome render(rhi::Device& device, rhi::RenderTarget& target, rhi::Pipeline& pipeline,
               rhi::Texture& white, rhi::Texture& first, rhi::Texture& second,
               rhi::Pipeline* array_pipeline) {
    auto commands = device.create_command_list();
    Batched2DConfig config;
    config.enable_aa = false;
    config.golden_mode = true;
    Batched2DRenderer renderer(device, pipeline, white, config);
    if (array_pipeline != nullptr) {
        renderer.set_texture_array_pipeline(array_pipeline);
    }
    const rhi::RenderTargetDesc desc = target_desc();
    renderer.begin(*commands, target, desc);
    paint_scene(renderer, first, second);
    renderer.end();
    commands->submit();
    device.wait_idle();

    Outcome outcome;
    outcome.draw_calls = renderer.draw_calls();
    outcome.pixels = read_target(device, target);
    return outcome;
}

} // namespace

int main() {
    namespace metal = tessera::rendering::metal;
    if (!metal::has_msl_shaders()) {
        tessera::testing::out() << "texture_array_metal: skipped (no MSL table: TESSERA_SHADER_CROSS=OFF)\n";
        return 0;
    }
    rhi::DeviceDesc device_desc;
    device_desc.backend = rhi::Backend::Metal;
    std::unique_ptr<rhi::Device> device;
    try {
        device = metal::create_metal_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "texture_array_metal: skipped (no Metal device: " << error.what() << ")\n";
        return 0;
    }
    if (!expect(device->texture_array_capacity() == 16,
                "the Metal device reports the 16-entry texture array")) {
        return 1;
    }

    auto target = device->create_render_target(target_desc());
    auto pipeline = device->create_pipeline(batched2d_desc(false));
    auto array_pipeline = device->create_pipeline(batched2d_desc(true));

    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    white_desc.row_pitch = 4;
    auto white = device->create_texture(white_desc);

    auto first = solid_page(*device, 255, 0, 0);
    auto second = solid_page(*device, 0, 255, 0);

    // The misuse the contract names, before the frame: a program and a descriptor that disagree,
    // and an array bind with the wrong pipeline.
    {
        auto list = device->create_command_list();
        const std::vector<const rhi::Texture*> pages{first.get(), second.get()};
        bool refused = false;
        try {
            list->bind_texture_array(0, pages);
        } catch (const std::runtime_error&) {
            refused = true;
        }
        bool mismatch = false;
        rhi::PipelineDesc wrong = batched2d_desc(true);
        wrong.shader_id = tessera::rendering::gpu::kBatched2dShaderId;
        try {
            (void)device->create_pipeline(wrong);
        } catch (const std::runtime_error&) {
            mismatch = true;
        }
        list->bind_pipeline(*pipeline);
        bool plain_refused = false;
        try {
            list->bind_texture_array(0, pages);
        } catch (const std::runtime_error&) {
            plain_refused = true;
        }
        if (!expect(refused, "bind_texture_array without a pipeline throws") ||
            !expect(mismatch, "texture_array with the plain program is refused") ||
            !expect(plain_refused, "bind_texture_array under a plain pipeline throws")) {
            return 1;
        }
    }

    const Outcome plain = render(*device, *target, *pipeline, *white, *first, *second, nullptr);
    const Outcome array =
        render(*device, *target, *pipeline, *white, *first, *second, array_pipeline.get());

    std::size_t red = 0;
    std::size_t green = 0;
    for (std::size_t index = 0; index + 3 < array.pixels.size(); index += 4) {
        red += array.pixels[index] == 255 && array.pixels[index + 1] == 0 &&
               array.pixels[index + 2] == 0;
        green += array.pixels[index] == 0 && array.pixels[index + 1] == 255 &&
                 array.pixels[index + 2] == 0;
    }
    const bool ok =
        expect(plain.draw_calls == 8, "the one-set path records one draw per texture switch") &&
        expect(array.draw_calls == 1, "the array path records one draw for the whole scene") &&
        expect(plain.pixels == array.pixels,
               "the array path is byte-identical to the one-set path") &&
        expect(red == 256 && green == 256,
               "each page paints exactly its own colour over its four quads");
    if (!ok) {
        tessera::testing::err() << "texture_array_metal: failed (red=" << red << ", green=" << green << ")\n";
        return 1;
    }
    tessera::testing::out() << "texture_array_metal: ok (draws " << plain.draw_calls << " -> " << array.draw_calls
              << ")\n";
    return 0;
}
