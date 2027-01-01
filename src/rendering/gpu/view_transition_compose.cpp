// SPDX-License-Identifier: MIT
//
// View-transition capture and compose (issue #1810). See view_transition_compose.hpp.

#include "tessera/rendering/gpu/view_transition_compose.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace tessera::rendering::gpu {
namespace {

constexpr std::uint32_t kFullscreenVertices = 3;

std::int64_t round_px(float value) {
    return static_cast<std::int64_t>(std::llround(value));
}

float finite_or(float value, float fallback) {
    return std::isfinite(value) ? value : fallback;
}

void pack_layer(const ViewTransitionLayer& layer, float opacity, float* style, float* circle,
                float* inset) {
    const bool has_inset = layer.inset_top != 0.0f || layer.inset_right != 0.0f ||
                           layer.inset_bottom != 0.0f || layer.inset_left != 0.0f;
    style[0] = std::clamp(finite_or(opacity, 0.0f), 0.0f, 1.0f);
    style[1] = finite_or(layer.translate_x, 0.0f);
    style[2] = finite_or(layer.translate_y, 0.0f);
    // 0 none, 1 circle, 2 inset; a layer with both uses the inset it also carries.
    style[3] = has_inset ? 2.0f : (layer.circle_clip ? 1.0f : 0.0f);
    circle[0] = finite_or(layer.circle_x, 0.0f);
    circle[1] = finite_or(layer.circle_y, 0.0f);
    circle[2] = std::max(0.0f, finite_or(layer.circle_radius, 0.0f));
    circle[3] = static_cast<float>(layer.z_index);
    inset[0] = finite_or(layer.inset_top, 0.0f);
    inset[1] = finite_or(layer.inset_right, 0.0f);
    inset[2] = finite_or(layer.inset_bottom, 0.0f);
    inset[3] = finite_or(layer.inset_left, 0.0f);
}

// The window-space rectangle a layer covers: the image translated, then cut by its inset, then
// clipped to the frame. Empty (zero width or height) when nothing is visible.
rhi::Scissor layer_region(const ViewTransitionLayer& layer, rhi::Extent2D extent,
                          const rhi::Scissor& frame_scissor) {
    const std::int64_t left = round_px(layer.translate_x + layer.inset_left);
    const std::int64_t top = round_px(layer.translate_y + layer.inset_top);
    const std::int64_t right =
        round_px(layer.translate_x + static_cast<float>(extent.width) - layer.inset_right);
    const std::int64_t bottom =
        round_px(layer.translate_y + static_cast<float>(extent.height) - layer.inset_bottom);

    std::int64_t x0 = std::max<std::int64_t>(left, 0);
    std::int64_t y0 = std::max<std::int64_t>(top, 0);
    std::int64_t x1 = std::min<std::int64_t>(right, extent.width);
    std::int64_t y1 = std::min<std::int64_t>(bottom, extent.height);
    if (frame_scissor.width != 0 && frame_scissor.height != 0) {
        x0 = std::max<std::int64_t>(x0, frame_scissor.x);
        y0 = std::max<std::int64_t>(y0, frame_scissor.y);
        x1 = std::min<std::int64_t>(x1, static_cast<std::int64_t>(frame_scissor.x) +
                                            frame_scissor.width);
        y1 = std::min<std::int64_t>(y1, static_cast<std::int64_t>(frame_scissor.y) +
                                            frame_scissor.height);
    }
    if (x1 <= x0 || y1 <= y0) {
        return {};
    }
    return rhi::Scissor{static_cast<std::int32_t>(x0), static_cast<std::int32_t>(y0),
                        static_cast<std::uint32_t>(x1 - x0), static_cast<std::uint32_t>(y1 - y0)};
}

} // namespace

ViewTransitionCompositor::ViewTransitionCompositor(GlassCompositor& glass,
                                                   ViewTransitionImages& images,
                                                   rhi::Pipeline* circle_clip_pipeline)
    : glass_(&glass),
      images_(&images),
      circle_clip_pipeline_(circle_clip_pipeline) {}

bool ViewTransitionCompositor::circle_clip_supported() const {
    return circle_clip_pipeline_ != nullptr && circle_clip_pipeline_->sample_count() == 1 &&
           glass_->device().supports_second_sampled_target();
}

