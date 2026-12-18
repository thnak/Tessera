// SPDX-License-Identifier: MIT
//
// Compile-plan cache (ADR-146, issue #1854): recompiles only when the CompileKey changes.

#pragma once

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"

#include <expected>

namespace tessera::rendering::frame_graph {

class FrameGraphPlanCache {
public:
    explicit FrameGraphPlanCache(FrameGraphLimits limits = {})
        : plan_(limits) {}

    FrameGraphPlanCache(const FrameGraphPlanCache&) = delete;
    FrameGraphPlanCache& operator=(const FrameGraphPlanCache&) = delete;

    // Returns the cached plan when its key equals `desc.key`, else compiles a new one. The pointer
    // stays valid until the next get()/invalidate().
    [[nodiscard]] std::expected<const CompiledFrameGraph*, FrameGraphError>
    get(const FrameGraph& graph, const CompileDesc& desc);

    void invalidate() noexcept {
        cached_ = false;
    }
    [[nodiscard]] bool cached() const noexcept {
        return cached_;
    }

private:
    CompiledFrameGraph plan_;
    bool cached_ = false;
};

} // namespace tessera::rendering::frame_graph
