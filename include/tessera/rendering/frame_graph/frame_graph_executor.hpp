// SPDX-License-Identifier: MIT
//
// Recording a compiled frame graph (ADR-146, issue #1854). Landing 1 walks the ordered live passes
// and calls each pass's record callback with the frame's command list; transitions, transient
// bindings and queue edges are added by the later graph landings without changing this entry point.

#pragma once

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/rhi/device.hpp"

#include <span>

namespace tessera::rendering::frame_graph {

// One RHI object bound to a graph resource id (index into the bindings span). Exactly one pointer
// must be set for a used resource, matching the resource's ResourceKind and descriptor.
struct FrameGraphResourceBinding {
    const rhi::RenderTarget* target = nullptr;
    const rhi::Texture* texture = nullptr;
    const rhi::Buffer* buffer = nullptr;
};

struct FrameGraphPassContext {
    rhi::CommandList* commands = nullptr;
    PassId pass{};
    // Executor-managed render pass group metadata; render_pass is kInvalidFrameGraphIndex for
    // passes whose callback owns its RHI pass/commands (Compute, Transfer, Present, Custom and
    // non-attachment Graphics passes).
    std::uint32_t render_pass = kInvalidFrameGraphIndex;
    bool render_pass_first = false;
    bool render_pass_last = false;
    ResourceId attachment{};
};

// Records every live pass of `plan` in compile order into `commands`, emitting the compiled
// per-pass and terminal transition batches through `CommandList::transition_resources()`.
// `bindings` is indexed by ResourceId and must cover every resource the live plan uses; `scratch`
// must hold at least the largest transition list in the plan (FrameGraphLimits::max_transitions
// is always enough). For each RenderPassGroup the executor opens one render pass around its
// passes; callbacks of executor-managed Graphics passes record commands inside that pass and must
// not call begin_render_pass/end_render_pass. Every other callback owns its RHI pass/commands.
// Returns false before recording anything when the plan is invalid, a binding is missing or
// mismatched, a transition is invalid, or `scratch` is too small. Never allocates; a pass callback
// must not mutate graph or scene state.
[[nodiscard]] bool record_frame_graph(const CompiledFrameGraph& plan, rhi::CommandList& commands,
                                      std::span<const FrameGraphResourceBinding> bindings,
                                      std::span<rhi::ResourceStateTransition> scratch);

} // namespace tessera::rendering::frame_graph
