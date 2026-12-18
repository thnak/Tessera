// SPDX-License-Identifier: MIT
//
// Shared-element group snapshots and composite (element-transitions-v1 sections 4.3, 4.4 and 9,
// issue #1811). See shared_element_compose.hpp.

#include "tessera/rendering/gpu/shared_element_compose.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::rendering::gpu {
namespace {

constexpr std::uint32_t kFullscreenVertices = 3;

float finite_or(float value, float fallback) {
    return std::isfinite(value) ? value : fallback;
}

} // namespace

SharedElementCompositor::SharedElementCompositor(rhi::Device& device, OffscreenTargetPool& pool,
                                                 ViewTransitionImages& images,
                                                 rhi::Pipeline* group_pipeline,
                                                 std::uint64_t max_bytes)
    : device_(&device),
      pool_(&pool),
      images_(&images),
      group_pipeline_(group_pipeline),
      max_bytes_(max_bytes) {}

bool SharedElementCompositor::supported() const {
    return group_pipeline_ != nullptr && group_pipeline_->sample_count() == 1 &&
           device_->supports_second_sampled_target();
}

SharedElementCompositor::GroupImages* SharedElementCompositor::find_group(std::string_view name) {
    for (GroupImages& group : groups_) {
        if (group.name == name) {
            return &group;
        }
    }
    return nullptr;
}

const SharedElementCompositor::GroupImages*
SharedElementCompositor::find_group(std::string_view name) const {
    for (const GroupImages& group : groups_) {
        if (group.name == name) {
            return &group;
        }
    }
    return nullptr;
}

SharedElementAcquireResult SharedElementCompositor::acquire_group(std::string_view name,
                                                                  bool into_new,
                                                                  rhi::Extent2D extent_px) {
    if (!supported() || name.empty() || !images_->held()) {
        return SharedElementAcquireResult::Unsupported;
    }
    if (extent_px.width == 0 || extent_px.height == 0) {
        ++stats_.budget_refused;
        return SharedElementAcquireResult::Budget;
    }
    GroupImages* group = find_group(name);
    if (group == nullptr) {
        groups_.emplace_back();
        group = &groups_.back();
        group->name = std::string(name);
    }
    std::unique_ptr<rhi::RenderTarget>& existing = into_new ? group->new_image : group->old_image;
    rhi::Extent2D& existing_extent = into_new ? group->new_extent : group->old_extent;
    std::uint64_t& existing_bytes = into_new ? group->new_bytes : group->old_bytes;
    if (existing != nullptr) {
        if (existing_extent.width == extent_px.width &&
            existing_extent.height == extent_px.height) {
            return SharedElementAcquireResult::Ok;
        }
        pool_->retire(std::move(existing), group->last_used_frame, existing_bytes);
        group_bytes_ -= std::min(group_bytes_, existing_bytes);
        existing_bytes = 0;
        existing_extent = {};
    }
    const std::uint64_t bytes = pool_->bytes_for(extent_px);
    const std::uint64_t root_bytes = images_->bytes();
    if (bytes == 0 || bytes > max_bytes_ || root_bytes + group_bytes_ > max_bytes_ - bytes) {
        ++stats_.budget_refused;
        return SharedElementAcquireResult::Budget;
    }
    if (!pool_->charge(bytes)) {
        ++stats_.budget_refused;
        return SharedElementAcquireResult::Budget;
    }
    rhi::RenderTargetDesc desc;
    desc.extent = extent_px;
    desc.format = pool_->format();
    desc.clear_color = {0.0f, 0.0f, 0.0f, 0.0f};
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    desc.sample_count = 1;
    desc.filter = rhi::Filter::Linear;
    desc.address = rhi::AddressMode::ClampToEdge;
    try {
        existing = device_->create_render_target(desc);
    } catch (...) {
        existing.reset();
    }
    if (!existing) {
        pool_->refund(bytes);
        ++stats_.allocation_failed;
        return SharedElementAcquireResult::AllocationFailed;
    }
    existing_extent = extent_px;
    existing_bytes = bytes;
    group_bytes_ += bytes;
    ++stats_.groups_acquired;
    return SharedElementAcquireResult::Ok;
}

const rhi::RenderTarget* SharedElementCompositor::group_image(std::string_view name,
                                                              bool into_new) const {
    const GroupImages* group = find_group(name);
    if (group == nullptr) {
        return nullptr;
    }
    return into_new ? group->new_image.get() : group->old_image.get();
}

void SharedElementCompositor::note_used(std::string_view name, std::uint64_t frame_index) {
    if (GroupImages* group = find_group(name); group != nullptr) {
        group->last_used_frame = std::max(group->last_used_frame, frame_index);
    }
}

bool SharedElementCompositor::capture_group(rhi::CommandList& commands, std::string_view name,
                                            const rhi::RenderTarget& source, bool into_new,
                                            std::uint64_t frame_index) {
    GroupImages* group = find_group(name);
    if (group == nullptr) {
        ++stats_.capture_refused;
        return false;
    }
    rhi::RenderTarget* destination = into_new ? group->new_image.get() : group->old_image.get();
    const rhi::Extent2D extent = into_new ? group->new_extent : group->old_extent;
    if (destination == nullptr || source.presentable() || source.sample_count() != 1 ||
        source.extent().width != extent.width || source.extent().height != extent.height) {
        ++stats_.capture_refused;
        return false;
    }
    commands.copy_target_region(source, rhi::Scissor{0, 0, extent.width, extent.height},
                                *destination, rhi::Offset2D{0, 0});
    group->last_used_frame = std::max(group->last_used_frame, frame_index);
    ++stats_.captures;
    return true;
}

