// SPDX-License-Identifier: MIT
//
// The window driver's per-window view-transition driver (issues #1810, #1811). The host's own
// controller owns the lifecycle (split update/capture inside `AppHost::begin_frame`, shared-element
// pairing, skip rules); this driver supplies what only a window knows: the GPU capture and compose
// renderer (`ViewTransitionGpu`, root pair plus shared-element groups), the window facts, the
// frame rotation, the structured reporter and the capture command lists. Split out of
// window_impl.hpp so the WindowHost::Impl definition stays inside its file-size budget; the
// implementation is window_view_transition.cpp.

#pragma once

#include "tessera/app/host_frame.hpp"
#include "tessera/appfw/view_transition_host.hpp"
#include "window_impl.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace tessera::app {
class ViewTransitionGpu;
} // namespace tessera::app

namespace tessera::ui::animation {
class ViewTransitionController;
} // namespace tessera::ui::animation

namespace tessera::ui::frame {
class ViewTransitionReporter;
} // namespace tessera::ui::frame

namespace tessera::app {

// Builds and drives the transition renderer on the current device generation. Declaration order of
// the ownership members is dependency order for destruction: the capture lists and the reporter go
// before the renderer. The device group owns the pipelines, null until pre-warmed (ADR-145).
struct WindowHost::Impl::ViewTransition final : appfw::ViewTransitionHost {
    explicit ViewTransition(WindowHost::Impl& source);
    ~ViewTransition() override;
    ViewTransition(const ViewTransition&) = delete;
    ViewTransition& operator=(const ViewTransition&) = delete;

    // ViewTransitionHost (ADR-151): the service a compiled handler's `startViewTransition` calls.
    void start(std::function<void()> update,
               const ui::animation::ViewTransitionSpec& spec) override;

    void init();
    void release();
    // Waits for the submitted capture lists until `deadline` (steady seconds), then drops them.
    // Teardown and device replacement only: the frame fences do not cover these lists.
    void drain_captures(double deadline);
    static void flush_vectors(void* context);

    // The one place the window begins a host frame: refreshes the window facts, rotates the
    // transition pool and begins the host frame (whose controller runs the capture hooks), then
    // reports skips. With no driver it is just `host->begin_frame`.
    [[nodiscard]] static HostFrame begin_host_frame(WindowHost::Impl& owner, double dt,
                                                    double alpha);
    // A paused/hidden window runs no frame; resolves a running transition with `hidden`.
    void tick_hidden();
    // True while the controller needs a tick or has deferred completions to resolve.
    [[nodiscard]] bool due() const noexcept;
    [[nodiscard]] bool composing() const noexcept;
    [[nodiscard]] bool needs_frames() const noexcept;
    // Ends a composing transition with the `capture` skip (the caller paints the new UI directly).
    void abort_capture();
    // Submits the capture command lists the host frame recorded (old/new root and group images) so
    // they run before the frame that composes them, and retires the ones that finished.
    void flush_captures();
    // True while a submitted capture list may still be rendering into transition images. The
    // pool's frame proof does not cover these lists (they are not tied to the frame fences), so
    // nothing they touch may be retired or trimmed until they finish.
    [[nodiscard]] bool captures_pending() const;
    // True when this frame's composite hides the whole window, so the UI need not be painted.
    [[nodiscard]] bool covers_window();
    // Records the root pair and every group over the painted new UI, or, with `painted` false
    // (after covers_window()), as the first thing in the target. False aborts the transition with
    // `capture`.
    [[nodiscard]] bool compose(rhi::CommandList& commands, const rhi::RenderTarget& target,
                               const rhi::RenderTargetDesc& desc, bool painted = true);
    // Frees retired transition images once no frame is in flight (settled idle path).
    void trim();

    WindowHost::Impl& owner;
    std::unique_ptr<ViewTransitionGpu> gpu;
    std::unique_ptr<ui::frame::ViewTransitionReporter> reporter;
    std::vector<std::unique_ptr<rhi::CommandList>> captures;
    // Frames submitted since the driver was built (the retire clock, see begin_host_frame).
    std::uint64_t frame_index = 0;
    bool has_pointer = false;
    float pointer_x = 0.0f;
    float pointer_y = 0.0f;
};

} // namespace tessera::app
