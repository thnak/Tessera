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

#include "tessera/rendering/redraw_plan.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"

#include <cstdint>
#include <memory>
#include <optional>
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

    // --- partial redraw (follow-up 2) --------------------------------------------------------
    // The target holds the previous presented frame only while every frame since its creation was
    // painted into it. A frame that took another path (scaled, glass, MSAA, the direct path), a
    // replacement, a reset or a release invalidates it; a composite frame marks it painted.
    void invalidate() {
        content_valid_ = false;
    }
    void mark_painted() {
        content_valid_ = target_ != nullptr;
    }
    [[nodiscard]] bool content_valid() const {
        return content_valid_;
    }
    // True when this frame may replay only the plan's regions over the previous frame: the target
    // is valid, the host did not ask for a full repaint, and the plan is partial and non-empty.
    [[nodiscard]] bool partial_allowed(const rendering::RedrawPlan& plan, bool full_repaint) const {
        return content_valid_ && !full_repaint && !plan.full_redraw && !plan.scissors.empty();
    }
    // Maps the host's partial plan to this target's device pixels into a reused plan. The window's
    // frame pipeline runs at dpi 1, so its regions are CSS pixels snapped to the CSS grid; each is
    // scaled by `device_scale`, rounded outward and clamped to `extent`. Rounding can make two
    // disjoint regions touch or overlap, which the renderer's per-region clip does not allow, so
    // that case returns false and the frame redraws in full.
    [[nodiscard]] bool map_plan(const rendering::RedrawPlan& plan, float device_scale,
                                rhi::Extent2D extent);
    [[nodiscard]] const rendering::RedrawPlan& device_plan() const {
        return device_plan_;
    }
    // The paint-pass cull rect of a partial plan: the union of its device-pixel scissors in the
    // scene's logical coordinates (`device_scale` > 0), the same rule the frame pipeline uses.
    [[nodiscard]] static rhi::Rect damage_cull_rect(const rendering::RedrawPlan& plan,
                                                    float device_scale);

    // Test and diagnostics seam: a blocking readback of the target (RGBA in the target's format,
    // rows tightly packed). Submits and waits, so it is never called on a frame path. Nullopt when
    // there is no target.
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> read_back(rhi::Device& device) const;
    [[nodiscard]] rhi::RenderTarget* get() const {
        return target_.get();
    }

private:
    bool copy_supported_ = false;
    std::unique_ptr<rhi::RenderTarget> target_;
    std::vector<std::unique_ptr<rhi::RenderTarget>> retired_;
    bool content_valid_ = false;
    rendering::RedrawPlan device_plan_;
};

} // namespace tessera::app::detail
