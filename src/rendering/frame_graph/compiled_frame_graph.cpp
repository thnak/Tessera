// SPDX-License-Identifier: MIT

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>

namespace tessera::rendering::frame_graph {
namespace {

bool fits(std::size_t required, std::size_t capacity) {
    return required <= capacity;
}

} // namespace

CompiledFrameGraph::CompiledFrameGraph(FrameGraphLimits limits) {
    passes_.reserve(limits.max_passes);
    reads_.reserve(limits.max_accesses);
    writes_.reserve(limits.max_accesses);
    culled_.reserve(limits.max_passes);
    live_.reserve(limits.max_passes);
    last_writer_.reserve(limits.max_resources);
    read_head_.reserve(limits.max_resources);
    read_next_.reserve(limits.max_passes);
    producer_.reserve(limits.max_accesses);
    adj_head_.reserve(limits.max_passes);
    indegree_.reserve(limits.max_passes);
    edge_to_.reserve(limits.max_edges);
    edge_next_.reserve(limits.max_edges);
    order_.reserve(limits.max_passes);
    stack_.reserve(limits.max_passes);
}

std::expected<void, FrameGraphError> CompiledFrameGraph::compile(const FrameGraph& graph,
                                                                 const CompileDesc& desc) {
    valid_ = false;
    key_ = desc.key;
    passes_.clear();
    reads_.clear();
    writes_.clear();
    culled_.clear();
    edge_count_ = 0;
    resource_count_ = static_cast<std::uint32_t>(graph.resource_count());

    const std::size_t pass_count = graph.pass_count();
    const std::size_t resource_count = graph.resource_count();
    if (!fits(pass_count, passes_.capacity()) || !fits(pass_count, live_.capacity()) ||
        !fits(pass_count, read_next_.capacity()) || !fits(pass_count, adj_head_.capacity()) ||
        !fits(pass_count, indegree_.capacity()) || !fits(pass_count, order_.capacity()) ||
        !fits(pass_count, stack_.capacity()) || !fits(resource_count, last_writer_.capacity()) ||
        !fits(resource_count, read_head_.capacity()) ||
        !fits(graph.reads_.size(), reads_.capacity()) ||
        !fits(graph.reads_.size(), producer_.capacity()) ||
        !fits(graph.writes_.size(), writes_.capacity())) {
        return std::unexpected(FrameGraphError{FrameGraphErrorCode::CapacityExceeded});
    }

    live_.resize(pass_count);
    std::fill(live_.begin(), live_.end(), std::uint8_t{0});
    last_writer_.resize(resource_count);
    std::fill(last_writer_.begin(), last_writer_.end(), -1);
    read_head_.resize(resource_count);
    std::fill(read_head_.begin(), read_head_.end(), -1);
    read_next_.resize(pass_count);
    std::fill(read_next_.begin(), read_next_.end(), -1);
    producer_.resize(graph.reads_.size());
    std::fill(producer_.begin(), producer_.end(), -1);
    adj_head_.resize(pass_count);
    std::fill(adj_head_.begin(), adj_head_.end(), -1);
    indegree_.resize(pass_count);
    std::fill(indegree_.begin(), indegree_.end(), 0);

    // Producer of every read under declaration order: the nearest preceding writer of the resource.
    for (std::size_t p = 0; p < pass_count; ++p) {
        const FrameGraph::PassRecord& record = graph.passes_[p];
        for (std::size_t i = 0; i < record.read_count; ++i) {
            const std::uint32_t offset = record.read_offset + static_cast<std::uint32_t>(i);
            producer_[offset] = last_writer_[graph.reads_[offset].resource.index];
        }
        for (std::size_t i = 0; i < record.write_count; ++i) {
            const ResourceId resource =
                graph.writes_[record.write_offset + static_cast<std::uint32_t>(i)].resource;
            last_writer_[resource.index] = static_cast<int>(p);
        }
    }

    // Culling: backwards from every root (side-effecting pass, present pass, or writer of an
    // imported/persistent/side-effecting resource) through read producers.
    std::size_t live_count = 0;
    stack_.clear();
    for (std::size_t p = 0; p < pass_count; ++p) {
        const FrameGraph::PassRecord& record = graph.passes_[p];
        bool root = record.side_effect || record.kind == PassKind::Present;
        for (std::size_t i = 0; i < record.write_count && !root; ++i) {
            const ResourceId written =
                graph.writes_[record.write_offset + static_cast<std::uint32_t>(i)].resource;
            const ResourceDesc& resource = graph.resources_[written.index];
            root = resource.side_effect || resource.lifetime != ResourceLifetime::Transient;
        }
        if (root) {
            live_[p] = 1;
            stack_.push_back(static_cast<int>(p));
            ++live_count;
        }
    }
    while (!stack_.empty()) {
        const int p = stack_.back();
        stack_.pop_back();
        const FrameGraph::PassRecord& record = graph.passes_[static_cast<std::size_t>(p)];
        for (std::size_t i = 0; i < record.read_count; ++i) {
            const int producer = producer_[record.read_offset + static_cast<std::uint32_t>(i)];
            if (producer >= 0 && live_[static_cast<std::size_t>(producer)] == 0) {
                live_[static_cast<std::size_t>(producer)] = 1;
                stack_.push_back(producer);
                ++live_count;
            }
        }
    }

    // Ordering edges among live passes: RAW, WAR and WAW over declaration order, then explicit
    // dependencies (either direction). Deterministic Kahn tie-break is the declaration index.
    std::fill(last_writer_.begin(), last_writer_.end(), -1);
    std::fill(read_head_.begin(), read_head_.end(), -1);
    std::fill(read_next_.begin(), read_next_.end(), -1);
    std::fill(adj_head_.begin(), adj_head_.end(), -1);
    std::fill(indegree_.begin(), indegree_.end(), 0);
    edge_to_.clear();
    edge_next_.clear();
    auto add_edge = [&](int from, int to) -> bool {
        if (edge_to_.size() >= edge_to_.capacity()) {
            return false;
        }
        const int edge = static_cast<int>(edge_to_.size());
        edge_to_.push_back(to);
        edge_next_.push_back(adj_head_[static_cast<std::size_t>(from)]);
        adj_head_[static_cast<std::size_t>(from)] = edge;
        ++indegree_[static_cast<std::size_t>(to)];
        return true;
    };

    for (std::size_t p = 0; p < pass_count; ++p) {
        if (live_[p] == 0) {
            continue;
        }
        const FrameGraph::PassRecord& record = graph.passes_[p];
        const int current = static_cast<int>(p);
        for (std::size_t i = 0; i < record.write_count; ++i) {
            const ResourceId resource =
                graph.writes_[record.write_offset + static_cast<std::uint32_t>(i)].resource;
            const int previous = last_writer_[resource.index];
            if (previous >= 0 && previous != current && !add_edge(previous, current)) {
                return std::unexpected(FrameGraphError{FrameGraphErrorCode::CapacityExceeded,
                                                       PassId{static_cast<std::uint32_t>(p)}});
            }
            for (int reader = read_head_[resource.index]; reader >= 0;
                 reader = read_next_[static_cast<std::size_t>(reader)]) {
                if (reader != current && !add_edge(reader, current)) {
                    return std::unexpected(FrameGraphError{FrameGraphErrorCode::CapacityExceeded,
                                                           PassId{static_cast<std::uint32_t>(p)},
                                                           resource});
                }
            }
            read_head_[resource.index] = -1;
            last_writer_[resource.index] = current;
        }
        for (std::size_t i = 0; i < record.read_count; ++i) {
            const ResourceId resource =
                graph.reads_[record.read_offset + static_cast<std::uint32_t>(i)].resource;
            const int previous = last_writer_[resource.index];
            if (previous >= 0 && previous != current && !add_edge(previous, current)) {
                return std::unexpected(FrameGraphError{FrameGraphErrorCode::CapacityExceeded,
                                                       PassId{static_cast<std::uint32_t>(p)}});
            }
            read_next_[p] = read_head_[resource.index];
            read_head_[resource.index] = current;
        }
    }
    for (const FrameGraph::ExplicitEdge& edge : graph.explicit_edges_) {
        const int before = static_cast<int>(edge.before.index);
        const int after = static_cast<int>(edge.after.index);
        if (live_[edge.before.index] == 0 || live_[edge.after.index] == 0) {
            continue;
        }
        if (!add_edge(before, after)) {
            return std::unexpected(
                FrameGraphError{FrameGraphErrorCode::CapacityExceeded, edge.before, ResourceId{}});
        }
    }
    edge_count_ = static_cast<std::uint32_t>(edge_to_.size());

    // Kahn's algorithm with the lowest declaration index first: deterministic and allocation-free.
    order_.resize(live_count);
    std::size_t ordered = 0;
    while (ordered < live_count) {
        int chosen = -1;
        for (std::size_t p = 0; p < pass_count; ++p) {
            if (live_[p] == 1 && indegree_[p] == 0) {
                chosen = static_cast<int>(p);
                break;
            }
        }
        if (chosen < 0) {
            int remaining = -1;
            for (std::size_t p = 0; p < pass_count; ++p) {
                if (live_[p] == 1) {
                    remaining = static_cast<int>(p);
                    break;
                }
            }
            return std::unexpected(FrameGraphError{FrameGraphErrorCode::DependencyCycle,
                                                   PassId{static_cast<std::uint32_t>(remaining)}});
        }
        live_[static_cast<std::size_t>(chosen)] = 2;
        order_[ordered++] = chosen;
        for (int edge = adj_head_[static_cast<std::size_t>(chosen)]; edge >= 0;
             edge = edge_next_[static_cast<std::size_t>(edge)]) {
            const std::size_t to =
                static_cast<std::size_t>(edge_to_[static_cast<std::size_t>(edge)]);
            --indegree_[to];
        }
    }

    // Emit the plan in compile order. All capacities were checked above, so push_back/insert stay
    // within the reserved storage.
    for (std::size_t o = 0; o < live_count; ++o) {
        const std::size_t p = static_cast<std::size_t>(order_[o]);
        const FrameGraph::PassRecord& record = graph.passes_[p];
        CompiledPass compiled;
        compiled.source = PassId{static_cast<std::uint32_t>(p)};
        compiled.kind = record.kind;
        compiled.queue = record.queue;
        if (compiled.queue == Queue::Compute &&
            (desc.key.capabilities & kCapabilityAsyncCompute) == 0) {
            compiled.queue = Queue::Graphics;
        }
        if (compiled.queue == Queue::Transfer) {
            // The RHI has one graphics queue in V1; a transfer pass executes there.
            compiled.queue = Queue::Graphics;
        }
        compiled.side_effect = record.side_effect;
        compiled.name = record.name;
        compiled.record = record.record;
        compiled.user = record.user;
        compiled.read_offset = static_cast<std::uint32_t>(reads_.size());
        compiled.read_count = record.read_count;
        if (record.read_count > 0) {
            reads_.insert(reads_.end(), graph.reads_.begin() + record.read_offset,
                          graph.reads_.begin() + record.read_offset + record.read_count);
        }
        compiled.write_offset = static_cast<std::uint32_t>(writes_.size());
        compiled.write_count = record.write_count;
        if (record.write_count > 0) {
            writes_.insert(writes_.end(), graph.writes_.begin() + record.write_offset,
                           graph.writes_.begin() + record.write_offset + record.write_count);
        }
        passes_.push_back(compiled);
    }
    for (std::size_t p = 0; p < pass_count; ++p) {
        if (live_[p] == 0) {
            culled_.push_back(PassId{static_cast<std::uint32_t>(p)});
        }
    }
    valid_ = true;
    return {};
}

} // namespace tessera::rendering::frame_graph
