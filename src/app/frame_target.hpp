// SPDX-License-Identifier: MIT
//
// The window's persistent frame target (ADR-083, follow-up 1). With `runtime.frameTarget` on, a
// frame that would paint straight into the acquired swapchain image paints into this one
// window-owned target instead, and the same submission copies it into the image
// (CommandList::copy_target_region, RHI 1.25). Partial plans replay only their regions over the
// previous frame (follow-up 2). The composite copies only what the acquired image misses
// (composite_damage.hpp) once the retention canary (retention_canary.hpp) has verified that the
// driver keeps an image's contents between presents; until then, and after it fails, it copies the
// whole target (follow-up 3).
//
// One target, not one per frame slot: every frame is recorded on the one graphics queue, and the
// backend orders a frame's first write after the previous frame's copy read with a pipeline barrier
// (the "recycling" transition of a cleared pass), so no CPU wait is needed (ADR-021). A target that
// must be replaced (the presented extent or format changed) may still be read by a frame in flight,
// so it is retired, not destroyed, and released once no frame is in flight.

#pragma once

#include "composite_damage.hpp"
#include "retention_canary.hpp"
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

    // A new presentation generation: the copy and readback capabilities are re-read, every target,
    // retired ones included, belongs to the old generation and is released, and the retention
    // canary starts over. The caller guarantees no frame of the old generation is still in flight
    // (recovery and teardown drain or abandon them first).
    void reset(bool copy_supported, bool readback_supported, std::uint32_t image_count);
    // The swapchain was recreated (a resize answered OutOfDate): its images hold nothing the window
    // wrote, so each starts full. The canary keeps a verdict it already reached.
    void reset_images(std::uint32_t image_count);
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

    // Drops the targets (current and retired). The image bookkeeping and the canary stay.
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
    // True when the host's plan for this frame is partial: no full repaint was asked for and the
    // plan is partial and non-empty. The frame replays only its regions if the target is also
    // valid.
    [[nodiscard]] static bool plan_partial(const rendering::RedrawPlan& plan, bool full_repaint) {
        return !full_repaint && !plan.full_redraw && !plan.scissors.empty();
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

    // --- composite (follow-up 3) -------------------------------------------------------------
    struct CompositeResult {
        bool damage_only = false; // copied only the regions the image missed
        bool probed = false;      // carried a retention canary probe
    };
    // Copies the painted target into the acquired `image` (index `image_index`) in `commands`.
    // `partial` says the frame replayed device_plan() only; any other frame changed the whole
    // target. `region` is the window-sized top-left region the canary may probe, `slot` the frame
    // slot the list will occupy. Marks the target painted.
    CompositeResult composite(rhi::Device& device, rhi::CommandList& commands,
                              const rhi::RenderTarget& image, std::uint32_t image_index,
                              bool partial, rhi::Extent2D region, std::size_t slot);
    // A frame wrote `image_index` without the target (painted directly, or through the scaled,
    // glass or 4x path): the target falls behind and every other image misses the whole frame.
    void note_direct(std::uint32_t image_index);
    // The frame in `slot` completed on the GPU (polled before the slot is reused).
    void frame_completed(std::size_t slot) {
        canary_.complete(slot);
    }
    [[nodiscard]] const RetentionCanary& canary() const {
        return canary_;
    }

    // Test and diagnostics seam: a blocking readback of the target (RGBA in the target's format,
    // rows tightly packed). Submits and waits, so it is never called on a frame path. Nullopt when
    // there is no target.
    [[nodiscard]] std::optional<std::vector<std::uint8_t>> read_back(rhi::Device& device) const;
    [[nodiscard]] rhi::RenderTarget* get() const {
        return target_.get();
    }

private:
    bool copy_supported_ = false;
    bool readback_supported_ = false;
    CompositeDamage damage_;
    RetentionCanary canary_;
    std::unique_ptr<rhi::RenderTarget> target_;
    std::vector<std::unique_ptr<rhi::RenderTarget>> retired_;
    bool content_valid_ = false;
    rendering::RedrawPlan device_plan_;
};

} // namespace tessera::app::detail