bool ViewTransitionCompositor::covers(const ViewTransitionComposePlan& plan, rhi::Extent2D extent) {
    if (plan.old_layer.circle_clip || plan.new_layer.circle_clip) {
        return true;
    }
    const ViewTransitionLayer& base =
        plan.old_layer.z_index <= plan.new_layer.z_index ? plan.old_layer : plan.new_layer;
    if (!plan.opaque_base && !(base.opacity >= 1.0f)) {
        return false;
    }
    const rhi::Scissor region = layer_region(base, extent, {});
    if (round_px(base.translate_x) == 0 && round_px(base.translate_y) == 0 &&
        region.width == extent.width && region.height == extent.height && region.width != 0) {
        return true;
    }
    // A slide moves the base out as the other image moves in: two opaque full-height regions that
    // meet hide the window just as well.
    const ViewTransitionLayer& top = &base == &plan.old_layer ? plan.new_layer : plan.old_layer;
    const rhi::Scissor other = layer_region(top, extent, {});
    if (!(top.opacity >= 1.0f) || extent.width == 0 || region.height != extent.height ||
        other.height != extent.height) {
        return false;
    }
    const bool base_left = region.x <= other.x;
    const rhi::Scissor& left = base_left ? region : other;
    const rhi::Scissor& right = base_left ? other : region;
    return left.x == 0 && right.x <= static_cast<std::int32_t>(left.width) &&
           right.x + static_cast<std::int32_t>(right.width) ==
               static_cast<std::int32_t>(extent.width);
}

void ViewTransitionCompositor::begin_frame(std::uint64_t frame_index) {
    frame_index_ = frame_index;
}

bool ViewTransitionCompositor::can_compose(const rhi::RenderTarget& frame_target) const {
    if (!images_->held() || !glass_->layers_supported(frame_target) || frame_target.presentable()) {
        return false;
    }
    const rhi::Extent2D have = frame_target.extent();
    const rhi::Extent2D want = images_->extent();
    return have.width == want.width && have.height == want.height;
}

bool ViewTransitionCompositor::capture_old(rhi::CommandList& commands,
                                           const rhi::RenderTarget& presented) {
    rhi::RenderTarget* old_image = images_->old_image();
    if (old_image == nullptr || presented.presentable() || presented.sample_count() != 1) {
        return false;
    }
    const rhi::Extent2D extent = presented.extent();
    const rhi::Extent2D want = images_->extent();
    if (extent.width != want.width || extent.height != want.height ||
        presented.format() != old_image->format()) {
        return false;
    }
    commands.copy_target_region(presented, rhi::Scissor{0, 0, extent.width, extent.height},
                                *old_image, rhi::Offset2D{0, 0});
    images_->mark_old_captured();
    images_->note_used(frame_index_);
    ++captures_;
    return true;
}

rhi::RenderTarget* ViewTransitionCompositor::begin_new_image() {
    if (!images_->held()) {
        return nullptr;
    }
    images_->note_used(frame_index_);
    return images_->new_image();
}

rhi::RenderTargetDesc ViewTransitionCompositor::new_image_desc() const {
    rhi::RenderTargetDesc desc;
    desc.extent = images_->extent();
    if (const rhi::RenderTarget* image = images_->new_image(); image != nullptr) {
        desc.format = image->format();
    }
    desc.clear_color = {0.0f, 0.0f, 0.0f, 0.0f};
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    return desc;
}

void ViewTransitionCompositor::end_new_image() {
    images_->mark_new_rendered();
}

bool ViewTransitionCompositor::draw_layer(const GlassCompositor::FrameContext& frame,
                                          rhi::RenderTarget& image,
                                          const ViewTransitionLayer& layer, float opacity,
                                          bool& pass_open) {
    const rhi::Scissor region = layer_region(layer, images_->extent(), frame.scissor);
    if (region.width == 0 || opacity <= 0.0f) {
        return true; // nothing visible: not a failure
    }
    if (pass_open) {
        // The previous layer's composite reopened the frame pass; sampling a target is only legal
        // outside a pass, so the pass is broken again for this one.
        frame.commands->end_render_pass();
        pass_open = false;
    }
    const std::vector<rhi::Scissor> scissors{region};
    const rhi::Offset2D origin{static_cast<std::int32_t>(round_px(layer.translate_x)),
                               static_cast<std::int32_t>(round_px(layer.translate_y))};
    if (!glass_->composite_layer(frame, image, scissors, opacity, origin)) {
        return false;
    }
    ++layer_draws_;
    pass_open = true; // composite_layer reopened the frame pass through the seam
    return true;
}

