// SPDX-License-Identifier: MIT

// The canvas session's two ways of painting its tree: a blocking frame into a target, and a record
// into a list the caller submits.

#include "scene_canvas_motion.hpp"
#include "scene_canvas_session.hpp"
#include "tessera/ui/dirty.hpp"

namespace tessera::compiler::codegen::cli {

namespace ui = tessera::ui;

SceneFrameResult CanvasSceneSession::paint(rhi::Device& device, rhi::RenderTarget& target,
                                           const rhi::RenderTargetDesc& desc,
                                           const rhi::PipelineDesc& pipeline,
                                           PreviewTextStack* text) {
    SceneFrameResult result;
    if (!started()) {
        result.error = error_.empty() ? "the session has no scene to paint" : error_;
        return result;
    }
    // The animation driver's values reach the paint pass as a view over the authoritative style, so
    // an idle scene (empty view) paints exactly what it did before the driver existed.
    const ui::frame::InterpolationPaintView animated =
        motion_ != nullptr ? motion_->view() : ui::frame::InterpolationPaintView();
    result = scene_frame_paint_tree(session_->root(), sheet(), device, target, desc, pipeline, text,
                                    dpi_scale_, animated.empty() ? nullptr : &animated);
    if (!result.error.empty()) {
        return result;
    }
    // The frame consumed the dirty domains. A static scene therefore has none set, which is what
    // makes `needs_frame()` answer false and the caller draw nothing until the next event.
    dirty_.clear(session_->root(), kCanvasFrameDomains);
    fresh_ = false;
    ++frames_painted_;
    return result;
}

SceneFrameResult CanvasSceneSession::record(SceneFramePainter& painter, rhi::CommandList& commands,
                                            const rhi::RenderTarget& target,
                                            const rhi::RenderTargetDesc& desc,
                                            const rhi::PipelineDesc& pipeline,
                                            PreviewTextStack* text, float target_scale) {
    SceneFrameResult result;
    if (!started()) {
        result.error = error_.empty() ? "the session has no scene to paint" : error_;
        return result;
    }
    const ui::frame::InterpolationPaintView animated =
        motion_ != nullptr ? motion_->view() : ui::frame::InterpolationPaintView();
    result = painter.record(commands, session_->root(), sheet(), target, desc, pipeline, text,
                            dpi_scale_ * target_scale, animated.empty() ? nullptr : &animated);
    if (result.error.empty()) {
        dirty_.clear(session_->root(), kCanvasFrameDomains);
        fresh_ = false;
        ++frames_painted_;
    }
    return result;
}

} // namespace tessera::compiler::codegen::cli
