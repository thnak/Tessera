// SPDX-License-Identifier: MIT
//
// Shared rendering for the draw-3D Vulkan tests (ADR-099 slice 3): uploads a scene's buffers,
// records its indexed draws into a fresh depth target and reads the pixels back. Both the
// capability/validation runner and the golden comparator render through here, so a scene is
// drawn identically in both.

#pragma once

#include "draw3d_scenes.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/draw3d_probe_pipeline.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::tests::gpu::draw3d {

namespace rhi = tessera::rendering::rhi;

// The probe pipeline both runners draw with: depth test+write (Less), back-face culling, CCW
// front, triangles. `sample_count` must match the target it draws into.
[[nodiscard]] inline rhi::PipelineDesc probe_pipeline_desc(std::uint32_t sample_count) {
    rhi::PipelineDesc desc = tessera::rendering::vulkan::draw3d_probe_pipeline_desc(
        rhi::TextureFormat::R8G8B8A8Unorm, sample_count);
    desc.depth = rhi::DepthState{true, true, rhi::CompareOp::Less};
    desc.cull = rhi::CullMode::Back;
    desc.front_face = rhi::FrontFace::CounterClockwise;
    desc.topology = rhi::PrimitiveTopology::TriangleList;
    return desc;
}

// A render target descriptor for a `size`x`size` depth target with an opaque black clear.
[[nodiscard]] inline rhi::RenderTargetDesc scene_target_desc(std::uint32_t sample_count,
                                                             std::uint32_t size,
                                                             float depth_clear = 1.0F) {
    rhi::RenderTargetDesc desc;
    desc.extent = {size, size};
    desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.clear_color = rhi::rgba8(0, 0, 0, 255);
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    desc.sample_count = sample_count;
    desc.depth_attachment = true;
    desc.depth_clear = depth_clear;
    return desc;
}

struct UploadedScene {
    std::unique_ptr<rhi::Buffer> vertices;
    std::unique_ptr<rhi::Buffer> indices;
    std::uint32_t index_count = 0;
};

// Uploads one scene's vertex/index buffers (UInt32 indices).
[[nodiscard]] inline UploadedScene upload_scene(rhi::Device& device, const Scene& scene) {
    UploadedScene uploaded;
    uploaded.vertices = device.create_buffer(
        {scene.vertices.size() * sizeof(ProbeVertex), rhi::BufferUsage::Vertex});
    uploaded.vertices->write(scene.vertices.data(),
                             scene.vertices.size() * sizeof(ProbeVertex));
    uploaded.indices = device.create_buffer(
        {scene.indices.size() * sizeof(std::uint32_t), rhi::BufferUsage::Index});
    uploaded.indices->write(scene.indices.data(),
                            scene.indices.size() * sizeof(std::uint32_t));
    uploaded.index_count = static_cast<std::uint32_t>(scene.indices.size());
    return uploaded;
}

// Renders `scenes` (in order) into a fresh depth target and returns the resolved RGBA pixels.
// `size` is the square target extent; the probe pipeline is created for `sample_count`.
[[nodiscard]] inline std::vector<std::uint8_t> render_scenes(
    rhi::Device& device, const std::vector<const Scene*>& scenes, std::uint32_t sample_count,
    std::uint32_t size) {
    const rhi::RenderTargetDesc target_desc = scene_target_desc(sample_count, size);
    const auto target = device.create_render_target(target_desc);
    const auto pipeline = device.create_pipeline(probe_pipeline_desc(sample_count));
    const std::size_t pixels = static_cast<std::size_t>(size) * size * 4U;
    const auto readback = device.create_buffer({pixels, rhi::BufferUsage::Readback});

    std::vector<UploadedScene> uploads;
    uploads.reserve(scenes.size());
    for (const Scene* scene : scenes) {
        uploads.push_back(upload_scene(device, *scene));
    }

    const auto commands = device.create_command_list();
    commands->begin_render_pass(*target, target_desc);
    commands->bind_pipeline(*pipeline);
    commands->set_viewport(rhi::Viewport{0.0F, 0.0F, static_cast<float>(size),
                                         static_cast<float>(size), 0.0F, 1.0F});
    commands->set_scissor(rhi::Scissor{0, 0, size, size});
    const Mat4 view_projection = scene_view_projection();
    commands->push_constants(view_projection.m.data(),
                             static_cast<std::uint32_t>(sizeof(view_projection.m)));
    for (const UploadedScene& uploaded : uploads) {
        commands->bind_vertex_buffer(*uploaded.vertices);
        commands->bind_index_buffer(*uploaded.indices, rhi::IndexType::UInt32);
        commands->draw_indexed(uploaded.index_count);
    }
    commands->end_render_pass();
    commands->copy_target_to_buffer(*target, *readback);
    commands->submit();

    std::vector<std::uint8_t> out(pixels);
    readback->read(out.data(), out.size());
    return out;
}

} // namespace tessera::tests::gpu::draw3d
