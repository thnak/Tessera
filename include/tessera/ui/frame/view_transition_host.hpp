// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/diagnostics/log.hpp"
#include "tessera/rendering/gpu/view_transition_compose.hpp"
#include "tessera/rendering/gpu/view_transition_images.hpp"
#include "tessera/ui/animation/view_transition.hpp"

#include <cstdint>

namespace tessera::ui::frame {

// The host side of the view-transition compositor (docs/specs/view-transitions-v1.md sections 4,
// 8 and 9; issue #1810): it joins the UI-side state machine (animation::ViewTransitionController)
// to the GPU-side images and compose pass (rendering::gpu::ViewTransitionCompositor), and keeps the
// rendering layer free of any UI type.

// The controller's texture seam over the pooled images. acquire() takes both images from the
// pool (false when the pool's byte cap refuses, which the controller turns into a `budget` skip);
// release() retires them behind the frames in flight, so it never waits.
class GpuViewTransitionTextures final : public animation::ViewTransitionTextures {
public:
    explicit GpuViewTransitionTextures(rendering::gpu::ViewTransitionImages& images)
        : images_(&images) {}

    bool acquire(std::uint32_t width_px, std::uint32_t height_px) override {
        return images_->acquire(rendering::rhi::Extent2D{width_px, height_px});
    }
    void release() override {
        images_->release();
    }

private:
    rendering::gpu::ViewTransitionImages* images_ = nullptr;
};

// What the renderer does for this frame because of the transition.
enum class ViewTransitionFrameKind : std::uint8_t {
    // No transition work: nothing is drawn because of it. A static scene stays at zero presents.
    Idle,
    // A composed window image just ended early: draw the committed new UI directly, full damage.
    Direct,
    // Composing: capture (first frame), render B, compose.
    Compose,
};

struct ViewTransitionFramePlan {
    ViewTransitionFrameKind kind = ViewTransitionFrameKind::Idle;
    // First composed frame: copy the last presented frame into A before anything clears it.
    bool capture_old = false;
    // No SDF clip pipeline could run the circle reveal, so it is composed as a cross-fade with the
    // same progress; the diagnostics count it.
    bool degraded_effect = false;
    rendering::gpu::ViewTransitionComposePlan compose;
};

// Reads the controller's pseudo tree (CSS px) into a device-pixel compose plan. Pure. When a layer
// asks for a circle clip and `circle_clip_supported` is false, the plan degrades to a cross-fade
// with the same progress (`degraded_effect` = true) instead of guessing a mask.
ViewTransitionFramePlan
plan_view_transition_frame(const animation::ViewTransitionController& controller,
                           const rendering::gpu::ViewTransitionImages& images, float dpi_scale,
                           bool circle_clip_supported = false);

// Records step 1 when the plan asks for it. A capture that cannot run ends the transition with
// `Capture` (the new UI is drawn directly) and returns false.
bool capture_view_transition_old(animation::ViewTransitionController& controller,
                                 rendering::gpu::ViewTransitionCompositor& compositor,
                                 const ViewTransitionFramePlan& plan,
                                 rendering::rhi::CommandList& commands,
                                 const rendering::rhi::RenderTarget& presented);

// Records step 3. A compose that cannot run ends the transition with `Capture` and returns false;
// the frame pass is reopened either way.
bool compose_view_transition_frame(animation::ViewTransitionController& controller,
                                   rendering::gpu::ViewTransitionCompositor& compositor,
                                   const ViewTransitionFramePlan& plan,
                                   const rendering::gpu::GlassCompositor::FrameContext& frame);

// Writes one structured record per ended transition (ADR-022): code, skip reason, effect-free
// facts only (bytes, limit, composed frames); pixel contents are never logged. A budget or capture
// skip is a Warn, the rest Debug. Call once per tick; `logger` may be null.
class ViewTransitionReporter {
public:
    static constexpr const char* kSkippedCode = "TESSERA_VIEW_TRANSITION_SKIPPED";
    static constexpr const char* kFinishedCode = "TESSERA_VIEW_TRANSITION_FINISHED";

    explicit ViewTransitionReporter(diagnostics::Logger* logger)
        : logger_(logger) {}

    // True when it wrote a record this call.
    bool observe(const animation::ViewTransitionController& controller, std::uint64_t frame);

    [[nodiscard]] std::uint64_t budget_skips() const {
        return budget_skips_;
    }

private:
    diagnostics::Logger* logger_ = nullptr;
    std::uint64_t seen_ = 0;
    std::uint64_t budget_skips_ = 0;
};

} // namespace tessera::ui::frame
