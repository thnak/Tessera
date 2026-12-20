// SPDX-License-Identifier: MIT
//
// App-facing underlay and overlay hooks on the window frame (ADR-146 landing 4, issue #1850). A
// hook records its own RHI commands into a frame-graph pass that runs before (underlay) or after
// (overlay) the UI paint pass, on the window's device, with the frame target declared as the pass's
// resource so the graph derives the target's states and transitions. The hooks are the app-level
// RHI seam, not the node-level `NodePaintHook`: a hook sees the frame, not a scene node.
//
// The raw-API escape (a hook handed a native command buffer outside the graph) is deliberately not
// part of this landing; see docs/design/gpu/frame-graph.md.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

#include <cstdint>
#include <span>

namespace tessera::rendering::rhi {
class CommandList;
class Device;
class RenderTarget;
} // namespace tessera::rendering::rhi

namespace tessera::app {

// How the hook leaves the frame target, and therefore which abstract state the frame graph declares
// for its pass's write. `ColorAttachment`: the hook renders into the target (opens its own
// render pass; a Clear load op clears what it covers). `TransferWrite`: the hook only writes
// transfer commands (copies/blits into the target), so the graph transitions it to TransferDst
// first. A hook that does both declares `ColorAttachment`; the backend still tracks the transfer
// commands it records.
enum class FrameLayerUsage : std::uint8_t { ColorAttachment, TransferWrite };

// What a hook is handed while its graph pass is recorded. Every reference is borrowed for the call
// only; the hook must not keep one. The target is the frame target the UI pass paints into (the
// persistent frame target, the scaled/MSAA target, or the acquired swapchain image when the frame
// paints directly); the graph has already declared and transitioned it to the hook's usage state.
//
// `partial` is true on a damage-only repaint over the persistent frame target and `damage` then
// holds the target-pixel regions this frame repaints (`damage` is empty when the whole target is
// repainted). An underlay that clears must clear only those regions on a partial frame, or it
// destroys the undamaged pixels the UI pass will not repaint. An empty `damage` on a non-partial
// frame means the hook may clear the whole target.
//
// The hook owns any additional RHI resources it creates (pipelines, buffers, its own targets) and
// must keep them alive until the submission completes; it must not create them per frame.
struct FrameLayerContext {
    rendering::rhi::Device& device;
    rendering::rhi::CommandList& commands;
    rendering::rhi::RenderTarget& target;
    // The window-sized region of the target: on an oversized swapchain the target is larger than
    // the window, and the frame is presented 1:1 from the target's top-left corner.
    rendering::rhi::Extent2D presented{};
    // The color the UI pass would clear to when no underlay is registered (the canvas or the
    // translucent clear). An underlay that wants that background clears to it.
    rendering::rhi::Color clear_color{};
    bool partial = false;
    std::span<const rendering::rhi::Scissor> damage{};
};

// One underlay or overlay registration. `record` is called once per painted frame, inside the
// graph's underlay (before the UI pass) or overlay (after it) pass; `wants_frame` is polled once
// per driver iteration before the frame decision, and true requests a frame. A hook with no
// `record` is inactive: it declares no pass, is polled not at all, and the frame is exactly the
// plain configuration. A hook whose `wants_frame` stays false never causes a frame, so a static UI
// with a hook registered still presents zero frames.
struct FrameLayerHook {
    FrameLayerUsage usage = FrameLayerUsage::ColorAttachment;
    void (*record)(void* user, const FrameLayerContext& context) = nullptr;
    bool (*wants_frame)(void* user) = nullptr;
    void* user = nullptr;

    [[nodiscard]] bool active() const noexcept {
        return record != nullptr;
    }
};

} // namespace tessera::app
