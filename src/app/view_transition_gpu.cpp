// SPDX-License-Identifier: MIT

#include "tessera/app/host.hpp"
#include "tessera/app/view_transition_gpu.hpp"
#include "tessera/ui/animation/shared_element.hpp"
#include "tessera/ui/frame/view_transition_host.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace tessera::app {
namespace gpu = tessera::rendering::gpu;
namespace {

using gpu::ViewTransitionLayer;

struct SeamContext {
    rhi::CommandList* commands = nullptr;
    const rhi::RenderTarget* target = nullptr;
    rhi::RenderTargetDesc desc;

    static void resume(void* context) {
        auto* seam = static_cast<SeamContext*>(context);
        seam->commands->begin_render_pass(*seam->target, seam->desc);
        // Only the first pass may open an unpainted target; the next ones add to it.
        seam->desc.load_op = rhi::LoadOp::Load;
    }
};

float finite_or(float value, float fallback) {
    return std::isfinite(value) ? value : fallback;
}

} // namespace

ViewTransitionGpu::ViewTransitionGpu(rhi::Device& device, gpu::Batched2DRenderer& renderer,
                                     ui::paint::Batched2DSink& sink, rhi::Pipeline* group_pipeline,
                                     ViewTransitionGpuConfig config)
    : device_(&device),
      renderer_(&renderer),
      sink_(&sink),
      pool_(device, gpu::OffscreenTargetPoolConfig{64, config.max_bytes, 0}),
      images_(&pool_),
      glass_(device, renderer.glass_pipelines(), gpu::OffscreenTargetPoolConfig{1, 0, 0},
             gpu::GlassLimits{}),
      compositor_(glass_, images_, config.circle_clip_pipeline),
      groups_(device, pool_, images_, group_pipeline, config.max_bytes),
      config_(config) {}

ViewTransitionGpu::~ViewTransitionGpu() {
    detach();
    if (pending_passes_ != 0) {
        renderer_->end_slot_reservation(false);
    }
    groups_.release_all(false);
    images_.release();
}

void ViewTransitionGpu::attach(AppHost& host, ui::Node& root) {
    detach();
    host_ = &host;
    root_ = &root;
    host.view_transitions().set_textures(this);
    host.view_transitions().set_hooks(
        ui::animation::ViewTransitionHooks{this, &capture_old_thunk, &capture_new_thunk});
}

void ViewTransitionGpu::detach() {
    if (host_ != nullptr) {
        host_->view_transitions().set_hooks({});
        host_->view_transitions().set_textures(nullptr);
    }
    host_ = nullptr;
    root_ = nullptr;
    pending_.reset();
}

void ViewTransitionGpu::begin_frame(std::uint64_t frame_index) {
    frame_index_ = frame_index;
    pool_.begin_frame(frame_index, std::max(config_.frames_in_flight, 1u), config_.format);
    compositor_.begin_frame(frame_index_);
    pool_started_ = true;
}

void ViewTransitionGpu::note_captures_idle() {
    if (pending_ == nullptr && pending_passes_ != 0) {
        pending_passes_ = 0;
        renderer_->end_slot_reservation(true);
    }
}

void ViewTransitionGpu::ensure_pool_frame() {
    if (!pool_started_) {
        begin_frame(frame_index_ == 0 ? 1 : frame_index_);
    }
}

bool ViewTransitionGpu::acquire(std::uint32_t width_px, std::uint32_t height_px) {
    // A new transition resets any capture commands of an interrupted one.
    pending_.reset();
    // An interrupted transition leaves its group snapshots behind. They may still be read by an
    // in-flight compose and their capture commands were just dropped, so retire them (destruction
    // waits for the frame proof) instead of letting the new transition reuse them.
    groups_.release_all(false);
    broken_ = false;
    ensure_pool_frame();
    if (target_extent_.width != 0 && target_extent_.height != 0) {
        width_px = target_extent_.width;
        height_px = target_extent_.height;
    }
    if (!supported() || !images_.acquire(rhi::Extent2D{width_px, height_px})) {
        return false;
    }
    images_.note_used(frame_index_);
    return true;
}

