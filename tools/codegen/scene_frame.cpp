// SPDX-License-Identifier: MIT

#include "scene_frame.hpp"
#include "scene_frame_painter.hpp"
#include "scene_prepare.hpp"
#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/rendering/gpu/shader_ids.hpp"
#include "tessera/rendering/gpu/vertex2d.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::cli {

namespace gpu = tessera::rendering::gpu;
namespace paint = tessera::ui::paint;

rhi::Color scene_frame_clear_color() noexcept {
    // The canvas colour (`detail::frame_clear_color(false)` of src/app/window_internal.hpp): white,
    // as a browser's default canvas. A preview that cleared to anything else would differ from the
    // native window everywhere the stylesheet paints nothing, a fake parity failure.
    return rhi::rgba8(255, 255, 255);
}

rhi::PipelineDesc scene_frame_pipeline_desc(rhi::TextureFormat format, std::uint32_t sample_count) {
    rhi::PipelineDesc desc;
    desc.vertex_layout.stride = gpu::kVertex2DStride;
    desc.vertex_layout.attributes = gpu::kVertex2DAttributes;
    desc.vertex_layout.attribute_count = gpu::kVertex2DAttributeCount;
    desc.color_format = format;
    desc.sample_count = sample_count;
    desc.blend = rhi::BlendMode::Alpha;
    // The same push-constant range and descriptor-set layout the Vulkan batched2d pipeline uses, so
    // a preview frame and a window frame record the same commands. Since ADR-068 slice 3 the block
    // is 16 bytes and the clip records live in a storage buffer, and the range is widened to the
    // glass block's size so the two pipelines the renderer interleaves share one layout.
    desc.push_constant_size = static_cast<std::uint32_t>(
        std::max(sizeof(gpu::Batched2DPushConstants), sizeof(gpu::GlassPushConstants)));
    desc.storage_buffer = true;
    // ADR-049: the logical name, not SPIR-V. Vulkan resolves it to its compiled program and WebGPU
    // to the embedded WGSL twin, so one description serves both lanes. The SPIR-V fields stay empty
    // on purpose: this description must be creatable by a backend with no GLSL output at all.
    desc.shader_id = gpu::kBatched2dShaderId;
    return desc;
}

SceneFrameResult scene_frame_paint_tree(const ui::Node& root,
                                        const ui::style::CompiledStyleSheet& sheet,
                                        rhi::Device& device, rhi::RenderTarget& target,
                                        const rhi::RenderTargetDesc& desc,
                                        const rhi::PipelineDesc& pipeline, PreviewTextStack* text,
                                        float device_scale, const paint::PaintView* view) {
    SceneFramePainter painter(device);
    std::unique_ptr<rhi::CommandList> commands = device.create_command_list();
    if (commands == nullptr) {
        SceneFrameResult failed;
        failed.error = "scene_frame_paint: the device could not create the frame's objects";
        return failed;
    }
    SceneFrameResult result =
        painter.record(*commands, root, sheet, target, desc, pipeline, text, device_scale, view);
    if (!result.error.empty()) {
        return result;
    }
    try {
        // `submit()` blocks, which is correct natively and forbidden in a browser; the WebGPU
        // backend throws there by design, so the async path is the host's choice, not this
        // driver's.
        if (device.backend() == rhi::Backend::WebGpu) {
            commands->submit_async();
        } else {
            commands->submit();
        }
    } catch (const std::exception& failure) {
        result.error = std::string("scene_frame_paint: ") + failure.what();
    }
    return result;
}

SceneFrameResult scene_frame_paint(const PreparedScene& scene, rhi::Device& device,
                                   rhi::RenderTarget& target, const rhi::RenderTargetDesc& desc,
                                   const rhi::PipelineDesc& pipeline, PreviewTextStack* text,
                                   float device_scale) {
    if (scene.error.empty() == false || scene.root == nullptr || !scene.sheet.has_value()) {
        SceneFrameResult result;
        result.error = scene.error.empty() ? "the source produced no scene" : scene.error;
        return result;
    }
    return scene_frame_paint_tree(*scene.root, *scene.sheet, device, target, desc, pipeline, text,
                                  device_scale);
}

