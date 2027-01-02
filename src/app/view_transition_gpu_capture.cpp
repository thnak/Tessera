// SPDX-License-Identifier: MIT
//
// Offscreen scene capture for ViewTransitionGpu (element-transitions-v1 sections 4.3, issue
// #1811): the old and new root images are painted with the admitted named subtrees omitted, and
// every admitted group is painted into its own snapshot at its window-space rect.

#include "tessera/app/host.hpp"
#include "tessera/app/view_transition_gpu.hpp"
#include "tessera/ui/animation/shared_element.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::app {
namespace gpu = tessera::rendering::gpu;
namespace {

const ui::Node* find_node_by_id(const ui::Node& node, ui::NodeId id) {
    if (node.id() == id) {
        return &node;
    }
    for (const auto& child : node.live_children()) {
        if (const ui::Node* found = find_node_by_id(*child, id); found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

rhi::Extent2D extent_for_rect(float width, float height, float scale) {
    if (!(width > 0.0f) || !(height > 0.0f) || !(scale > 0.0f)) {
        return {};
    }
    const auto ceiled = [](float value) {
        const double rounded = std::ceil(static_cast<double>(value));
        return static_cast<std::uint32_t>(std::clamp(rounded, 1.0, 65535.0));
    };
    return rhi::Extent2D{ceiled(width * scale), ceiled(height * scale)};
}

rhi::RenderTargetDesc target_desc(const rhi::RenderTarget& target, rhi::Color clear) {
    rhi::RenderTargetDesc desc;
    desc.extent = target.extent();
    desc.format = target.format();
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    desc.clear_color = clear;
    desc.sample_count = 1;
    return desc;
}

} // namespace

void ViewTransitionGpu::reserve_pass_slot() {
    // All passes of a capture share one command list that is submitted later, so none may reuse a
    // slot another pass of the list still reads.
    if (pending_passes_ == 0) {
        renderer_->begin_slot_reservation();
    }
    ++pending_passes_;
    renderer_->reserve_frame_slots(pending_passes_ + std::max(config_.frames_in_flight, 1u));
}

bool ViewTransitionGpu::render_root(rhi::CommandList& commands, bool into_new) {
    const rhi::RenderTarget* image = into_new ? images_.new_image() : images_.old_image();
    if (image == nullptr || host_ == nullptr) {
        return false;
    }
    const rhi::RenderTargetDesc desc = target_desc(*image, config_.clear_color);
    reserve_pass_slot();
    renderer_->begin(commands, *image, desc);
    if (device_scale_ != 1.0f) {
        renderer_->set_content_scale(device_scale_, device_scale_);
    }
    sink_->begin_text_frame();
    sink_->set_vector_device_scale(device_scale_);
    ui::paint::PaintContext context;
    context.text_metrics_source = text_metrics_;
    context.device_scale = device_scale_;
    context.lcd_text = lcd_text_;
    context.omit_nodes = omit_ids_.empty() ? nullptr : omit_ids_.data();
    context.omit_count = omit_ids_.size();
    host_->paint_scene(*sink_, context);
    if (after_paint_ != nullptr) {
        after_paint_(after_paint_context_);
    }
    renderer_->end();
    return true;
}

bool ViewTransitionGpu::render_group(rhi::CommandList& commands, std::string_view name,
                                     const ui::Node& node, float rect_x, float rect_y, float rect_w,
                                     float rect_h, bool into_new) {
    if (!groups_.supported()) {
        return false;
    }
    const float scale = device_scale_ > 0.0f ? device_scale_ : 1.0f;
    const rhi::Extent2D extent = extent_for_rect(rect_w, rect_h, scale);
    if (extent.width == 0 || extent.height == 0) {
        return false;
    }
    if (groups_.acquire_group(name, into_new, extent) != gpu::SharedElementAcquireResult::Ok) {
        return false;
    }
    const rhi::RenderTarget* target = groups_.group_image(name, into_new);
    if (target == nullptr) {
        return false;
    }
    const rhi::RenderTargetDesc desc = target_desc(*target, rhi::rgba8(0, 0, 0, 0));
    reserve_pass_slot();
    renderer_->begin(commands, *target, desc);
    renderer_->set_transform(rhi::Mat3::translation(-rect_x, -rect_y));
    renderer_->set_content_scale(scale, scale);
    sink_->begin_text_frame();
    sink_->set_vector_device_scale(scale);
    ui::paint::PaintContext context;
    context.text_metrics_source = text_metrics_;
    context.device_scale = scale;
    host_->paint_subtree(node, *sink_, context);
    if (after_paint_ != nullptr) {
        after_paint_(after_paint_context_);
    }
    renderer_->end();
    groups_.note_used(name, frame_index_);
    return true;
}

void ViewTransitionGpu::capture_old() {
    if (host_ == nullptr || root_ == nullptr || !supported() || !images_.held()) {
        broken_ = true;
        return;
    }
    ensure_pool_frame();
    omit_ids_.clear();
    const auto& elements = host_->view_transitions().shared_old_snapshot().elements;
    try {
        if (pending_ == nullptr) {
            pending_ = device_->create_command_list();
        }
        const std::uint32_t budget = config_.max_shared_elements;
        std::uint32_t attempted = 0;
        for (const ui::animation::SharedElementCapture& element : elements) {
            if (attempted >= budget) {
                break;
            }
            std::uint32_t occurrences = 0;
            for (const ui::animation::SharedElementCapture& other : elements) {
                if (other.name == element.name) {
                    ++occurrences;
                }
            }
            if (occurrences != 1) {
                continue;
            }
            ++attempted;
            const ui::Node* node = find_node_by_id(*root_, element.node_id);
            if (node == nullptr) {
                continue;
            }
            if (!render_group(*pending_, element.name, *node, element.rect.x, element.rect.y,
                              element.rect.width, element.rect.height, false)) {
                continue;
            }
            omit_ids_.push_back(element.node_id);
        }
        if (!render_root(*pending_, false)) {
            broken_ = true;
        } else {
            images_.mark_old_captured();
        }
        images_.note_used(frame_index_);
    } catch (...) {
        broken_ = true;
    }
}

void ViewTransitionGpu::capture_new() {
    if (host_ == nullptr || root_ == nullptr || !supported() || !images_.held()) {
        broken_ = true;
        return;
    }
    ensure_pool_frame();
    omit_ids_.clear();
    const auto& plan = host_->view_transitions().shared_plan();
    const std::uint64_t decodes_pending = sink_->image_stats().decode_pending;
    try {
        if (pending_ == nullptr) {
            pending_ = device_->create_command_list();
        }
        for (const ui::animation::SharedElementGroup& group : plan.groups) {
            if (!group.has_new) {
                continue;
            }
            const ui::Node* node = find_node_by_id(*root_, group.new_capture.node_id);
            if (node == nullptr) {
                continue;
            }
            const ui::animation::SharedElementRect& rect = group.new_capture.rect;
            if (!render_group(*pending_, group.name, *node, rect.x, rect.y, rect.width, rect.height,
                              true)) {
                continue;
            }
            omit_ids_.push_back(group.new_capture.node_id);
        }
        if (!render_root(*pending_, true)) {
            broken_ = true;
        } else {
            images_.mark_new_rendered();
        }
        host_->view_transitions().set_new_capture_incomplete(sink_->image_stats().decode_pending !=
                                                             decodes_pending);
        images_.note_used(frame_index_);
    } catch (...) {
        broken_ = true;
    }
}

} // namespace tessera::app
