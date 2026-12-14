// SPDX-License-Identifier: MIT
//
// Draw 3D on a real Vulkan device (RHI 1.28, ADR-099 slice 3): the capability derivation, the
// slice-2 contract enforced by a real backend (capability refusals are runtime_error, malformed
// requests invalid_argument, exactly as null_draw3d.cpp pins them), and the depth accounting.
// Pixel-level proof (cube, depth order, MSAA) lives in draw3d_golden_tests.cpp; this runner
// proves the device answers honestly and refuses correctly. Skips (exit 0, "skipped") without a
// Vulkan device, like the other GPU suites.

#include "draw3d_render_support.hpp"
#include "draw3d_scenes.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <exception>
#include <stdexcept>

namespace {

namespace rhi = tessera::rendering::rhi;
namespace scenes = tessera::tests::gpu::draw3d;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "draw3d_vulkan: " << message << "\n";
        ++failures;
    }
    return condition;
}

template<typename F> bool throws_invalid(F&& fn) {
    try {
        fn();
    } catch (const std::invalid_argument&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

template<typename F> bool throws_runtime(F&& fn) {
    try {
        fn();
    } catch (const std::runtime_error&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

rhi::RenderTargetDesc depth_desc(std::uint32_t samples, float depth_clear = 1.0F) {
    rhi::RenderTargetDesc desc;
    desc.extent = {64, 64};
    desc.sample_count = samples;
    desc.depth_attachment = true;
    desc.depth_clear = depth_clear;
    return desc;
}

} // namespace

int main() {
    std::unique_ptr<rhi::Device> device;
    try {
        rhi::DeviceDesc device_desc;
        device_desc.backend = rhi::Backend::Vulkan;
        device_desc.validation = true;
        device = tessera::rendering::vulkan::create_vulkan_device(device_desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "draw3d_vulkan: skipped (no Vulkan device: " << error.what()
                                << ")\n";
        return 0;
    }

    // --- Capability: probed from the physical device, never the backend name -------------------
    const rhi::Draw3dCapabilities caps = device->draw3d_capabilities();
    expect(caps.depth_attachment, "the device must report depth_attachment");
    expect(caps.indexed_draw, "the device must report indexed_draw");
    expect(caps.uint32_indices, "the device must report uint32_indices");
    expect(caps.depth_with_msaa4, "the device must report depth_with_msaa4");
    if (failures != 0) {
        tessera::testing::err() << "draw3d_vulkan: capability derivation mismatch\n";
        return 1;
    }

    // --- Rule 1/5 creation validation: malformed is invalid_argument, before support ------------
    expect(throws_invalid(
               [&] { (void)device->create_render_target(depth_desc(1, 1.5F)); }),
           "depth_clear outside [0, 1] must be invalid_argument");
    rhi::RenderTargetDesc bad_format = depth_desc(1);
    bad_format.format = rhi::TextureFormat::Depth32Float;
    expect(throws_invalid([&] { (void)device->create_render_target(bad_format); }),
           "Depth32Float as the color format must be invalid_argument");
    rhi::TextureDesc bad_texture;
    bad_texture.extent = {8, 8};
    bad_texture.format = rhi::TextureFormat::Depth32Float;
    expect(throws_invalid([&] { (void)device->create_texture(bad_texture); }),
           "Depth32Float as a texture must be invalid_argument");

    // --- The depth target exists and says so -----------------------------------------------------
    const auto target = device->create_render_target(depth_desc(1));
    expect(target != nullptr && target->has_depth() && target->sample_count() == 1,
           "the depth target must report has_depth and sample_count 1");
    const auto plain = device->create_render_target(rhi::RenderTargetDesc{{64, 64}});
    expect(plain != nullptr && !plain->has_depth(), "a default target must not report depth");

    // --- Accounting: the depth image is charged like the color images (RenderTarget) ------------
    const std::uint64_t kColorBytes = 64ULL * 64ULL * 4ULL;
    const rhi::DeviceMemoryStats before = device->memory_statistics();
    {
        const auto depth_target = device->create_render_target(depth_desc(1));
        const rhi::DeviceMemoryStats during = device->memory_statistics();
        const std::size_t render_target_index =
            static_cast<std::size_t>(rhi::MemoryCategory::RenderTarget);
        expect(before.categories[render_target_index].live_bytes + 2 * kColorBytes ==
                   during.categories[render_target_index].live_bytes,
               "a depth target must charge color + depth bytes under RenderTarget");
        expect(before.image_bytes + 2 * kColorBytes == during.image_bytes,
               "a depth target must charge color + depth bytes as image bytes");
        expect(depth_target->has_depth(), "the accounting target must own depth");
    }
    const rhi::DeviceMemoryStats after = device->memory_statistics();
    expect(after.image_bytes == before.image_bytes,
           "destroying a depth target must release its image bytes");

    // --- Rule 2/3/4 at the command list: the null backend's rules, on a real device --------------
    const scenes::Scene cube = scenes::make_cube();
    const scenes::UploadedScene uploaded = scenes::upload_scene(*device, cube);
    const auto depth_pipeline = device->create_pipeline(scenes::probe_pipeline_desc(1));
    const auto commands = device->create_command_list();

    // Depth pipeline into a depthless pass: invalid_argument (rule 2), never a driver error.
    // The pass is fully recorded (viewport/scissor/push constants) because validation runs on the
    // recorded draws that do happen - the rejected draw records nothing, but the ones after it
    // still need the dynamic state the probe pipeline declares.
    const auto record_probe_state = [&] {
        commands->set_viewport(rhi::Viewport{0.0F, 0.0F, 64.0F, 64.0F, 0.0F, 1.0F});
        commands->set_scissor(rhi::Scissor{0, 0, 64, 64});
        const scenes::Mat4 identity = scenes::Mat4::identity();
        commands->push_constants(identity.m.data(),
                                 static_cast<std::uint32_t>(sizeof(identity.m)));
    };
    rhi::RenderTargetDesc plain_desc;
    plain_desc.extent = {64, 64};
    commands->begin_render_pass(*plain, plain_desc);
    commands->bind_pipeline(*depth_pipeline);
    record_probe_state();
    commands->bind_vertex_buffer(*uploaded.vertices);
    commands->bind_index_buffer(*uploaded.indices, rhi::IndexType::UInt32);
    expect(throws_invalid([&] { commands->draw_indexed(6); }),
           "a depth pipeline into a depthless pass must be invalid_argument");
    commands->end_render_pass();

    // Rule 3: bounds, usage and the vertex-offset floor.
    const rhi::RenderTargetDesc depth1 = depth_desc(1);
    commands->begin_render_pass(*target, depth1);
    commands->bind_pipeline(*depth_pipeline);
    record_probe_state();
    commands->bind_vertex_buffer(*uploaded.vertices);
    commands->bind_index_buffer(*uploaded.indices, rhi::IndexType::UInt32);
    expect(throws_invalid([&] { commands->draw_indexed(6, 100); }),
           "first_index + index_count past the buffer must be invalid_argument");
    commands->end_render_pass();

    const auto vertex_buffer =
        device->create_buffer(rhi::BufferDesc{64, rhi::BufferUsage::Vertex});
    expect(throws_invalid(
               [&] { commands->bind_index_buffer(*vertex_buffer, rhi::IndexType::UInt32); }),
           "a non-Index buffer must be invalid_argument");
    const auto short_buffer = device->create_buffer(rhi::BufferDesc{10, rhi::BufferUsage::Index});
    expect(throws_invalid(
               [&] { commands->bind_index_buffer(*short_buffer, rhi::IndexType::UInt32); }),
           "an index buffer not a multiple of the index size must be invalid_argument");

    // Rule 5 pass half: Load is not valid for depth (the null backend's rule, on Vulkan too).
    rhi::RenderTargetDesc load_depth = depth1;
    load_depth.load_op = rhi::LoadOp::Load;
    expect(throws_invalid([&] { commands->begin_render_pass(*target, load_depth); }),
           "LoadOp::Load on a depth target must be invalid_argument");

    // Rule 4: LineList needs an even count (indexed only, like the null backend).
    rhi::PipelineDesc line_desc = scenes::probe_pipeline_desc(1);
    line_desc.topology = rhi::PrimitiveTopology::LineList;
    const auto lines = device->create_pipeline(line_desc);
    commands->begin_render_pass(*target, depth1);
    commands->bind_pipeline(*lines);
    record_probe_state();
    commands->bind_vertex_buffer(*uploaded.vertices);
    commands->bind_index_buffer(*uploaded.indices, rhi::IndexType::UInt32);
    expect(throws_invalid([&] { commands->draw_indexed(3); }),
           "an odd LineList count must be invalid_argument");
    commands->draw_indexed(4);
    commands->end_render_pass();
    commands->submit();

    expect(tessera::rendering::vulkan::validation_message_count() == 0,
           "the run produced no validation messages");
    if (failures != 0) {
        tessera::testing::err() << "draw3d_vulkan: failed\n";
        return 1;
    }
    tessera::testing::out() << "draw3d_vulkan: ok\n";
    return 0;
}
