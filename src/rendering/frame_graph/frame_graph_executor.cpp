// SPDX-License-Identifier: MIT

#include "tessera/diagnostics/trace.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <stdexcept>

namespace tessera::rendering::frame_graph {
namespace {

constexpr rhi::ResourceState to_rhi_state(ResourceState state) {
    switch (state) {
    case ResourceState::Undefined:
        return rhi::ResourceState::Undefined;
    case ResourceState::ShaderRead:
        return rhi::ResourceState::ShaderRead;
    case ResourceState::ColorAttachment:
        return rhi::ResourceState::ColorAttachment;
    case ResourceState::DepthAttachment:
        return rhi::ResourceState::DepthAttachment;
    case ResourceState::TransferSrc:
        return rhi::ResourceState::TransferSrc;
    case ResourceState::TransferDst:
        return rhi::ResourceState::TransferDst;
    case ResourceState::StorageRead:
        return rhi::ResourceState::StorageRead;
    case ResourceState::StorageWrite:
        return rhi::ResourceState::StorageWrite;
    case ResourceState::Present:
        return rhi::ResourceState::Present;
    }
    return rhi::ResourceState::Undefined;
}

bool binding_matches(const FrameGraphResourceBinding& binding, const ResourceDesc& desc) {
    const int set = (binding.target != nullptr ? 1 : 0) + (binding.texture != nullptr ? 1 : 0) +
                    (binding.buffer != nullptr ? 1 : 0) + (binding.external != nullptr ? 1 : 0);
    if (set != 1) {
        return false;
    }
    switch (desc.kind) {
    case ResourceKind::RenderTarget:
    case ResourceKind::PresentTarget: {
        if (binding.target == nullptr) {
            return false;
        }
        const rhi::Extent2D extent = binding.target->extent();
        return extent.width == desc.extent.width && extent.height == desc.extent.height &&
               binding.target->format() == desc.format &&
               binding.target->sample_count() == desc.sample_count;
    }
    case ResourceKind::ExternalTexture:
        if (binding.external != nullptr) {
            const rhi::Extent2D extent = binding.external->extent();
            return extent.width == desc.extent.width && extent.height == desc.extent.height;
        }
        [[fallthrough]];
    case ResourceKind::Texture: {
        if (binding.texture == nullptr) {
            return false;
        }
        const rhi::Extent2D extent = binding.texture->extent();
        return extent.width == desc.extent.width && extent.height == desc.extent.height &&
               binding.texture->format() == desc.format &&
               binding.texture->sample_count() == desc.sample_count;
    }
    case ResourceKind::Buffer:
        return binding.buffer != nullptr && binding.buffer->size() == desc.byte_size;
    }
    return false;
}

bool fill_transition(rhi::ResourceStateTransition& out, const FrameGraphResourceBinding& binding,
                     const ResourceTransition& transition) {
    out.target = binding.target;
    out.texture = binding.texture;
    out.buffer = binding.buffer;
    out.external = binding.external;
    out.before = to_rhi_state(transition.before);
    out.after = to_rhi_state(transition.after);
    try {
        rhi::validate_resource_state_transition(out,
                                                out.target != nullptr && out.target->presentable());
    } catch (const std::invalid_argument&) {
        return false;
    }
    return true;
}

} // namespace

bool record_frame_graph(const CompiledFrameGraph& plan, rhi::CommandList& commands,
                        std::span<const FrameGraphResourceBinding> bindings,
                        std::span<rhi::ResourceStateTransition> scratch,
                        const FrameGraphRecordDiagnostics* diagnostics) {
    if (!plan.valid() || bindings.size() < plan.resource_count()) {
        return false;
    }
    for (std::uint32_t r = 0; r < plan.resource_count(); ++r) {
        const ResourceId id{r};
        if (plan.resource_used(id) && !binding_matches(bindings[r], plan.resources()[r])) {
            return false;
        }
    }
    std::size_t scratch_needed = plan.terminal_transitions().size();
    for (const CompiledPass& pass : plan.passes()) {
        if (pass.record == nullptr) {
            return false;
        }
        scratch_needed = std::max<std::size_t>(scratch_needed, pass.transition_count);
    }
    if (scratch.size() < scratch_needed) {
        return false;
    }
    rhi::ResourceStateTransition probe{};
    const auto valid_batch = [&](std::span<const ResourceTransition> transitions) {
        for (const ResourceTransition& transition : transitions) {
            if (transition.resource.index >= plan.resource_count() ||
                !fill_transition(probe, bindings[transition.resource.index], transition)) {
                return false;
            }
        }
        return true;
    };
    for (const CompiledPass& pass : plan.passes()) {
        if (!valid_batch(plan.transitions(pass))) {
            return false;
        }
    }
    if (!valid_batch(plan.terminal_transitions())) {
        return false;
    }

    FrameGraphExecutionStats* stats = diagnostics != nullptr ? diagnostics->stats : nullptr;
    if (stats != nullptr) {
        *stats = FrameGraphExecutionStats{};
        stats->executed_passes = static_cast<std::uint32_t>(plan.passes().size());
    }
    for (std::size_t index = 0; index < plan.passes().size(); ++index) {
        const CompiledPass& pass = plan.passes()[index];
        const std::span<const ResourceTransition> transitions = plan.transitions(pass);
        if (!transitions.empty()) {
            for (std::size_t i = 0; i < transitions.size(); ++i) {
                (void)fill_transition(scratch[i], bindings[transitions[i].resource.index],
                                      transitions[i]);
            }
            commands.transition_resources({scratch.data(), transitions.size()});
            if (stats != nullptr) {
                ++stats->transition_batches;
                stats->transitions += static_cast<std::uint32_t>(transitions.size());
            }
        }
        FrameGraphPassContext context{};
        context.commands = &commands;
        context.pass = pass.source;
        const bool grouped = pass.render_pass != kInvalidFrameGraphIndex;
        if (grouped) {
            const RenderPassGroup& group = plan.render_passes()[pass.render_pass];
            context.render_pass = pass.render_pass;
            context.render_pass_first = group.first_pass == index;
            context.render_pass_last =
                group.first_pass + group.pass_count == static_cast<std::uint32_t>(index + 1);
            context.attachment = group.attachment;
            if (context.render_pass_first) {
                const ResourceDesc& desc = plan.resources()[group.attachment.index];
                rhi::RenderTargetDesc render_desc;
                render_desc.extent = desc.extent;
                render_desc.format = desc.format;
                render_desc.sample_count = desc.sample_count;
                commands.begin_render_pass(*bindings[group.attachment.index].target, render_desc);
            }
        }
        if (diagnostics != nullptr) {
            if (diagnostics->trace != nullptr) {
                // One marker per pass, emitted before its commands, so the trace order is the
                // compiled pass order. An inactive or absent recorder costs one inline branch.
                diagnostics->trace->instant(pass.name, tessera::diagnostics::TraceCategory::Rhi,
                                            diagnostics->frame);
            }
            commands.write_gpu_pass_timestamp(static_cast<std::uint32_t>(index), true);
        }
        FrameGraphPassTiming* timing = nullptr;
        if (diagnostics != nullptr && index < diagnostics->pass_timings.size()) {
            timing = &diagnostics->pass_timings[index];
            timing->name = pass.name;
        }
        const auto pass_start = timing != nullptr ? std::chrono::steady_clock::now()
                                                  : std::chrono::steady_clock::time_point{};
        pass.record(pass.user, context);
        if (timing != nullptr) {
            const std::chrono::duration<double, std::milli> elapsed =
                std::chrono::steady_clock::now() - pass_start;
            timing->cpu_ms = elapsed.count();
        }
        if (diagnostics != nullptr) {
            commands.write_gpu_pass_timestamp(static_cast<std::uint32_t>(index), false);
        }
        if (grouped && context.render_pass_last) {
            commands.end_render_pass();
        }
    }
    const std::span<const ResourceTransition> terminal = plan.terminal_transitions();
    if (!terminal.empty()) {
        for (std::size_t i = 0; i < terminal.size(); ++i) {
            (void)fill_transition(scratch[i], bindings[terminal[i].resource.index], terminal[i]);
        }
        commands.transition_resources({scratch.data(), terminal.size()});
        if (stats != nullptr) {
            ++stats->transition_batches;
            stats->transitions += static_cast<std::uint32_t>(terminal.size());
        }
    }
    return true;
}

} // namespace tessera::rendering::frame_graph
