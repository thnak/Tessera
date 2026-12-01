// SPDX-License-Identifier: MIT

#include "frame_target.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <exception>
#include <utility>

namespace tessera::app::detail {

void FrameTarget::reset(bool copy_supported, bool readback_supported, std::uint32_t image_count) {
    copy_supported_ = copy_supported;
    readback_supported_ = readback_supported;
    release();
    canary_.reset();
    reset_images(image_count);
}

void FrameTarget::reset_images(std::uint32_t image_count) {
    damage_.reset(image_count);
    canary_.reset_images(image_count);
}

FrameTarget::CompositeResult FrameTarget::composite(rhi::Device& device, rhi::CommandList& commands,
                                                    const rhi::RenderTarget& image,
                                                    std::uint32_t image_index, bool partial,
                                                    rhi::Extent2D region, std::size_t slot) {
    CompositeResult result;
    if (target_ == nullptr) {
        return result;
    }
    canary_.tick();
    if (partial) {
        damage_.add(device_plan_.scissors);
    } else {
        damage_.add_full();
    }
    // An image this generation wrote and that misses only listed regions holds the target's pixels
    // everywhere else, if the driver retained them: that is what the canary checks, before this
    // frame's copy overwrites anything.
    const bool tracked = damage_.written(image_index) && !damage_.full(image_index);
    if (tracked && readback_supported_ && canary_.ready()) {
        result.probed = canary_.record(device, commands, image, *target_,
                                       damage_.missing(image_index), region, image_index, slot);
    }
    if (tracked && canary_.verdict() == RetentionCanary::Verdict::Verified) {
        commands.copy_target_regions(*target_, damage_.missing(image_index), image);
        result.damage_only = true;
    } else {
        const rhi::Extent2D extent = target_->extent();
        commands.copy_target_region(*target_, {0, 0, extent.width, extent.height}, image);
    }
    damage_.mark_written(image_index);
    mark_painted();
    return result;
}

void FrameTarget::note_direct(std::uint32_t image_index) {
    damage_.add_full();
    damage_.mark_written(image_index);
    invalidate();
}

void FrameTarget::release() {
    target_.reset();
    retired_.clear();
    content_valid_ = false;
}

rhi::Rect FrameTarget::damage_cull_rect(const rendering::RedrawPlan& plan, float device_scale) {
    if (plan.scissors.empty() || device_scale <= 0.0f) {
        return {};
    }
    std::int64_t left = plan.scissors.front().x;
    std::int64_t top = plan.scissors.front().y;
    std::int64_t right = left;
    std::int64_t bottom = top;
    for (const rhi::Scissor& scissor : plan.scissors) {
        left = std::min<std::int64_t>(left, scissor.x);
        top = std::min<std::int64_t>(top, scissor.y);
        right = std::max<std::int64_t>(right, std::int64_t{scissor.x} + scissor.width);
        bottom = std::max<std::int64_t>(bottom, std::int64_t{scissor.y} + scissor.height);
    }
    return rhi::Rect{static_cast<float>(left) / device_scale,
                     static_cast<float>(top) / device_scale,
                     static_cast<float>(right - left) / device_scale,
                     static_cast<float>(bottom - top) / device_scale};
}

bool FrameTarget::map_plan(const rendering::RedrawPlan& plan, float device_scale,
                           rhi::Extent2D extent) {
    device_plan_.full_redraw = false;
    device_plan_.scissors.clear();
    if (device_scale <= 0.0f) {
        return false;
    }
    for (const rhi::Scissor& region : plan.scissors) {
        const double x0 = std::floor(static_cast<double>(region.x) * device_scale);
        const double y0 = std::floor(static_cast<double>(region.y) * device_scale);
        const double x1 = std::ceil((static_cast<double>(region.x) + region.width) * device_scale);
        const double y1 = std::ceil((static_cast<double>(region.y) + region.height) * device_scale);
        const double left = std::max(0.0, x0);
        const double top = std::max(0.0, y0);
        const double right = std::min(static_cast<double>(extent.width), x1);
        const double bottom = std::min(static_cast<double>(extent.height), y1);
        if (right <= left || bottom <= top) {
            continue;
        }
        device_plan_.scissors.push_back(rhi::Scissor{
            static_cast<std::int32_t>(left), static_cast<std::int32_t>(top),
            static_cast<std::uint32_t>(right - left), static_cast<std::uint32_t>(bottom - top)});
    }
    const auto& regions = device_plan_.scissors;
    for (std::size_t a = 0; a < regions.size(); ++a) {
        for (std::size_t b = a + 1; b < regions.size(); ++b) {
            const bool apart = std::int64_t{regions[a].x} + regions[a].width <= regions[b].x ||
                               std::int64_t{regions[b].x} + regions[b].width <= regions[a].x ||
                               std::int64_t{regions[a].y} + regions[a].height <= regions[b].y ||
                               std::int64_t{regions[b].y} + regions[b].height <= regions[a].y;
            if (!apart) {
                return false;
            }
        }
    }
    return !regions.empty();
}

std::optional<std::vector<std::uint8_t>> FrameTarget::read_back(rhi::Device& device) const {
    if (target_ == nullptr) {
        return std::nullopt;
    }
    const rhi::Extent2D extent = target_->extent();
    const std::size_t bytes = static_cast<std::size_t>(extent.width) * extent.height * 4U;
    auto buffer = device.create_buffer({bytes, rhi::BufferUsage::Readback});
    auto commands = device.create_command_list();
    commands->copy_target_to_buffer(*target_, *buffer);
    commands->submit();
    std::vector<std::uint8_t> pixels(bytes);
    buffer->read(pixels.data(), pixels.size());
    return pixels;
}

void FrameTarget::collect(bool no_frame_in_flight) {
    if (no_frame_in_flight) {
        retired_.clear();
    }
}

rhi::RenderTarget* FrameTarget::ensure(rhi::Device& device, rhi::Extent2D extent,
                                       rhi::TextureFormat format, rhi::Color clear_color,
                                       bool& fallback) {
    fallback = false;
    if (extent.width == 0 || extent.height == 0) {
        return nullptr;
    }
    if (target_ != nullptr && target_->extent().width == extent.width &&
        target_->extent().height == extent.height && target_->format() == format) {
        return target_.get();
    }
    // The previous frame may still be copying from the old target; it is released by collect()
    // once nothing is in flight. Replacement only happens on a size or format change, so this list
    // stays short and the allocation is off the steady-state path.
    if (target_ != nullptr) {
        retired_.push_back(std::move(target_));
    }
    content_valid_ = false;
    damage_.add_full();
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    desc.format = format;
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    desc.clear_color = clear_color;
    try {
        target_ = device.create_render_target(desc);
    } catch (const std::exception&) {
        // A refusal is a value (ADR-025 boundary): the frame paints the direct path instead.
        target_.reset();
    }
    fallback = target_ == nullptr;
    return target_.get();
}

} // namespace tessera::app::detail
