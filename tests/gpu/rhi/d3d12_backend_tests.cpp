// SPDX-License-Identifier: MIT
//
// Pixel and layout checks of the Direct3D 12 backend that the conformance suite does not make: a 4x
// target resolved and read back, a readback whose rows are not 256-byte aligned (the backend must
// hand back tightly packed bytes), a region copy between targets, and a texture upload rendered
// through the real batched2d program. Needs a D3D12 device (WARP counts); without one it prints a
// skip line and exits 0.

#include "tessera/rendering/d3d12/d3d12_device.hpp"
#include "tessera/rendering/gpu/clip_records.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace tessera::rendering;

int failures = 0;

void expect(bool condition, const std::string& what) {
    if (!condition) {
        tessera::testing::err() << "d3d12_backend: FAIL " << what << "\n";
        ++failures;
    }
}

// The fragment shader reads the clip-set table at a fixed offset past the records, so the bound
// buffer must have the renderer's full size even when no clip is active. A smaller one is an
// out-of-bounds root-descriptor read, which AMD drivers turn into a GPU hang.
constexpr std::size_t kClipBufferBytes = gpu::clip::buffer_bytes(
    gpu::clip::kMaxClipRecords, gpu::clip::kMaxClipSets, gpu::clip::kMaxClipVertices);

std::unique_ptr<rhi::Buffer> zero_clip_buffer(rhi::Device& device) {
    auto buffer = device.create_buffer({kClipBufferBytes, rhi::BufferUsage::Storage});
    const std::vector<std::uint8_t> zeros(kClipBufferBytes);
    buffer->write(zeros.data(), zeros.size());
    return buffer;
}

struct Pixel {
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
    std::uint8_t a;
};

Pixel at(const std::vector<std::uint8_t>& image, std::uint32_t width, std::uint32_t x,
         std::uint32_t y) {
    const std::size_t index = (static_cast<std::size_t>(y) * width + x) * 4;
    return {image[index], image[index + 1], image[index + 2], image[index + 3]};
}

bool near(Pixel a, Pixel b, int tolerance) {
    const auto close = [&](std::uint8_t x, std::uint8_t y) {
        return (x > y ? x - y : y - x) <= tolerance;
    };
    return close(a.r, b.r) && close(a.g, b.g) && close(a.b, b.b) && close(a.a, b.a);
}

std::vector<std::uint8_t> read_back(rhi::Device& device, rhi::RenderTarget& target) {
    const rhi::Extent2D extent = target.extent();
    const std::size_t bytes = static_cast<std::size_t>(extent.width) * extent.height * 4;
    auto buffer = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto list = device.create_command_list();
    list->copy_target_to_buffer(target, *buffer);
    list->submit();
    std::vector<std::uint8_t> image(bytes);
    buffer->read(image.data(), bytes);
    return image;
}

rhi::RenderTargetDesc target_desc(rhi::Extent2D extent, rhi::Color clear, std::uint32_t samples) {
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    desc.clear_color = clear;
    desc.sample_count = samples;
    return desc;
}

void clear_target(rhi::Device& device, rhi::RenderTarget& target, rhi::Color color) {
    auto list = device.create_command_list();
    list->begin_render_pass(target, target_desc(target.extent(), color, target.sample_count()));
    list->end_render_pass();
    list->submit();
}

rhi::PipelineDesc batched2d_desc(std::uint32_t samples) {
    rhi::PipelineDesc desc;
    desc.shader_id = gpu::kBatched2dShaderId;
    desc.vertex_layout.stride = gpu::kVertex2DStride;
    desc.vertex_layout.attributes = gpu::kVertex2DAttributes;
    desc.vertex_layout.attribute_count = gpu::kVertex2DAttributeCount;
    desc.color_format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.blend = rhi::BlendMode::Alpha;
    desc.push_constant_size = sizeof(gpu::Batched2DPushConstants);
    desc.sample_count = samples;
    desc.storage_buffer = true;
    return desc;
}

// Two triangles covering [x0, x1] x [y0, y1], mode 0 (solid) or 2 (textured, uv 0..1).
std::array<gpu::Vertex2D, 6> quad(float x0, float y0, float x1, float y1, std::uint32_t color,
                                  float mode) {
    std::array<gpu::Vertex2D, 6> vertices{};
    const float xs[6] = {x0, x1, x0, x1, x1, x0};
    const float ys[6] = {y0, y0, y1, y0, y1, y1};
    for (std::size_t index = 0; index < 6; ++index) {
        vertices[index].x = xs[index];
        vertices[index].y = ys[index];
        vertices[index].u = xs[index] == x0 ? 0.0f : 1.0f;
        vertices[index].v = ys[index] == y0 ? 0.0f : 1.0f;
        vertices[index].color = color;
        vertices[index].mode = mode;
    }
    return vertices;
}

