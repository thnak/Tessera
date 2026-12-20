// SPDX-License-Identifier: MIT

#include "tessera/rendering/frame_graph/frame_graph_plan_cache.hpp"

namespace tessera::rendering::frame_graph {

std::expected<const CompiledFrameGraph*, FrameGraphError>
FrameGraphPlanCache::get(const FrameGraph& graph, const CompileDesc& desc) {
    if (cached_ && plan_.valid() && plan_.key() == desc.key) {
        last_hit_ = true;
        plan_.rebind_pass_users(graph);
        return &plan_;
    }
    last_hit_ = false;
    cached_ = false;
    const auto compiled = plan_.compile(graph, desc);
    if (!compiled) {
        return std::unexpected(compiled.error());
    }
    cached_ = true;
    return &plan_;
}

} // namespace tessera::rendering::frame_graph
