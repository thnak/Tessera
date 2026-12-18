// SPDX-License-Identifier: MIT
//
// The window driver's per-window view-transition driver (issue #1810). Split out of
// window_impl.hpp so the WindowHost::Impl definition stays inside its file-size budget; the
// implementation is window_view_transition.cpp.

#pragma once

#include "window_impl.hpp"

#include <cstdint>
#include <memory>

namespace tessera::rendering::gpu {
class GlassCompositor;
class ViewTransitionCompositor;
class ViewTransitionImages;
} // namespace tessera::rendering::gpu

namespace tessera::ui::animation {
class ViewTransitionController;
} // namespace tessera::ui::animation

namespace tessera::ui::frame {
class GpuViewTransitionTextures;
class ViewTransitionReporter;
} // namespace tessera::ui::frame

namespace tessera::app {

// Builds and drives the transition on the current device generation: a dedicated bounded pool for
// the two images, the optional SDF clip pipeline, the controller and the structured reporter.
// Declaration order of the ownership members is dependency order for destruction: the
// reporter/controller go before the textures they hold, which go before the compositor, images and
// glass compositor/pool they are built on.
struct WindowHost::Impl::ViewTransition {
    explicit ViewTransition(WindowHost::Impl& source);
    ~ViewTransition();
    ViewTransition(const ViewTransition&) = delete;
    ViewTransition& operator=(const ViewTransition&) = delete;

    void init();
    void release();
    // Refreshes the controller's window facts, then ticks it at a frame boundary. `visible` false
    // models a paused/hidden window (the controller skips with `hidden`). Requests a full repaint
    // for a composed frame/direct redraw and keeps the loop awake while composing.
    void sync_environment(bool visible);
    void tick(double now_seconds, bool visible);
    // Resolves a transition the host aborted inside the frame path at the current tick boundary.
    void resolve_abort();
    // Aborts a composing transition with the `capture` skip and resolves its completions.
    void abort_capture();
    // True while the controller needs a tick or has deferred completions to resolve.
    [[nodiscard]] bool due() const noexcept;
    [[nodiscard]] bool composing() const noexcept;
    [[nodiscard]] bool needs_frames() const noexcept;
    // True when every in-flight command list can be reused (empty or complete).
    [[nodiscard]] bool no_frame_in_flight() const noexcept;
    // Makes sure the persistent frame target is readable, single-sample, matches the images and
    // holds the previous presented frame when a capture is needed. False ends the transition with
    // the `capture` skip (the caller draws the new UI directly).
    [[nodiscard]] bool prepare_target(rhi::Extent2D presented, rhi::TextureFormat format,
                                      rhi::Color clear_color);
    // Records the composed transition frame into `target` (the persistent frame target): capture A,
    // render the new UI into B and composite both through the plan's effect. False means the
    // transition was aborted with `capture` and the caller must paint the new UI directly.
    [[nodiscard]] bool record_frame(rhi::CommandList& commands, rhi::RenderTarget& target,
                                    rhi::TextureFormat format, rhi::Color clear_color);
    // Advances the transition pool once per submitted frame (its retirement rotation).
    void rotate();
    // Frees retired transition images once no frame is in flight (settled idle path).
    void trim();
    // Simulation time for the controller: the injected clock, or dt integrated per frame.
    [[nodiscard]] double now_seconds(double dt);
    [[nodiscard]] double clock_or_last() const;

    WindowHost::Impl& owner;
    std::unique_ptr<rendering::gpu::GlassCompositor> glass;
    std::unique_ptr<rendering::gpu::ViewTransitionImages> images;
    std::unique_ptr<rendering::gpu::ViewTransitionCompositor> compositor;
    std::unique_ptr<ui::frame::GpuViewTransitionTextures> textures;
    std::unique_ptr<ui::animation::ViewTransitionController> controller;
    std::unique_ptr<ui::frame::ViewTransitionReporter> reporter;
    std::uint64_t frame_index = 0;
    double now_s = 0.0;
    double last_now_s = 0.0;
    bool has_pointer = false;
    float pointer_x = 0.0f;
    float pointer_y = 0.0f;
};

} // namespace tessera::app