// Draws the vertices into target with the batched2d program and a zero clip-record buffer.
void draw_quad(rhi::Device& device, rhi::RenderTarget& target, rhi::Pipeline& pipeline,
               const std::array<gpu::Vertex2D, 6>& vertices, const rhi::Texture& texture,
               rhi::Color clear) {
    const rhi::Extent2D extent = target.extent();
    auto vertex_buffer =
        device.create_buffer({sizeof(gpu::Vertex2D) * vertices.size(), rhi::BufferUsage::Vertex});
    vertex_buffer->write(vertices.data(), sizeof(gpu::Vertex2D) * vertices.size());
    auto clip_buffer = zero_clip_buffer(device);

    gpu::Batched2DPushConstants constants;
    constants.viewport_width = static_cast<float>(extent.width);
    constants.viewport_height = static_cast<float>(extent.height);

    auto list = device.create_command_list();
    list->begin_render_pass(target, target_desc(extent, clear, target.sample_count()));
    list->bind_pipeline(pipeline);
    list->bind_texture(0, texture);
    list->bind_storage_buffer(1, *clip_buffer);
    list->bind_vertex_buffer(*vertex_buffer);
    list->push_constants(&constants, sizeof(constants));
    list->draw(6);
    list->end_render_pass();
    list->submit();
}

std::unique_ptr<rhi::Texture> white_texture(rhi::Device& device) {
    const std::array<std::uint8_t, 4> white = {255, 255, 255, 255};
    rhi::TextureDesc desc;
    desc.extent = {1, 1};
    desc.pixels = white.data();
    desc.row_pitch = 4;
    return device.create_texture(desc);
}

void multisample_resolve(rhi::Device& device) {
    if (!device.supports_sample_count(rhi::TextureFormat::R8G8B8A8Unorm, 4)) {
        tessera::testing::out() << "d3d12_backend: skip multisample (4x unsupported)\n";
        return;
    }
    const rhi::Extent2D extent{32, 32};
    auto target = device.create_render_target(target_desc(extent, {0, 0, 0, 1}, 4));
    auto pipeline = device.create_pipeline(batched2d_desc(4));
    auto white = white_texture(device);
    // Opaque red over the left half; the vertical edge sits on a pixel boundary, so it is exact.
    draw_quad(device, *target, *pipeline, quad(0, 0, 16, 32, 0xFF0000FFu, 0.0f), *white,
              {0, 0, 0, 1});
    const auto image = read_back(device, *target);
    expect(near(at(image, 32, 4, 16), {255, 0, 0, 255}, 2), "4x target: left half is red");
    expect(near(at(image, 32, 28, 16), {0, 0, 0, 255}, 2), "4x target: right half is the clear");
}

void unaligned_readback(rhi::Device& device) {
    // 50 px * 4 bytes = 200 bytes per row: not a multiple of 256, so the copy goes through the
    // aligned scratch buffer and must come back tightly packed.
    const rhi::Extent2D extent{50, 30};
    auto target = device.create_render_target(target_desc(extent, {0.0f, 1.0f, 0.0f, 1.0f}, 1));
    clear_target(device, *target, {0.0f, 1.0f, 0.0f, 1.0f});
    const auto image = read_back(device, *target);
    bool all_green = image.size() == 50u * 30u * 4u;
    for (std::size_t index = 0; all_green && index + 3 < image.size(); index += 4) {
        all_green = image[index] == 0 && image[index + 1] == 255 && image[index + 2] == 0 &&
                    image[index + 3] == 255;
    }
    expect(all_green, "unaligned readback: every pixel of a 50x30 target is the clear colour");
}

void region_copy(rhi::Device& device) {
    const rhi::Extent2D extent{40, 40};
    auto source = device.create_render_target(target_desc(extent, {1, 0, 0, 1}, 1));
    auto destination = device.create_render_target(target_desc(extent, {0, 0, 1, 1}, 1));
    clear_target(device, *source, {1, 0, 0, 1});
    clear_target(device, *destination, {0, 0, 1, 1});
    auto list = device.create_command_list();
    list->copy_target_region(*source, rhi::Scissor{10, 10, 8, 8}, *destination,
                             rhi::Offset2D{2, 3});
    list->submit();
    const auto image = read_back(device, *destination);
    expect(near(at(image, 40, 2, 3), {255, 0, 0, 255}, 1), "region copy: first copied texel");
    expect(near(at(image, 40, 9, 10), {255, 0, 0, 255}, 1), "region copy: last copied texel");
    expect(near(at(image, 40, 10, 11), {0, 0, 255, 255}, 1), "region copy: outside stays blue");
    expect(near(at(image, 40, 1, 3), {0, 0, 255, 255}, 1), "region copy: left of the region");
}

