// SPDX-License-Identifier: MIT
//
// Slice 3 of the Direct3D 11 backend (ADR-150): the batched 2D pipeline through the cross-compiled
// DXBC table - solid and textured draws, sampling a rendered target, and the pipeline's refusals.
// Skips when there is no D3D11 device or the build has no DXBC (TESSERA_SHADER_CROSS off).

#include "d3d11_test_support.hpp"
#include "tessera/rendering/gpu/clip_records.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"
#include "tessera/rendering/rhi/texture_region.hpp"

#include <array>
#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {

using namespace d3d11_test;

rhi::PipelineDesc batched2d_desc() {
    rhi::PipelineDesc desc;
    desc.shader_id = gpu::kBatched2dShaderId;
    desc.vertex_layout.stride = gpu::kVertex2DStride;
    desc.vertex_layout.attributes = gpu::kVertex2DAttributes;
    desc.vertex_layout.attribute_count = gpu::kVertex2DAttributeCount;
    desc.blend = rhi::BlendMode::Alpha;
    desc.push_constant_size = sizeof(gpu::Batched2DPushConstants);
    desc.storage_buffer = true;
    return desc;
}

// Two triangles covering [x0, x1] x [y0, y1], mode 0 (solid) or 2 (textured, uv 0..1).
std::array<gpu::Vertex2D, 6> quad(float x0, float y0, float x1, float y1, std::uint32_t color,
                                  float mode) {
    std::array<gpu::Vertex2D, 6> vertices{};
    const float xs[6] = {x0, x1, x0, x1, x1, x0};
    const float ys[6] = {y0, y0, y1, y0, y1, y1};
    for (std::size_t i = 0; i < 6; ++i) {
        vertices[i].x = xs[i];
        vertices[i].y = ys[i];
        vertices[i].u = xs[i] == x0 ? 0.0f : 1.0f;
        vertices[i].v = ys[i] == y0 ? 0.0f : 1.0f;
        vertices[i].color = color;
        vertices[i].mode = mode;
    }
    return vertices;
}

void draw_quad(rhi::Device& device, rhi::RenderTarget& target, rhi::Pipeline& pipeline,
               const std::array<gpu::Vertex2D, 6>& vertices, const rhi::Texture& texture,
               rhi::Color clear) {
    const rhi::Extent2D extent = target.extent();
    auto vertex_buffer =
        device.create_buffer({sizeof(gpu::Vertex2D) * vertices.size(), rhi::BufferUsage::Vertex});
    vertex_buffer->write(vertices.data(), sizeof(gpu::Vertex2D) * vertices.size());
    constexpr std::size_t kClipBytes = gpu::clip::buffer_bytes(
        gpu::clip::kMaxClipRecords, gpu::clip::kMaxClipSets, gpu::clip::kMaxClipVertices);
    auto clip = device.create_buffer({kClipBytes, rhi::BufferUsage::Storage});
    const std::vector<std::uint8_t> zeros(kClipBytes);
    clip->write(zeros.data(), zeros.size());

    gpu::Batched2DPushConstants constants;
    constants.viewport_width = static_cast<float>(extent.width);
    constants.viewport_height = static_cast<float>(extent.height);

    rhi::RenderTargetDesc pass_desc;
    pass_desc.extent = extent;
    pass_desc.clear_color = clear;
    pass_desc.sample_count = target.sample_count();
    auto list = device.create_command_list();
    list->begin_render_pass(target, pass_desc);
    list->bind_pipeline(pipeline);
    list->bind_texture(0, texture);
    list->bind_storage_buffer(1, *clip);
    list->bind_vertex_buffer(*vertex_buffer);
    list->push_constants(&constants, sizeof(constants));
    list->draw(6, 0);
    list->end_render_pass();
    list->submit();
}

std::array<std::uint8_t, 4> pixel_at(const std::vector<std::uint8_t>& image, std::uint32_t width,
                                     std::uint32_t x, std::uint32_t y) {
    const std::size_t i = (static_cast<std::size_t>(y) * width + x) * 4;
    return {image[i], image[i + 1], image[i + 2], image[i + 3]};
}

bool near_pixel(std::array<std::uint8_t, 4> a, std::array<std::uint8_t, 4> b, int tolerance) {
    for (std::size_t c = 0; c < 4; ++c) {
        const int d = static_cast<int>(a[c]) - static_cast<int>(b[c]);
        if (d > tolerance || d < -tolerance) {
            return false;
        }
    }
    return true;
}

