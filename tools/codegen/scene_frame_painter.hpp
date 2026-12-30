// SPDX-License-Identifier: MIT

#pragma once

#include "scene_frame.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstdint>
#include <memory>

namespace tessera::rendering::gpu {
class Batched2DRenderer;
} // namespace tessera::rendering::gpu

namespace tessera::compiler::codegen::cli {

// The GPU objects of a preview paint, kept across frames: `scene_frame_paint_tree()` builds one for
// a single blocking frame, and a live window keeps one and records into its own command list.
// `device` must outlive the painter, and the painter must outlive every list it recorded into.
class SceneFramePainter {
public:
    // `frames_in_flight`: how many recorded lists may still be running when the next one is
    // recorded (`Batched2DConfig::frames_in_flight`); 1 for a caller that waits for each.
    explicit SceneFramePainter(rhi::Device& device, std::uint32_t frames_in_flight = 1);
    ~SceneFramePainter();

    SceneFramePainter(const SceneFramePainter&) = delete;
    SceneFramePainter& operator=(const SceneFramePainter&) = delete;

    // The record half of `scene_frame_paint_tree()`: same parameters, nothing submitted.
    [[nodiscard]] SceneFrameResult
    record(rhi::CommandList& commands, const ui::Node& root,
           const ui::style::CompiledStyleSheet& sheet, const rhi::RenderTarget& target,
           const rhi::RenderTargetDesc& desc, const rhi::PipelineDesc& pipeline = {},
           PreviewTextStack* text = nullptr, float device_scale = 1.0f,
           const ui::paint::PaintView* view = nullptr);

private:
    [[nodiscard]] bool prepare(const rhi::RenderTargetDesc& desc,
                               const rhi::PipelineDesc& pipeline);

    rhi::Device& device_;
    std::uint32_t frames_in_flight_ = 1;
    rhi::TextureFormat format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    std::uint32_t samples_ = 0; // 0: nothing built yet
    std::unique_ptr<rhi::Pipeline> pipeline_;
    std::unique_ptr<rhi::Texture> white_;
    std::unique_ptr<tessera::rendering::gpu::Batched2DRenderer> renderer_;
};

} // namespace tessera::compiler::codegen::cli
