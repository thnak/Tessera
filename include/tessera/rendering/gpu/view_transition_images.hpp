// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/offscreen_target_pool.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstdint>
#include <memory>

namespace tessera::rendering::gpu {

// The two window-sized images of a view transition (docs/specs/view-transitions-v1.md sections 4
// and 9): A, the old UI captured from the last presented frame, and B, the new UI rendered
// offscreen. Both are exact-size render targets at display size times DPR.
//
// Memory is charged to the frame's OffscreenTargetPool, so the pool's byte cap bounds view
// transitions together with every other layer, and release() hands the targets back through
// OffscreenTargetPool::retire(): a target is destroyed only once the frames that may still read it
// have rotated. Nothing here waits on a fence or on device idle, so the UI thread never blocks.
//
// Single-threaded: call from the UI thread, like the pool.
class ViewTransitionImages {
public:
    // `pool` is borrowed and must outlive this; null makes acquire() refuse (no layer memory).
    explicit ViewTransitionImages(OffscreenTargetPool* pool);
    ~ViewTransitionImages();

    ViewTransitionImages(const ViewTransitionImages&) = delete;
    ViewTransitionImages& operator=(const ViewTransitionImages&) = delete;

    // Creates A and B at `extent`. False, creating nothing and charging nothing, when images are
    // already held, the extent is empty, there is no pool, or the pool's byte cap refuses both.
    [[nodiscard]] bool acquire(rhi::Extent2D extent);

    // Gives both targets to the pool to retire behind the last frame that used them. Safe to call
    // when nothing is held.
    void release();
    // Destroys both at once. The caller states that no frame in flight reads them (the window
    // drained its work), as for OffscreenTargetPool::trim(true).
    void release_complete();

    [[nodiscard]] bool held() const {
        return old_ != nullptr;
    }
    [[nodiscard]] rhi::Extent2D extent() const {
        return extent_;
    }
    [[nodiscard]] rhi::RenderTarget* old_image() const {
        return old_.get();
    }
    [[nodiscard]] rhi::RenderTarget* new_image() const {
        return new_.get();
    }
    // Bytes charged for A plus B (zero when nothing is held).
    [[nodiscard]] std::uint64_t bytes() const {
        return bytes_;
    }

    // Content state, so a compose never samples a target that holds nothing.
    [[nodiscard]] bool old_captured() const {
        return old_captured_;
    }
    [[nodiscard]] bool new_rendered() const {
        return new_rendered_;
    }
    void mark_old_captured() {
        old_captured_ = true;
    }
    void mark_new_rendered() {
        new_rendered_ = true;
    }
    // Records that frame `frame_index` (the pool's frame counter) reads or writes the images; the
    // retirement point of release().
    void note_used(std::uint64_t frame_index);

    // Lifetime counters for tests and diagnostics.
    [[nodiscard]] std::uint64_t acquired_total() const {
        return acquired_total_;
    }
    [[nodiscard]] std::uint64_t refused_total() const {
        return refused_total_;
    }
    [[nodiscard]] std::uint64_t released_total() const {
        return released_total_;
    }

private:
    void drop(bool immediate);

    OffscreenTargetPool* pool_ = nullptr;
    std::unique_ptr<rhi::RenderTarget> old_;
    std::unique_ptr<rhi::RenderTarget> new_;
    rhi::Extent2D extent_;
    std::uint64_t bytes_ = 0;
    std::uint64_t last_used_frame_ = 0;
    bool old_captured_ = false;
    bool new_rendered_ = false;
    std::uint64_t acquired_total_ = 0;
    std::uint64_t refused_total_ = 0;
    std::uint64_t released_total_ = 0;
};

} // namespace tessera::rendering::gpu