void test_draw(rhi::Device& device) {
    if (d3d11::d3d11_shader_ids().empty()) {
        std::cout << "d3d11_backend: skip draw (no DXBC; configure TESSERA_SHADER_CROSS=ON)\n";
        return;
    }
    expect(throws<std::runtime_error>([&] {
               rhi::PipelineDesc unknown = batched2d_desc();
               unknown.shader_id = "no_such_shader";
               device.create_pipeline(unknown);
           }),
           "an unknown shader id is refused");
    auto pipeline = device.create_pipeline(batched2d_desc());
    expect(pipeline->declares_storage_buffer(), "the pipeline reports its storage buffer");

    // White texture, red quad over the left half of a 32x32 target: mode 0 is a solid fill.
    const std::array<std::uint8_t, 4> white_pixel = {255, 255, 255, 255};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.pixels = white_pixel.data();
    auto white = device.create_texture(white_desc);

    rhi::RenderTargetDesc target_desc;
    target_desc.extent = {32, 32};
    auto target = device.create_render_target(target_desc);
    draw_quad(device, *target, *pipeline, quad(0, 0, 16, 32, 0xFF0000FFu, 0.0f), *white,
              {0, 0, 0, 1});
    const std::vector<std::uint8_t> image = read_target(device, *target);
    expect(near_pixel(pixel_at(image, 32, 4, 16), {255, 0, 0, 255}, 2), "the quad is red");
    expect(near_pixel(pixel_at(image, 32, 28, 16), {0, 0, 0, 255}, 2),
           "outside the quad is the clear colour");

    // A textured quad samples the bound texture (mode 2).
    const std::array<std::uint8_t, 4> green_pixel = {0, 255, 0, 255};
    rhi::TextureDesc green_desc = white_desc;
    green_desc.pixels = green_pixel.data();
    auto green = device.create_texture(green_desc);
    draw_quad(device, *target, *pipeline, quad(8, 8, 24, 24, 0xFFFFFFFFu, 2.0f), *green,
              {0, 0, 0, 1});
    const std::vector<std::uint8_t> textured = read_target(device, *target);
    expect(near_pixel(pixel_at(textured, 32, 16, 16), {0, 255, 0, 255}, 2),
           "a textured quad shows the texture");

    // 4x MSAA: a vertical edge on a pixel boundary resolves to exact colours.
    {
        rhi::PipelineDesc msaa_desc = batched2d_desc();
        msaa_desc.sample_count = 4;
        auto msaa_pipeline = device.create_pipeline(msaa_desc);
        rhi::RenderTargetDesc msaa_target_desc;
        msaa_target_desc.extent = {32, 32};
        msaa_target_desc.sample_count = 4;
        auto msaa_target = device.create_render_target(msaa_target_desc);
        draw_quad(device, *msaa_target, *msaa_pipeline, quad(0, 0, 16, 32, 0xFF0000FFu, 0.0f),
                  *white, {0, 0, 0, 1});
        const std::vector<std::uint8_t> msaa_image = read_target(device, *msaa_target);
        expect(near_pixel(pixel_at(msaa_image, 32, 4, 16), {255, 0, 0, 255}, 2) &&
                   near_pixel(pixel_at(msaa_image, 32, 28, 16), {0, 0, 0, 255}, 2),
               "a 4x target resolves the drawn quad");
        auto mismatch_list = device.create_command_list();
        rhi::RenderTargetDesc one;
        one.extent = {32, 32};
        auto single = device.create_render_target(one);
        mismatch_list->begin_render_pass(*single, one);
        expect(throws<std::invalid_argument>([&] { mismatch_list->bind_pipeline(*msaa_pipeline); }),
               "a pipeline of another sample count is refused inside a pass");
        mismatch_list->end_render_pass();
    }

    // blit_target stretches the source over the destination (nearest keeps hard edges).
    {
        rhi::RenderTargetDesc big_desc;
        big_desc.extent = {64, 64};
        auto big = device.create_render_target(big_desc);
        auto blit = device.create_command_list();
        blit->blit_target(*target, *big, rhi::Filter::Nearest);
        blit->submit();
        const std::vector<std::uint8_t> blitted = read_target(device, *big);
        // The source holds a green square over 8..24 on black; doubled, it covers 16..48.
        expect(near_pixel(pixel_at(blitted, 64, 32, 32), {0, 255, 0, 255}, 2) &&
                   near_pixel(pixel_at(blitted, 64, 4, 4), {0, 0, 0, 255}, 2) &&
                   near_pixel(pixel_at(blitted, 64, 60, 60), {0, 0, 0, 255}, 2),
               "a blit stretches the source over the whole destination");
        rhi::RenderTargetDesc no_content_desc;
        no_content_desc.extent = {8, 8};
        auto empty = device.create_render_target(no_content_desc);
        expect(throws<std::invalid_argument>(
                   [&] { blit->blit_target(*empty, *big, rhi::Filter::Linear); }),
               "a blit from a target without content is refused");
    }

    // The LCD program: per-channel coverage through dual-source blending. Full coverage over the
    // quad paints it solid; outside the quad the clear colour stays.
    if (device.supports_dual_source_blend()) {
        rhi::PipelineDesc lcd_desc = batched2d_desc();
        lcd_desc.shader_id = gpu::kBatched2dLcdShaderId;
        lcd_desc.blend = rhi::BlendMode::DualSource;
        auto lcd = device.create_pipeline(lcd_desc);
        rhi::RenderTargetDesc lcd_target_desc;
        lcd_target_desc.extent = {32, 32};
        auto lcd_target = device.create_render_target(lcd_target_desc);
        draw_quad(device, *lcd_target, *lcd, quad(0, 0, 16, 32, 0xFF0000FFu, 0.0f), *white,
                  {0, 0, 1, 1});
        const std::vector<std::uint8_t> lcd_image = read_target(device, *lcd_target);
        expect(near_pixel(pixel_at(lcd_image, 32, 4, 16), {255, 0, 0, 255}, 3) &&
                   near_pixel(pixel_at(lcd_image, 32, 28, 16), {0, 0, 255, 255}, 3),
               "the dual-source LCD pipeline paints a covered quad over the clear colour");
    }

    // A target drawn into can be sampled by a later pass.
    rhi::RenderTargetDesc second_desc;
    second_desc.extent = {32, 32};
    auto second = device.create_render_target(second_desc);
    std::array<gpu::Vertex2D, 6> full = quad(0, 0, 32, 32, 0xFFFFFFFFu, 2.0f);
    rhi::RenderTargetDesc pass_desc;
    pass_desc.extent = second_desc.extent;
    auto list = device.create_command_list();
    list->bind_pipeline(*pipeline);
    list->bind_sampled_target(0, *target);
    list->begin_render_pass(*second, pass_desc);
    auto vertices = device.create_buffer({sizeof(full), rhi::BufferUsage::Vertex});
    vertices->write(full.data(), sizeof(full));
    constexpr std::size_t kClipBytes = gpu::clip::buffer_bytes(
        gpu::clip::kMaxClipRecords, gpu::clip::kMaxClipSets, gpu::clip::kMaxClipVertices);
    auto clip = device.create_buffer({kClipBytes, rhi::BufferUsage::Storage});
    const std::vector<std::uint8_t> zeros(kClipBytes);
    clip->write(zeros.data(), zeros.size());
    list->bind_storage_buffer(1, *clip);
    list->bind_vertex_buffer(*vertices);
    gpu::Batched2DPushConstants constants;
    constants.viewport_width = 32;
    constants.viewport_height = 32;
    list->push_constants(&constants, sizeof(constants));
    list->draw(6, 0);
    list->end_render_pass();
    list->submit();
    const std::vector<std::uint8_t> sampled = read_target(device, *second);
    expect(near_pixel(pixel_at(sampled, 32, 16, 16), {0, 255, 0, 255}, 3) &&
               near_pixel(pixel_at(sampled, 32, 2, 2), {0, 0, 0, 255}, 3),
           "a rendered target is sampled by a later pass");
}

} // namespace

int main() {
    auto device = open_device_or_skip();
    if (device == nullptr) {
        return 0;
    }
    try {
        test_draw(*device);
    } catch (const std::exception& error) {
        tessera::testing::err() << "d3d11_draw: uncaught exception: " << error.what() << "\n";
        return 1;
    }
    if (failures != 0) {
        tessera::testing::err() << "d3d11_draw: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "d3d11_draw: ok\n";
    return 0;
}