ViewTransitionShaderPushConstants
ViewTransitionCompositor::shader_constants(rhi::Extent2D extent,
                                           const ViewTransitionComposePlan& plan) {
    ViewTransitionShaderPushConstants constants;
    constants.extent_flags[0] = static_cast<float>(extent.width);
    constants.extent_flags[1] = static_cast<float>(extent.height);
    constants.extent_flags[2] = 0.0f;
    constants.extent_flags[3] = 0.0f;
    const bool old_first = plan.old_layer.z_index <= plan.new_layer.z_index;
    const float old_opacity = plan.opaque_base && old_first ? 1.0f : plan.old_layer.opacity;
    const float new_opacity = plan.opaque_base && !old_first ? 1.0f : plan.new_layer.opacity;
    pack_layer(plan.old_layer, old_opacity, constants.old_style, constants.old_circle,
               constants.old_inset);
    pack_layer(plan.new_layer, new_opacity, constants.new_style, constants.new_circle,
               constants.new_inset);
    return constants;
}

ViewTransitionComposeStatus
ViewTransitionCompositor::compose_with_clip(const GlassCompositor::FrameContext& frame,
                                            const ViewTransitionComposePlan& plan) {
    rhi::CommandList& commands = *frame.commands;
    const rhi::Extent2D extent = images_->extent();
    const ViewTransitionShaderPushConstants constants = shader_constants(extent, plan);
    // Same ordering as composite_blend_layer: pipeline, both sampled binds outside the pass,
    // reopen, rebind. The caller broke the frame pass before compose().
    commands.bind_pipeline(*circle_clip_pipeline_);
    commands.bind_sampled_target(0, *images_->old_image());
    commands.bind_sampled_target(1, *images_->new_image());
    frame.seam.reopen();
    commands.bind_pipeline(*circle_clip_pipeline_);
    commands.set_viewport(rhi::Viewport{0.0f, 0.0f, static_cast<float>(extent.width),
                                        static_cast<float>(extent.height)});
    commands.push_constants(&constants, sizeof(constants));
    const bool frame_scissor = frame.scissor.width != 0 && frame.scissor.height != 0 &&
                               frame.scissor.x == 0 && frame.scissor.y == 0 &&
                               frame.scissor.width == extent.width &&
                               frame.scissor.height == extent.height;
    commands.set_scissor(frame_scissor ? frame.scissor
                                       : rhi::Scissor{0, 0, extent.width, extent.height});
    commands.draw(kFullscreenVertices);
    ++layer_draws_;
    ++composes_;
    return ViewTransitionComposeStatus::Composed;
}

ViewTransitionComposeStatus
ViewTransitionCompositor::compose(const GlassCompositor::FrameContext& frame,
                                  const ViewTransitionComposePlan& plan) {
    if (!images_->held() || !images_->old_captured() || !images_->new_rendered()) {
        return ViewTransitionComposeStatus::NotReady;
    }
    const bool needs_clip = plan.old_layer.circle_clip || plan.new_layer.circle_clip;
    if (needs_clip && !circle_clip_supported()) {
        return ViewTransitionComposeStatus::UnsupportedClip;
    }
    if (frame.commands == nullptr || frame.target == nullptr || !can_compose(*frame.target)) {
        return ViewTransitionComposeStatus::Unavailable;
    }
    images_->note_used(frame_index_);
    if (needs_clip) {
        return compose_with_clip(frame, plan);
    }

    // Lower z first; a tie keeps old below new, the framework default.
    const bool old_first = plan.old_layer.z_index <= plan.new_layer.z_index;
    const ViewTransitionLayer& base = old_first ? plan.old_layer : plan.new_layer;
    const ViewTransitionLayer& top = old_first ? plan.new_layer : plan.old_layer;
    rhi::RenderTarget& base_image = old_first ? *images_->old_image() : *images_->new_image();
    rhi::RenderTarget& top_image = old_first ? *images_->new_image() : *images_->old_image();

    const float base_opacity = plan.opaque_base ? 1.0f : base.opacity;
    bool pass_open = false; // the caller broke the pass before compose()
    if (!draw_layer(frame, base_image, base, base_opacity, pass_open) ||
        !draw_layer(frame, top_image, top, top.opacity, pass_open)) {
        return ViewTransitionComposeStatus::Unavailable;
    }
    if (!pass_open) {
        // Both layers were invisible: the caller broke the frame pass and expects it back.
        frame.seam.reopen();
    }
    ++composes_;
    return ViewTransitionComposeStatus::Composed;
}

} // namespace tessera::rendering::gpu
