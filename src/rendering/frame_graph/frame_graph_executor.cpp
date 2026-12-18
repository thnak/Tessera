// SPDX-License-Identifier: MIT

#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"

namespace tessera::rendering::frame_graph {

bool record_frame_graph(const CompiledFrameGraph& plan, rhi::CommandList& commands) {
    if (!plan.valid()) {
        return false;
    }
    for (const CompiledPass& pass : plan.passes()) {
        if (pass.record == nullptr) {
            return false;
        }
        FrameGraphPassContext context{&commands, pass.source};
        pass.record(pass.user, context);
    }
    return true;
}

} // namespace tessera::rendering::frame_graph
