// SPDX-License-Identifier: MIT

#include "frame_target.hpp"

#include <exception>
#include <utility>

namespace tessera::app::detail {

void FrameTarget::reset(bool copy_supported) {
    copy_supported_ = copy_supported;
    release();
}

void FrameTarget::release() {
    target_.reset();
    retired_.clear();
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
