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
    // stays valid until the next get()/invalidate(). A hit re-binds each compiled pass's `user`
    // pointer from `graph`: the plan shape is cached, the per-frame pass contexts are not part of
    // the CompileKey and must never be a pointer into a previous frame.
    [[nodiscard]] std::expected<const CompiledFrameGraph*, FrameGraphError>
    get(const FrameGraph& graph, const CompileDesc& desc);

    void invalidate() noexcept {
        cached_ = false;
    }
    [[nodiscard]] bool cached() const noexcept {
        return cached_;
    }
    // Whether the last get() returned the cached plan (a diagnostics input; false before any get).
    [[nodiscard]] bool last_hit() const noexcept {
        return last_hit_;
    }
    // The plan of the last successful get(); its validity is the caller's contract.
    [[nodiscard]] const CompiledFrameGraph& plan() const noexcept {
        return plan_;
    }

private:
    CompiledFrameGraph plan_;
    bool cached_ = false;
    bool last_hit_ = false;
};

} // namespace tessera::rendering::frame_graph