SharedElementGroupPushConstants
SharedElementCompositor::push_constants(rhi::Extent2D extent, const SharedElementGroupStyle& style,
                                        bool has_old, bool has_new) {
    SharedElementGroupPushConstants pc;
    pc.window[0] = static_cast<float>(extent.width);
    pc.window[1] = static_cast<float>(extent.height);
    pc.box[0] = finite_or(style.box_x, 0.0f);
    pc.box[1] = finite_or(style.box_y, 0.0f);
    pc.box[2] = std::max(0.0f, finite_or(style.box_w, 0.0f));
    pc.box[3] = std::max(0.0f, finite_or(style.box_h, 0.0f));
    pc.old_dest[0] = finite_or(style.old_x, 0.0f);
    pc.old_dest[1] = finite_or(style.old_y, 0.0f);
    pc.old_dest[2] = std::max(0.0f, finite_or(style.old_w, 0.0f));
    pc.old_dest[3] = std::max(0.0f, finite_or(style.old_h, 0.0f));
    pc.new_dest[0] = finite_or(style.new_x, 0.0f);
    pc.new_dest[1] = finite_or(style.new_y, 0.0f);
    pc.new_dest[2] = std::max(0.0f, finite_or(style.new_w, 0.0f));
    pc.new_dest[3] = std::max(0.0f, finite_or(style.new_h, 0.0f));
    pc.weights[0] = has_old ? std::clamp(finite_or(style.old_opacity, 0.0f), 0.0f, 1.0f) : 0.0f;
    pc.weights[1] = has_new ? std::clamp(finite_or(style.new_opacity, 0.0f), 0.0f, 1.0f) : 0.0f;
    pc.weights[2] = style.has_clip ? 1.0f : 0.0f;
    pc.weights[3] = std::clamp(finite_or(style.opacity, 1.0f), 0.0f, 1.0f);
    pc.clip[0] = finite_or(style.clip_x, 0.0f);
    pc.clip[1] = finite_or(style.clip_y, 0.0f);
    pc.clip[2] = std::max(0.0f, finite_or(style.clip_w, 0.0f));
    pc.clip[3] = std::max(0.0f, finite_or(style.clip_h, 0.0f));
    pc.transform[0] = finite_or(style.translate_x, 0.0f);
    pc.transform[1] = finite_or(style.translate_y, 0.0f);
    const float sx = finite_or(style.scale_x, 1.0f);
    const float sy = finite_or(style.scale_y, 1.0f);
    pc.transform[2] = std::abs(sx) < 1.0e-4f ? 1.0f : sx;
    pc.transform[3] = std::abs(sy) < 1.0e-4f ? 1.0f : sy;
    return pc;
}

bool SharedElementCompositor::compose_group(rhi::CommandList& commands,
                                            const rhi::RenderTarget& destination,
                                            const rhi::RenderTargetDesc& destination_desc,
                                            std::string_view name,
                                            const SharedElementGroupStyle& style,
                                            std::uint64_t frame_index) {
    GroupImages* group = find_group(name);
    const rhi::Extent2D root_extent = images_->extent();
    if (!supported() || !images_->held() || group == nullptr ||
        (group->old_image == nullptr && group->new_image == nullptr) ||
        destination.sample_count() != 1 || destination.extent().width != root_extent.width ||
        destination.extent().height != root_extent.height ||
        destination_desc.extent.width != root_extent.width ||
        destination_desc.extent.height != root_extent.height) {
        ++stats_.compose_refused;
        return false;
    }
    const rhi::RenderTarget& old_target =
        group->old_image != nullptr ? *group->old_image : *group->new_image;
    const rhi::RenderTarget& new_target =
        group->new_image != nullptr ? *group->new_image : *group->old_image;
    const SharedElementGroupPushConstants constants = push_constants(
        root_extent, style, group->old_image != nullptr, group->new_image != nullptr);
    rhi::RenderTargetDesc load = destination_desc;
    load.load_op = rhi::LoadOp::Load;
    commands.bind_pipeline(*group_pipeline_);
    commands.bind_sampled_target(0, old_target);
    commands.bind_sampled_target(1, new_target);
    commands.begin_render_pass(destination, load);
    commands.set_viewport(rhi::Viewport{0.0f, 0.0f, static_cast<float>(root_extent.width),
                                        static_cast<float>(root_extent.height)});
    commands.set_scissor(rhi::Scissor{0, 0, root_extent.width, root_extent.height});
    commands.push_constants(&constants, sizeof(constants));
    commands.draw(kFullscreenVertices);
    commands.end_render_pass();
    group->last_used_frame = std::max(group->last_used_frame, frame_index);
    ++stats_.groups_composed;
    return true;
}

void SharedElementCompositor::release_all(bool complete) {
    for (GroupImages& group : groups_) {
        const auto drop = [&](std::unique_ptr<rhi::RenderTarget>& image, std::uint64_t& bytes) {
            if (image == nullptr) {
                return;
            }
            if (complete) {
                pool_->refund(bytes);
                image.reset();
            } else {
                pool_->retire(std::move(image), group.last_used_frame, bytes);
            }
            group_bytes_ -= std::min(group_bytes_, bytes);
            bytes = 0;
        };
        drop(group.old_image, group.old_bytes);
        drop(group.new_image, group.new_bytes);
    }
    groups_.clear();
}

} // namespace tessera::rendering::gpu
