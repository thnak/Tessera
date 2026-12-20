// SPDX-License-Identifier: MIT
//
// A compiled frame-graph plan (ADR-146, issue #1854): ordered live passes, resolved queues, the
// culled pass list and the compile key. Compile is pure and writes into reserved storage; the plan
// is cached by its key.

#pragma once

#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_types.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace tessera::rendering::frame_graph {

struct CompiledPass {
    PassId source{};
    PassKind kind = PassKind::Graphics;
    Queue queue =
        Queue::Graphics; // resolved: a Compute/Transfer request without capability is Graphics
    bool side_effect = false;
    bool self_managed = false;
    std::string_view name;
    FrameGraphPassRecord record = nullptr;
    void* user = nullptr;
    std::uint32_t read_offset = 0;
    std::uint32_t read_count = 0;
    std::uint32_t write_offset = 0;
    std::uint32_t write_count = 0;
    std::uint32_t transition_offset = 0;
    std::uint32_t transition_count = 0;
    // Index into CompiledFrameGraph::render_passes(), or kInvalidFrameGraphIndex when the pass is
    // not executor-managed (non-Graphics, no single color attachment, or not group-eligible).
    std::uint32_t render_pass = kInvalidFrameGraphIndex;
};

class CompiledFrameGraph {
public:
    explicit CompiledFrameGraph(FrameGraphLimits limits = {});

    CompiledFrameGraph(const CompiledFrameGraph&) = delete;
    CompiledFrameGraph& operator=(const CompiledFrameGraph&) = delete;

    // Compiles `graph` into this plan. On error the plan is marked invalid and the previous
    // contents must not be used. No allocation happens after construction.
    [[nodiscard]] std::expected<void, FrameGraphError> compile(const FrameGraph& graph,
                                                               const CompileDesc& desc);

    [[nodiscard]] bool valid() const noexcept {
        return valid_;
    }
    [[nodiscard]] const CompileKey& key() const noexcept {
        return key_;
    }
    [[nodiscard]] std::span<const CompiledPass> passes() const noexcept {
        return passes_;
    }
    [[nodiscard]] std::span<const ResourceAccess> reads(const CompiledPass& pass) const noexcept {
        return {reads_.data() + pass.read_offset, pass.read_count};
    }
    [[nodiscard]] std::span<const ResourceAccess> writes(const CompiledPass& pass) const noexcept {
        return {writes_.data() + pass.write_offset, pass.write_count};
    }
    [[nodiscard]] std::span<const ResourceTransition>
    transitions(const CompiledPass& pass) const noexcept {
        return {transitions_.data() + pass.transition_offset, pass.transition_count};
    }
    // Transitions from the last pass's end state to each resource's declared final state.
    [[nodiscard]] std::span<const ResourceTransition> terminal_transitions() const noexcept {
        return terminal_transitions_;
    }
    // One entry per live transient resource, sorted by first pass then resource id.
    [[nodiscard]] std::span<const TransientAllocation> transients() const noexcept {
        return transients_;
    }
    [[nodiscard]] std::span<const PassId> culled() const noexcept {
        return culled_;
    }
    // Executor-managed render-pass groups, in compiled pass order.
    [[nodiscard]] std::span<const RenderPassGroup> render_passes() const noexcept {
        return render_passes_;
    }
    // The declared resource descriptors in ResourceId order.
    [[nodiscard]] std::span<const ResourceDesc> resources() const noexcept {
        return resources_;
    }
    [[nodiscard]] bool resource_used(ResourceId id) const noexcept {
        return id.index < resource_used_.size() && resource_used_[id.index] != 0;
    }
    [[nodiscard]] std::uint32_t resource_count() const noexcept {
        return resource_count_;
    }
    // Diagnostics from the last successful compile.
    [[nodiscard]] std::uint32_t edge_count() const noexcept {
        return edge_count_;
    }
    // Re-binds each live pass's `user` pointer from `graph` (pass `source` ids are stable). A plan
    // cache hit reuses the cached shape across frames; the per-frame pass contexts are not part of
    // the CompileKey, so the caller must refresh them before recording.
    void rebind_pass_users(const FrameGraph& graph) noexcept;

private:
    [[nodiscard]] std::expected<void, FrameGraphError> add_edge(int from, int to);
    void derive_render_passes() noexcept;

    bool valid_ = false;
    CompileKey key_{};
    std::uint32_t resource_count_ = 0;
    std::uint32_t edge_count_ = 0;

    struct TransientInterval {
        ResourceId resource{};
        std::uint32_t first_pass = 0;
        std::uint32_t last_pass = 0;
    };

    std::vector<CompiledPass> passes_;
    std::vector<ResourceAccess> reads_;
    std::vector<ResourceAccess> writes_;
    std::vector<ResourceTransition> transitions_;
    std::vector<ResourceTransition> terminal_transitions_;
    std::vector<TransientAllocation> transients_;
    std::vector<PassId> culled_;
    std::vector<RenderPassGroup> render_passes_;
    std::vector<ResourceDesc> resources_;
    std::vector<std::uint8_t> resource_used_;

    // Workspace reserved at construction; sizes are reset on every compile.
    std::vector<std::uint8_t> live_;
    std::vector<int> last_writer_;
    std::vector<int> read_head_;
    std::vector<int> read_next_;
    std::vector<int> pass_reads_offset_;
    std::vector<int> producer_;
    std::vector<int> adj_head_;
    std::vector<std::uint32_t> indegree_;
    std::vector<int> edge_to_;
    std::vector<int> edge_next_;
    std::vector<int> order_;
    std::vector<int> stack_;
    // Transition and transient planning workspace, reserved at construction.
    std::vector<ResourceState> state_;
    std::vector<std::uint32_t> first_use_;
    std::vector<std::uint32_t> last_use_;
    std::vector<TransientInterval> intervals_;
};

} // namespace tessera::rendering::frame_graph
