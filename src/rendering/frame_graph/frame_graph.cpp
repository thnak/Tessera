// SPDX-License-Identifier: MIT

#include "tessera/rendering/frame_graph/frame_graph.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

namespace tessera::rendering::frame_graph {
namespace {

bool valid_state(ResourceKind kind, ResourceState state) {
    if (state == ResourceState::Undefined) {
        return false;
    }
    switch (kind) {
    case ResourceKind::Texture:
        return state == ResourceState::ShaderRead || state == ResourceState::TransferSrc ||
               state == ResourceState::TransferDst || state == ResourceState::StorageRead ||
               state == ResourceState::StorageWrite;
    case ResourceKind::RenderTarget:
        return state == ResourceState::ShaderRead || state == ResourceState::ColorAttachment ||
               state == ResourceState::DepthAttachment || state == ResourceState::TransferSrc ||
               state == ResourceState::TransferDst || state == ResourceState::StorageRead ||
               state == ResourceState::StorageWrite || state == ResourceState::Present;
    case ResourceKind::Buffer:
        return state == ResourceState::ShaderRead || state == ResourceState::TransferSrc ||
               state == ResourceState::TransferDst || state == ResourceState::StorageRead ||
               state == ResourceState::StorageWrite;
    case ResourceKind::ExternalTexture:
        return state == ResourceState::ShaderRead || state == ResourceState::StorageRead;
    case ResourceKind::PresentTarget:
        return state == ResourceState::ColorAttachment || state == ResourceState::Present ||
               state == ResourceState::TransferDst || state == ResourceState::ShaderRead;
    }
    return false;
}

bool valid_desc(const ResourceDesc& desc) {
    const bool initial_ok = desc.initial_state == ResourceState::Undefined ||
                            valid_state(desc.kind, desc.initial_state);
    const bool final_ok =
        desc.final_state == ResourceState::Undefined || valid_state(desc.kind, desc.final_state);
    if (!initial_ok || !final_ok) {
        return false;
    }
    switch (desc.kind) {
    case ResourceKind::Buffer:
        return desc.byte_size > 0 && desc.sample_count == 1;
    case ResourceKind::Texture:
    case ResourceKind::RenderTarget:
        return desc.extent.width > 0 && desc.extent.height > 0 &&
               valid_sample_count(desc.sample_count);
    case ResourceKind::ExternalTexture:
    case ResourceKind::PresentTarget:
        return desc.lifetime != ResourceLifetime::Transient && desc.extent.width > 0 &&
               desc.extent.height > 0 && valid_sample_count(desc.sample_count);
    }
    return false;
}

std::optional<FrameGraphError> validate_access_list(const FrameGraph& graph,
                                                    std::span<const ResourceAccess> accesses) {
    for (std::size_t a = 0; a < accesses.size(); ++a) {
        const ResourceAccess& access = accesses[a];
        if (!access.resource.valid() || !graph.has_resource(access.resource)) {
            return FrameGraphError{FrameGraphErrorCode::UnknownResource, PassId{}, access.resource};
        }
        if (!valid_state(graph.resource(access.resource).kind, access.state)) {
            return FrameGraphError{FrameGraphErrorCode::InvalidPassDesc, PassId{}, access.resource};
        }
        for (std::size_t b = 0; b < a; ++b) {
            if (accesses[b].resource == access.resource) {
                return FrameGraphError{FrameGraphErrorCode::DuplicateAccess, PassId{},
                                       access.resource};
            }
        }
    }
    return std::nullopt;
}

} // namespace

FrameGraph::FrameGraph(FrameGraphLimits limits)
    : limits_(limits) {
    resources_.reserve(limits.max_resources);
    passes_.reserve(limits.max_passes);
    reads_.reserve(limits.max_accesses);
    writes_.reserve(limits.max_accesses);
    dependencies_.reserve(limits.max_dependencies);
    explicit_edges_.reserve(limits.max_dependencies);
}

std::expected<ResourceId, FrameGraphError> FrameGraph::add_resource(const ResourceDesc& desc) {
    if (!valid_desc(desc)) {
        return std::unexpected(FrameGraphError{FrameGraphErrorCode::InvalidResourceDesc});
    }
    if (resources_.size() >= limits_.max_resources) {
        return std::unexpected(
            FrameGraphError{FrameGraphErrorCode::CapacityExceeded, PassId{}, ResourceId{}});
    }
    const ResourceId id{static_cast<std::uint32_t>(resources_.size())};
    resources_.push_back(desc);
    return id;
}

std::expected<void, FrameGraphError> FrameGraph::validate_pass(const PassDesc& desc) const {
    if (desc.record == nullptr) {
        return std::unexpected(FrameGraphError{FrameGraphErrorCode::MissingRecord});
    }
    switch (desc.kind) {
    case PassKind::Graphics:
    case PassKind::Present:
        if (desc.queue != Queue::Graphics) {
            return std::unexpected(FrameGraphError{FrameGraphErrorCode::UnsupportedQueue});
        }
        break;
    case PassKind::Compute:
        if (desc.queue == Queue::Transfer) {
            return std::unexpected(FrameGraphError{FrameGraphErrorCode::UnsupportedQueue});
        }
        break;
    case PassKind::Transfer:
        if (desc.queue == Queue::Compute) {
            return std::unexpected(FrameGraphError{FrameGraphErrorCode::UnsupportedQueue});
        }
        break;
    case PassKind::Custom:
        break;
    }
    if (const auto read_error = validate_access_list(*this, desc.reads); read_error) {
        return std::unexpected(*read_error);
    }
    if (const auto write_error = validate_access_list(*this, desc.writes); write_error) {
        return std::unexpected(*write_error);
    }
    for (const ResourceAccess& write : desc.writes) {
        for (const ResourceAccess& read : desc.reads) {
            if (read.resource == write.resource) {
                return std::unexpected(FrameGraphError{FrameGraphErrorCode::ConflictingAccess,
                                                       PassId{}, write.resource});
            }
        }
    }
    std::size_t unique_dependencies = 0;
    for (std::size_t a = 0; a < desc.depends_on.size(); ++a) {
        const PassId dep = desc.depends_on[a];
        if (!has_pass(dep) || dep.index == static_cast<std::uint32_t>(passes_.size())) {
            return std::unexpected(FrameGraphError{FrameGraphErrorCode::InvalidDependency});
        }
        bool seen = false;
        for (std::size_t b = 0; b < a; ++b) {
            seen = seen || desc.depends_on[b] == dep;
        }
        if (!seen) {
            ++unique_dependencies;
        }
    }
    if (passes_.size() >= limits_.max_passes ||
        reads_.size() + writes_.size() + desc.reads.size() + desc.writes.size() >
            limits_.max_accesses ||
        dependencies_.size() + unique_dependencies > limits_.max_dependencies) {
        return std::unexpected(FrameGraphError{FrameGraphErrorCode::CapacityExceeded});
    }
    return {};
}

std::expected<PassId, FrameGraphError> FrameGraph::add_pass(const PassDesc& desc) {
    const auto valid = validate_pass(desc);
    if (!valid) {
        return std::unexpected(valid.error());
    }
    PassRecord record;
    record.kind = desc.kind;
    record.queue = desc.queue;
    record.name = desc.name;
    record.side_effect = desc.side_effect;
    record.self_managed = desc.self_managed;
    record.record = desc.record;
    record.user = desc.user;
    record.read_offset = static_cast<std::uint32_t>(reads_.size());
    record.read_count = static_cast<std::uint32_t>(desc.reads.size());
    record.write_offset = static_cast<std::uint32_t>(writes_.size());
    record.write_count = static_cast<std::uint32_t>(desc.writes.size());
    record.dependency_offset = static_cast<std::uint32_t>(dependencies_.size());
    std::size_t added_dependencies = 0;
    for (const PassId dep : desc.depends_on) {
        bool seen = false;
        for (std::size_t b = 0; b < added_dependencies; ++b) {
            seen = seen || dependencies_[record.dependency_offset + b] == dep;
        }
        if (!seen) {
            dependencies_.push_back(dep);
            ++added_dependencies;
        }
    }
    record.dependency_count = static_cast<std::uint32_t>(added_dependencies);
    reads_.insert(reads_.end(), desc.reads.begin(), desc.reads.end());
    writes_.insert(writes_.end(), desc.writes.begin(), desc.writes.end());
    const PassId id{static_cast<std::uint32_t>(passes_.size())};
    passes_.push_back(record);
    return id;
}

std::expected<void, FrameGraphError> FrameGraph::add_dependency(PassId before, PassId after) {
    if (!has_pass(before) || !has_pass(after) || before == after) {
        return std::unexpected(FrameGraphError{FrameGraphErrorCode::InvalidDependency});
    }
    if (dependencies_.size() + explicit_edges_.size() >= limits_.max_dependencies) {
        return std::unexpected(FrameGraphError{FrameGraphErrorCode::CapacityExceeded});
    }
    explicit_edges_.push_back(ExplicitEdge{before, after});
    return {};
}

void FrameGraph::reset() noexcept {
    resources_.clear();
    passes_.clear();
    reads_.clear();
    writes_.clear();
    dependencies_.clear();
    explicit_edges_.clear();
}

const ResourceDesc& FrameGraph::resource(ResourceId id) const noexcept {
    return resources_[id.index];
}

PassView FrameGraph::pass(PassId id) const noexcept {
    const PassRecord& record = passes_[id.index];
    PassView view;
    view.kind = record.kind;
    view.queue = record.queue;
    view.name = record.name;
    view.side_effect = record.side_effect;
    view.self_managed = record.self_managed;
    view.record = record.record;
    view.user = record.user;
    if (record.read_count > 0) {
        view.reads = {reads_.data() + record.read_offset, record.read_count};
    }
    if (record.write_count > 0) {
        view.writes = {writes_.data() + record.write_offset, record.write_count};
    }
    if (record.dependency_count > 0) {
        view.depends_on = {dependencies_.data() + record.dependency_offset,
                           record.dependency_count};
    }
    return view;
}

} // namespace tessera::rendering::frame_graph