void ViewTransitionGpu::release() {
    pending_.reset();
    groups_.release_all(false);
    images_.release();
}

void ViewTransitionGpu::trim(bool all_complete) {
    pool_.trim(all_complete);
}

bool ViewTransitionGpu::supported() const noexcept {
    return glass_.layers_configured() && renderer_ != nullptr;
}

std::uint64_t ViewTransitionGpu::charged_bytes() const {
    return images_.bytes() + groups_.charged_bytes();
}

gpu::SharedElementCompositorStats ViewTransitionGpu::group_stats() const {
    return groups_.stats();
}

gpu::OffscreenPoolStats ViewTransitionGpu::pool_stats() const {
    return pool_.stats();
}

void ViewTransitionGpu::capture_old_thunk(void* context) {
    if (context != nullptr) {
        static_cast<ViewTransitionGpu*>(context)->capture_old();
    }
}

void ViewTransitionGpu::capture_new_thunk(void* context) {
    if (context != nullptr) {
        static_cast<ViewTransitionGpu*>(context)->capture_new();
    }
}

const ViewTransitionGpu::GroupOverride*
ViewTransitionGpu::find_override(std::string_view name) const {
    for (const GroupOverride& entry : overrides_) {
        if (entry.name == name) {
            return &entry;
        }
    }
    return nullptr;
}

std::optional<gpu::ViewTransitionComposePlan> ViewTransitionGpu::root_plan() {
    if (broken_ || host_ == nullptr || !supported() || !images_.held()) {
        return std::nullopt;
    }
    const auto& controller = host_->view_transitions();
    if (controller.state() != ui::animation::ViewTransitionState::Composing) {
        return std::nullopt;
    }
    const float scale = device_scale_ > 0.0f ? device_scale_ : 1.0f;
    resolve_overrides();
    ui::frame::ViewTransitionFramePlan plan = ui::frame::plan_view_transition_frame(
        controller, images_, scale, compositor_.circle_clip_supported());
    if (plan.kind != ui::frame::ViewTransitionFrameKind::Compose) {
        return std::nullopt;
    }
    const auto apply_root = [&](ViewTransitionLayer& layer, const PseudoPaint& image,
                                const PseudoPaint& group, const PseudoPaint& pair) {
        layer.opacity = std::clamp(layer.opacity * image.opacity * group.opacity * pair.opacity *
                                       overlay_.opacity,
                                   0.0f, 1.0f);
        layer.translate_x += (image.translate_x + group.translate_x + pair.translate_x) * scale;
        layer.translate_y += (image.translate_y + group.translate_y + pair.translate_y) * scale;
        if (image.has_clip) {
            if (image.clip_kind == ui::animation::ViewTransitionClipKind::Inset) {
                layer.inset_top = image.inset_top * scale;
                layer.inset_right = image.inset_right * scale;
                layer.inset_bottom = image.inset_bottom * scale;
                layer.inset_left = image.inset_left * scale;
            } else if (image.clip_kind == ui::animation::ViewTransitionClipKind::Circle) {
                layer.circle_clip = true;
            }
        }
        if (image.has_z) {
            layer.z_index = image.z_index;
        }
    };
    apply_root(plan.compose.old_layer, root_old_, root_group_, root_pair_);
    apply_root(plan.compose.new_layer, root_new_, root_group_, root_pair_);
    return plan.compose;
}

bool ViewTransitionGpu::covers_destination() {
    next_plan_ = root_plan();
    // The images are as opaque as the colour they were cleared to.
    return next_plan_.has_value() && images_.old_captured() && images_.new_rendered() &&
           config_.clear_color.a >= 1.0f &&
           gpu::ViewTransitionCompositor::covers(*next_plan_, images_.extent());
}

