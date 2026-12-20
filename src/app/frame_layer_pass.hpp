// SPDX-License-Identifier: MIT
//
// The underlay/overlay graph passes of the window frame (ADR-146 landing 4, issue #1850). Kept
// apart from WindowHost::Impl so the pass declaration and its record trampoline are testable on the
// null backend without a window, a swapchain or a Vulkan device.

#pragma once

#include "tessera/app/frame_layer_hook.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <cstddef>
#include <expected>
#include <span>
#include <string_view>

namespace tessera::app::detail {

namespace fg = tessera::rendering::frame_graph;
namespace rhi = tessera::rendering::rhi;

// The per-frame state of one layer pass. `hook` is the registered callback (borrowed for the
// frame); the rest is bound after the swapchain image is acquired, before the plan is recorded.
struct FrameLayerPassState {
    const FrameLayerHook* hook = nullptr;
    rhi::Device* device = nullptr;
    rhi::RenderTarget* target = nullptr;
    rhi::Extent2D presented{};
    rhi::Color clear_color{};
    bool partial = false;
    std::span<const rhi::Scissor> damage{};
};

// The graph callback: builds the FrameLayerContext and calls the registered hook. A no-op when the
// hook is absent (the pass is not declared in that case, but a plan cached from a frame with a hook
// must never call a cleared one).
void frame_layer_pass_entry(void* user, const fg::FrameGraphPassContext& context);

// Declares the layer pass when `state.hook` is active, writing `paint_resource` in the state the
// hook's usage names; returns an invalid PassId when the hook is absent. Declaration order plus the
// write/write edges the compiler derives place the pass before or after the UI paint pass.
[[nodiscard]] std::expected<fg::PassId, fg::FrameGraphError>
add_frame_layer_pass(fg::FrameGraph& builder, FrameLayerPassState& state, std::string_view name,
                     fg::ResourceId paint_resource);

} // namespace tessera::app::detail