namespace {

// Paints and reads back one prepared scene. Both `scene_frame_render` overloads evaluate their
// input into a `PreparedScene` (one file, or a whole project) and then share this tail, so the
// two spellings cannot drift in target creation, paint or readback -- only in how the scene was
// evaluated.
SceneFrameResult render_prepared(PreparedScene scene, const ScenePreviewOptions& options,
                                 rhi::Device& device, rhi::Extent2D extent,
                                 const rhi::PipelineDesc& pipeline, PreviewTextStack* font) {
    SceneFrameResult result;
    if (!scene.error.empty() || scene.root == nullptr) {
        result.error = scene.error.empty() ? "the source produced no scene" : scene.error;
        return result;
    }

    rhi::RenderTargetDesc target_desc;
    target_desc.extent = extent;
    target_desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    target_desc.clear_color = scene_frame_clear_color();
    target_desc.load_op = rhi::LoadOp::Clear;
    target_desc.store_op = rhi::StoreOp::Store;

    std::unique_ptr<rhi::RenderTarget> target = device.create_render_target(target_desc);
    if (target == nullptr) {
        result.error = "scene_frame_render: create_render_target returned null";
        return result;
    }

    // Paint through the shared path, then read back.
    SceneFrameResult painted =
        scene_frame_paint(scene, device, *target, target_desc, pipeline, font, options.dpi_scale);
    if (!painted.error.empty()) {
        return painted;
    }
    result = std::move(painted);

    // Readback needs a synchronous map, which a browser does not have (the WebGPU backend's
    // `Buffer::read` throws by design). The command stream is recorded and the counters are valid,
    // so a browser caller gates on those; `pixels_available` says the image is absent instead of
    // handing back a zeroed one.
    if (device.backend() == rhi::Backend::WebGpu) {
        result.pixels_available = false;
        return result;
    }

    const std::size_t bytes =
        static_cast<std::size_t>(extent.width) * static_cast<std::size_t>(extent.height) * 4;
    rhi::BufferDesc readback_desc;
    readback_desc.size = bytes;
    readback_desc.usage = rhi::BufferUsage::Readback;
    std::unique_ptr<rhi::Buffer> readback = device.create_buffer(readback_desc);
    std::unique_ptr<rhi::CommandList> copy = device.create_command_list();
    if (readback == nullptr || copy == nullptr) {
        result.error = "scene_frame_render: the readback objects could not be created";
        return result;
    }
    try {
        copy->copy_target_to_buffer(*target, *readback);
        copy->submit();
        result.frame.width = extent.width;
        result.frame.height = extent.height;
        result.frame.rgba.resize(bytes);
        readback->read(result.frame.rgba.data(), result.frame.rgba.size());
    } catch (const std::exception& failure) {
        result.error = std::string("scene_frame_render: readback failed: ") + failure.what();
        result.frame = SceneFrame{};
        return result;
    }
    result.pixels_available = true;
    return result;
}

} // namespace

SceneFrameResult scene_frame_render(std::string_view text, const ScenePreviewOptions& options,
                                    rhi::Device& device, rhi::Extent2D extent,
                                    std::string_view component, const rhi::PipelineDesc& pipeline,
                                    PreviewTextStack* font) {
    if (extent.width == 0 || extent.height == 0) {
        SceneFrameResult refused;
        refused.error = "scene_frame_render: the target extent must be positive";
        return refused;
    }
    // The measurer decides the layout of every text box, so it must be the same face the frame will
    // paint with - or, with no font, the deterministic stub that every font-free golden was
    // recorded against.
    return render_prepared(
        prepare_scene(text, options, component, font != nullptr ? font->measurer() : nullptr),
        options, device, extent, pipeline, font);
}

SceneFrameResult scene_frame_render(const ProjectInput& project, const ScenePreviewOptions& options,
                                    rhi::Device& device, rhi::Extent2D extent,
                                    std::string_view component, const rhi::PipelineDesc& pipeline,
                                    PreviewTextStack* font) {
    if (extent.width == 0 || extent.height == 0) {
        SceneFrameResult refused;
        refused.error = "scene_frame_render: the target extent must be positive";
        return refused;
    }
    return render_prepared(
        prepare_scene(project, options, component, font != nullptr ? font->measurer() : nullptr),
        options, device, extent, pipeline, font);
}

} // namespace tessera::compiler::codegen::cli