bool ViewTransitionGpu::compose(rhi::CommandList& commands, const rhi::RenderTarget& destination,
                                const rhi::RenderTargetDesc& destination_desc, bool painted) {
    std::optional<gpu::ViewTransitionComposePlan> plan = std::exchange(next_plan_, std::nullopt);
    if (!plan.has_value()) {
        plan = root_plan();
    }
    if (!plan.has_value() || destination.sample_count() != 1) {
        return false;
    }
    auto& controller = host_->view_transitions();
    const float scale = device_scale_ > 0.0f ? device_scale_ : 1.0f;

    rhi::RenderTargetDesc load = destination_desc;
    load.load_op = rhi::LoadOp::Load;
    SeamContext seam{&commands, &destination, painted ? load : destination_desc};
    gpu::GlassCompositor::FrameContext frame;
    frame.commands = &commands;
    frame.target = &destination;
    frame.desc = load;
    frame.extent = destination.extent();
    frame.scissor = rhi::Scissor{0, 0, destination.extent().width, destination.extent().height};
    frame.seam = gpu::GlassCompositor::PassSeam{&seam, &SeamContext::resume};
    const gpu::ViewTransitionComposeStatus status = compositor_.compose(frame, *plan);
    if (status != gpu::ViewTransitionComposeStatus::Composed) {
        controller.abort(ui::animation::ViewTransitionSkipReason::Capture);
        return false;
    }
    // ViewTransitionCompositor::compose leaves the frame pass reopened through the seam.
    commands.end_render_pass();

    const ui::animation::SharedElementSample& sample = controller.shared_elements();
    for (const ui::animation::SharedElementGroupSample& group : sample.groups) {
        gpu::SharedElementGroupStyle style;
        style.box_x = group.box.x * scale;
        style.box_y = group.box.y * scale;
        style.box_w = group.box.width * scale;
        style.box_h = group.box.height * scale;
        style.old_x = group.old_destination.x * scale;
        style.old_y = group.old_destination.y * scale;
        style.old_w = group.old_destination.width * scale;
        style.old_h = group.old_destination.height * scale;
        style.new_x = group.new_destination.x * scale;
        style.new_y = group.new_destination.y * scale;
        style.new_w = group.new_destination.width * scale;
        style.new_h = group.new_destination.height * scale;
        style.old_opacity = group.old_opacity;
        style.new_opacity = group.new_opacity;
        style.has_clip = group.has_clip_rect;
        style.clip_x = group.clip_rect.x * scale;
        style.clip_y = group.clip_rect.y * scale;
        style.clip_w = group.clip_rect.width * scale;
        style.clip_h = group.clip_rect.height * scale;
        if (const GroupOverride* override = find_override(group.name); override != nullptr) {
            const PseudoPaint& gp = override->group;
            if (gp.width.has_value() && *gp.width > 0.0f) {
                const float width = *gp.width * scale;
                style.box_x += (style.box_w - width) * 0.5f;
                style.box_w = width;
            }
            if (gp.height.has_value() && *gp.height > 0.0f) {
                const float height = *gp.height * scale;
                style.box_y += (style.box_h - height) * 0.5f;
                style.box_h = height;
            }
            style.opacity = std::clamp(gp.opacity * override->image_pair.opacity * overlay_.opacity,
                                       0.0f, 1.0f);
            style.translate_x = (gp.translate_x + override->image_pair.translate_x) * scale;
            style.translate_y = (gp.translate_y + override->image_pair.translate_y) * scale;
            style.scale_x = gp.scale_x * override->image_pair.scale_x;
            style.scale_y = gp.scale_y * override->image_pair.scale_y;
            style.old_opacity *= std::clamp(override->old_image.opacity, 0.0f, 1.0f);
            style.new_opacity *= std::clamp(override->new_image.opacity, 0.0f, 1.0f);
            style.old_opacity = std::clamp(style.old_opacity, 0.0f, 1.0f);
            style.new_opacity = std::clamp(style.new_opacity, 0.0f, 1.0f);
        }
        style.opacity = finite_or(style.opacity, 1.0f);
        (void)groups_.compose_group(commands, destination, load, group.name, style, frame_index_);
    }
    return true;
}

} // namespace tessera::app
