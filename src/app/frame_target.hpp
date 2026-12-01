// SPDX-License-Identifier: MIT
//
// The window's persistent frame target (ADR-083, follow-up 1). With `runtime.frameTarget` on, a
// frame that would paint straight into the acquired swapchain image paints into this one
// window-owned target instead, and the same submission copies it into the image
// (CommandList::copy_target_region, RHI 1.25). This slice keeps every frame a full redraw and
// copies the whole target; partial redraw and the damage-only composite are the next slices.
//
// One target, not one per frame slot: every frame is recorded on the one graphics queue, and the
// backend orders a frame's first write after the previous frame's copy read with a pipeline barrier
// (the "recycling" transition of a cleared pass), so no CPU wait is needed (ADR-021). A target that
// must be replaced (the presented extent or format changed) may still be read by a frame in flight,
// so it is retired, not destroyed, and released once no frame is in flight.

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"

#include <memory>
#include <vector>

namespace tessera::app::detail {

namespace rhi = tessera::rendering::rhi;

class FrameTarget {
public:
    FrameTarget() = default;
    FrameTarget(const FrameTarget&) = delete;
    FrameTarget& operator=(const FrameTarget&) = delete;

    // A new presentation generation: the copy capability is re-read and every target, retired ones
    // included, belongs to the old generation and is released. The caller guarantees no frame of
    // the old generation is still in flight (recovery and teardown drain or abandon them first).
    void reset(bool copy_supported);
    [[nodiscard]] bool copy_supported() const {
        return copy_supported_;
    }

    // The target for a frame presented at `extent` in `format`: reused while both match, else
    // replaced (the old one retired). Null when the backend refuses; `fallback` is then set and the
    // caller paints the direct path for this frame.
    [[nodiscard]] rhi::RenderTarget* ensure(rhi::Device& device, rhi::Extent2D extent,
                                            rhi::TextureFormat format, rhi::Color clear_color,
                                            bool& fallback);

    // Releases retired targets when `no_frame_in_flight` (every slot completed or empty).
    void collect(bool no_frame_in_flight);
    [[nodiscard]] std::size_t retired_count() const {
        return retired_.size();
    }

    void release();

private:
    bool copy_supported_ = false;
    std::unique_ptr<rhi::RenderTarget> target_;
    std::vector<std::unique_ptr<rhi::RenderTarget>> retired_;
};

} // namespace tessera::app::detail
