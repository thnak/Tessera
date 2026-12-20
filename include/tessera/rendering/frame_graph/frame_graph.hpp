// SPDX-License-Identifier: MIT
//
// The frame-graph builder (ADR-146, issue #1854): a caller-owned declaration of resources and
// passes with fixed capacities. Declaring never allocates once the reserved storage exists and
// never creates an RHI object.

#pragma once

#include "tessera/rendering/frame_graph/frame_graph_types.hpp"

#include <cstddef>
#include <expected>
#include <vector>

namespace tessera::rendering::frame_graph {

class FrameGraph {
public:
    // Reserves `limits` once; add_resource/add_pass return CapacityExceeded instead of growing.
    explicit FrameGraph(FrameGraphLimits limits = {});

    FrameGraph(const FrameGraph&) = delete;
    FrameGraph& operator=(const FrameGraph&) = delete;

    [[nodiscard]] std::expected<ResourceId, FrameGraphError> add_resource(const ResourceDesc& desc);
    [[nodiscard]] std::expected<PassId, FrameGraphError> add_pass(const PassDesc& desc);
    // Explicit execution edge: `before` must run before `after` regardless of declaration order.
    // Both passes must already exist; a cycle with resource edges is reported at compile.
    [[nodiscard]] std::expected<void, FrameGraphError> add_dependency(PassId before, PassId after);

    // Drops every declaration while keeping the reserved storage.
    void reset() noexcept;

    [[nodiscard]] std::size_t resource_count() const noexcept {
        return resources_.size();
    }
    [[nodiscard]] std::size_t pass_count() const noexcept {
        return passes_.size();
    }
    [[nodiscard]] std::size_t access_count() const noexcept {
        return reads_.size() + writes_.size();
    }
    [[nodiscard]] std::size_t dependency_count() const noexcept {
        return dependencies_.size() + explicit_edges_.size();
    }
    [[nodiscard]] const FrameGraphLimits& limits() const noexcept {
        return limits_;
    }

    [[nodiscard]] const ResourceDesc& resource(ResourceId id) const noexcept;
    [[nodiscard]] PassView pass(PassId id) const noexcept;
    [[nodiscard]] bool has_resource(ResourceId id) const noexcept {
        return id.index < resources_.size();
    }
    [[nodiscard]] bool has_pass(PassId id) const noexcept {
        return id.index < passes_.size();
    }

private:
    struct ExplicitEdge {
        PassId before{};
        PassId after{};
    };

    struct PassRecord {
        PassKind kind = PassKind::Graphics;
        Queue queue = Queue::Graphics;
        std::string_view name;
        bool side_effect = false;
        bool self_managed = false;
        std::uint32_t read_offset = 0;
        std::uint32_t read_count = 0;
        std::uint32_t write_offset = 0;
        std::uint32_t write_count = 0;
        std::uint32_t dependency_offset = 0;
        std::uint32_t dependency_count = 0;
        FrameGraphPassRecord record = nullptr;
        void* user = nullptr;
    };

    [[nodiscard]] std::expected<void, FrameGraphError> validate_pass(const PassDesc& desc) const;

    FrameGraphLimits limits_;
    std::vector<ResourceDesc> resources_;
    std::vector<PassRecord> passes_;
    std::vector<ResourceAccess> reads_;
    std::vector<ResourceAccess> writes_;
    std::vector<PassId> dependencies_;
    std::vector<ExplicitEdge> explicit_edges_;

    friend class CompiledFrameGraph;
};

} // namespace tessera::rendering::frame_graph
