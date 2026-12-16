// SPDX-License-Identifier: MIT
//
// The two images of a view transition (issue #1810). See view_transition_images.hpp.

#include "tessera/rendering/gpu/view_transition_images.hpp"

#include <algorithm>
#include <utility>

namespace tessera::rendering::gpu {
namespace {

std::unique_ptr<rhi::RenderTarget> make_image(OffscreenTargetPool& pool, rhi::Extent2D extent) {
    rhi::RenderTargetDesc desc;
    desc.extent = extent;
    desc.format = pool.format();
    desc.clear_color = {0.0f, 0.0f, 0.0f, 0.0f};
    desc.load_op = rhi::LoadOp::Clear;
    desc.store_op = rhi::StoreOp::Store;
    return pool.device().create_render_target(desc);
}

} // namespace

ViewTransitionImages::ViewTransitionImages(OffscreenTargetPool* pool)
    : pool_(pool) {}

ViewTransitionImages::~ViewTransitionImages() {
    // Destruction is the owner's statement that the device is idle or gone, as for the pool.
    drop(true);
}

bool ViewTransitionImages::acquire(rhi::Extent2D extent) {
    if (held()) {
        ++refused_total_;
        return false;
    }
    if (pool_ == nullptr || extent.width == 0 || extent.height == 0) {
        ++refused_total_;
        return false;
    }
    const std::uint64_t bytes = 2ull * pool_->bytes_for(extent);
    if (!pool_->charge(bytes)) {
        ++refused_total_;
        return false;
    }
    old_ = make_image(*pool_, extent);
    new_ = make_image(*pool_, extent);
    extent_ = extent;
    bytes_ = bytes;
    last_used_frame_ = 0;
    old_captured_ = false;
    new_rendered_ = false;
    ++acquired_total_;
    return true;
}

void ViewTransitionImages::note_used(std::uint64_t frame_index) {
    last_used_frame_ = std::max(last_used_frame_, frame_index);
}

void ViewTransitionImages::release() {
    drop(false);
}

void ViewTransitionImages::release_complete() {
    drop(true);
}

void ViewTransitionImages::drop(bool immediate) {
    if (!held()) {
        return;
    }
    ++released_total_;
    if (immediate) {
        pool_->refund(bytes_);
        old_.reset();
        new_.reset();
    } else {
        // Each target carries half the charge; both wait for the same frame.
        const std::uint64_t half = bytes_ / 2;
        pool_->retire(std::move(old_), last_used_frame_, half);
        pool_->retire(std::move(new_), last_used_frame_, bytes_ - half);
    }
    old_.reset();
    new_.reset();
    extent_ = {};
    bytes_ = 0;
    old_captured_ = false;
    new_rendered_ = false;
}

} // namespace tessera::rendering::gpu
