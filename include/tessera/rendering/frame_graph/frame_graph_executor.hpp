// SPDX-License-Identifier: MIT
//
// Recording a compiled frame graph (ADR-146, issue #1854). Landing 1 walks the ordered live passes
// and calls each pass's record callback with the frame's command list; transitions, transient
// bindings and queue edges are added by the later graph landings without changing this entry point.

#pragma once

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/rhi/device.hpp"

namespace tessera::rendering::frame_graph {

struct FrameGraphPassContext {
    rhi::CommandList* commands = nullptr;
    PassId pass{};
};

// Records every pass of `plan` in compile order into `commands`. Returns false when the plan is
// invalid or a pass has no record callback (validation normally rejects that at declaration). A
// pass callback records RHI commands directly; it must not mutate graph or scene state.
[[nodiscard]] bool record_frame_graph(const CompiledFrameGraph& plan, rhi::CommandList& commands);

} // namespace tessera::rendering::frame_graph