void textured_quad(rhi::Device& device) {
    // A 2x2 texture, nearest-filtered, stretched over the whole target: each quadrant one texel.
    const std::array<std::uint8_t, 16> texels = {255, 0, 0,   255, 0,   255, 0, 255,
                                                 0,   0, 255, 255, 255, 255, 0, 255};
    rhi::TextureDesc desc;
    desc.extent = {2, 2};
    desc.pixels = texels.data();
    desc.row_pitch = 8;
    auto texture = device.create_texture(desc);
    const rhi::Extent2D extent{32, 32};
    auto target = device.create_render_target(target_desc(extent, {0, 0, 0, 1}, 1));
    auto pipeline = device.create_pipeline(batched2d_desc(1));
    draw_quad(device, *target, *pipeline, quad(0, 0, 32, 32, 0xFFFFFFFFu, 2.0f), *texture,
              {0, 0, 0, 1});
    const auto image = read_back(device, *target);
    expect(near(at(image, 32, 8, 8), {255, 0, 0, 255}, 2), "texture: top-left texel is red");
    expect(near(at(image, 32, 24, 8), {0, 255, 0, 255}, 2), "texture: top-right texel is green");
    expect(near(at(image, 32, 8, 24), {0, 0, 255, 255}, 2), "texture: bottom-left texel is blue");
    expect(near(at(image, 32, 24, 24), {255, 255, 0, 255}, 2),
           "texture: bottom-right texel is yellow");
}

void resource_churn(rhi::Device& device) {
    // Textures created and destroyed while earlier frames are in flight: the backend defers the
    // release until the queue has passed them, so this must neither crash nor corrupt the target.
    const rhi::Extent2D extent{32, 32};
    auto target = device.create_render_target(target_desc(extent, {0, 0, 0, 1}, 1));
    auto pipeline = device.create_pipeline(batched2d_desc(1));
    std::vector<std::unique_ptr<rhi::CommandList>> pending;
    auto clip_buffer = zero_clip_buffer(device);
    const auto vertices = quad(0, 0, 32, 32, 0xFFFFFFFFu, 2.0f);
    auto vertex_buffer =
        device.create_buffer({sizeof(gpu::Vertex2D) * vertices.size(), rhi::BufferUsage::Vertex});
    vertex_buffer->write(vertices.data(), sizeof(gpu::Vertex2D) * vertices.size());
    gpu::Batched2DPushConstants constants;
    constants.viewport_width = 32.0f;
    constants.viewport_height = 32.0f;
    for (int round = 0; round < 40; ++round) {
        const std::array<std::uint8_t, 4> color = {static_cast<std::uint8_t>(round * 6), 10, 20,
                                                   255};
        rhi::TextureDesc desc;
        desc.extent = {1, 1};
        desc.pixels = color.data();
        desc.row_pitch = 4;
        auto texture = device.create_texture(desc);
        auto list = device.create_command_list();
        list->begin_render_pass(*target, target_desc(extent, {0, 0, 0, 1}, 1));
        list->bind_pipeline(*pipeline);
        list->bind_texture(0, *texture);
        list->bind_storage_buffer(1, *clip_buffer);
        list->bind_vertex_buffer(*vertex_buffer);
        list->push_constants(&constants, sizeof(constants));
        list->draw(6);
        list->end_render_pass();
        list->submit_async();
        pending.push_back(std::move(list));
        // The texture dies here, while its list may still be executing.
    }
    for (const auto& list : pending) {
        expect(list->wait(10000), "churn: every submission completes");
    }
    const auto image = read_back(device, *target);
    {
        const Pixel got = at(image, 32, 16, 16);
        expect(near(got, {234, 10, 20, 255}, 3),
               "churn: last texture won (got " + std::to_string(got.r) + "," +
                   std::to_string(got.g) + "," + std::to_string(got.b) + "," +
                   std::to_string(got.a) + ")");
    }
}

} // namespace

int main() {
    std::unique_ptr<rhi::Device> device;
    try {
        rhi::DeviceDesc desc;
        desc.backend = rhi::Backend::D3D12;
        device = d3d12::create_d3d12_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "d3d12_backend: skipped (" << error.what() << ")\n";
        return 0;
    }
    // TESSERA_D3D12_TEST=<name> runs one check (a driver that hangs on one of them can then be
    // told apart); unset runs all.
    std::string only;
    {
        char* value = nullptr;
        std::size_t length = 0;
        if (_dupenv_s(&value, &length, "TESSERA_D3D12_TEST") == 0 && value != nullptr) {
            only = value;
            std::free(value);
        }
    }
    const auto wanted = [&](const char* name) { return only.empty() || only == name; };
    try {
        if (wanted("unaligned")) {
            unaligned_readback(*device);
        }
        if (wanted("region")) {
            region_copy(*device);
        }
        if (wanted("texture")) {
            textured_quad(*device);
        }
        if (wanted("multisample")) {
            multisample_resolve(*device);
        }
        if (wanted("churn")) {
            resource_churn(*device);
        }
    } catch (const std::exception& error) {
        tessera::testing::err() << "d3d12_backend: FAIL exception: " << error.what() << "\n";
        ++failures;
    }
    if (failures == 0) {
        tessera::testing::out() << "d3d12_backend: pass\n";
    }
    return failures == 0 ? 0 : 1;
}
