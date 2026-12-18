// SPDX-License-Identifier: MIT
//
// Host glue between ViewTransitionController and the GPU compositor (issue #1810).

#include "tessera/ui/frame/view_transition_host.hpp"

#include <string>

namespace tessera::ui::frame {
namespace {

using animation::ViewTransitionClipKind;
using animation::ViewTransitionEffect;
using animation::ViewTransitionImageStyle;
using rendering::gpu::ViewTransitionLayer;

ViewTransitionLayer to_layer(const ViewTransitionImageStyle& style, float scale) {
    ViewTransitionLayer layer;
    layer.opacity = style.opacity;
    layer.translate_x = style.translate_x * scale;
    layer.translate_y = style.translate_y * scale;
    layer.z_index = style.z_index;
    if (style.clip == ViewTransitionClipKind::Inset) {
        layer.inset_top = style.inset_top * scale;
        layer.inset_right = style.inset_right * scale;
        layer.inset_bottom = style.inset_bottom * scale;
        layer.inset_left = style.inset_left * scale;
    }
    layer.circle_clip = style.clip == ViewTransitionClipKind::Circle;
    if (layer.circle_clip) {
        layer.circle_x = style.circle_x * scale;
        layer.circle_y = style.circle_y * scale;
        layer.circle_radius = style.circle_r * scale;
    }
    return layer;
}

} // namespace

ViewTransitionFramePlan
plan_view_transition_frame(const animation::ViewTransitionController& controller,
                           const rendering::gpu::ViewTransitionImages& images, float dpi_scale,
                           bool circle_clip_supported) {
    ViewTransitionFramePlan plan;
    if (controller.state() != animation::ViewTransitionState::Composing) {
        if (controller.full_damage()) {
            plan.kind = ViewTransitionFrameKind::Direct;
        }
        return plan;
    }
    const animation::ViewTransitionPseudoTree& tree = controller.pseudo_tree();
    plan.kind = ViewTransitionFrameKind::Compose;
    plan.capture_old = !images.old_captured();
    plan.compose.old_layer = to_layer(tree.old_image, dpi_scale);
    plan.compose.new_layer = to_layer(tree.new_image, dpi_scale);
    // Both images are opaque window images: the old one is the base at full opacity and the new
    // one is composed over it, which is the cross-fade's lerp and every other effect as is.
    plan.compose.opaque_base = true;
    if ((plan.compose.new_layer.circle_clip || plan.compose.old_layer.circle_clip) &&
        !circle_clip_supported) {
        // No SDF clip pipeline can run the circle: compose as a cross-fade with the same progress.
        plan.degraded_effect = true;
        plan.compose.new_layer.circle_clip = false;
        plan.compose.old_layer.circle_clip = false;
        plan.compose.new_layer.opacity = tree.vars.progress;
        plan.compose.old_layer.opacity = 1.0f;
    }
    return plan;
}

bool capture_view_transition_old(animation::ViewTransitionController& controller,
                                 rendering::gpu::ViewTransitionCompositor& compositor,
                                 const ViewTransitionFramePlan& plan,
                                 rendering::rhi::CommandList& commands,
                                 const rendering::rhi::RenderTarget& presented) {
    if (!plan.capture_old) {
        return true;
    }
    if (!compositor.capture_old(commands, presented)) {
        controller.abort(animation::ViewTransitionSkipReason::Capture);
        return false;
    }
    return true;
}

bool compose_view_transition_frame(animation::ViewTransitionController& controller,
                                   rendering::gpu::ViewTransitionCompositor& compositor,
                                   const ViewTransitionFramePlan& plan,
                                   const rendering::gpu::GlassCompositor::FrameContext& frame) {
    const rendering::gpu::ViewTransitionComposeStatus status =
        compositor.compose(frame, plan.compose);
    if (status == rendering::gpu::ViewTransitionComposeStatus::Composed) {
        return true;
    }
    // Nothing was drawn, so the pass the caller broke is reopened here to keep its recording going.
    frame.seam.reopen();
    controller.abort(animation::ViewTransitionSkipReason::Capture);
    return false;
}

bool ViewTransitionReporter::observe(const animation::ViewTransitionController& controller,
                                     std::uint64_t frame) {
    const std::uint64_t count = controller.outcome_count();
    if (count == seen_) {
        return false;
    }
    seen_ = count;
    const animation::ViewTransitionSkipReason reason = controller.last_skip_reason();
    const bool skipped = controller.last_outcome() == animation::ViewTransitionOutcome::Skipped;
    const std::uint64_t bytes = animation::view_transition_texture_bytes(controller.environment());
    const std::uint64_t limit = controller.environment().max_texture_bytes;
    const bool loud = skipped && (reason == animation::ViewTransitionSkipReason::Budget ||
                                  reason == animation::ViewTransitionSkipReason::Capture);
    if (reason == animation::ViewTransitionSkipReason::Budget) {
        ++budget_skips_;
    }
    if (logger_ == nullptr) {
        return false;
    }
    std::string message;
    if (skipped) {
        message = std::string(kSkippedCode) +
                  " reason=" + std::string(animation::view_transition_skip_reason_name(reason)) +
                  " bytes=" + std::to_string(bytes) + " limit=" + std::to_string(limit);
    } else {
        message = std::string(kFinishedCode) +
                  " frames=" + std::to_string(controller.composed_frames()) +
                  " bytes=" + std::to_string(bytes);
    }
    diagnostics::LogRecord record;
    record.level = loud ? diagnostics::LogLevel::Warn : diagnostics::LogLevel::Debug;
    record.category = diagnostics::LogCategory::Gpu;
    record.message = std::move(message);
    record.frame = frame;
    return logger_->log(std::move(record));
}

} // namespace tessera::ui::frame
