// SPDX-License-Identifier: MIT
//
// RHI 1.31 abstract resource transitions (ADR-146, issue #1854) on the null backend: the shared
// validation matrix, the recorded transition order, the empty no-op and the render-pass rule.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <exception>
#include <memory>
#include <stdexcept>

namespace {

namespace rhi = tessera::rendering::rhi;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "resource_state_null: " << message << "\n";
    }
    return condition;
}

template<typename Exception, typename Callable> bool throws_as(Callable&& call) {
    try {
        call();
    } catch (const Exception&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

struct Fixture {
    std::unique_ptr<rhi::Device> device =
        tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    std::unique_ptr<rhi::RenderTarget> target =
        device->create_render_target(rhi::RenderTargetDesc{{8, 8}});
    std::unique_ptr<rhi::Texture> texture = device->create_texture(rhi::TextureDesc{{4, 4}});
    std::unique_ptr<rhi::Buffer> buffer =
        device->create_buffer(rhi::BufferDesc{64, rhi::BufferUsage::Vertex});
    std::unique_ptr<rhi::CommandList> list = device->create_command_list();

    [[nodiscard]] tessera::rendering::null::NullCommandList& null_list() const {
        return static_cast<tessera::rendering::null::NullCommandList&>(*list);
    }
    [[nodiscard]] rhi::ResourceStateTransition target_transition(rhi::ResourceState before,
                                                                 rhi::ResourceState after) const {
        rhi::ResourceStateTransition entry;
        entry.target = target.get();
        entry.before = before;
        entry.after = after;
        return entry;
    }
    [[nodiscard]] rhi::ResourceStateTransition texture_transition(rhi::ResourceState before,
                                                                  rhi::ResourceState after) const {
        rhi::ResourceStateTransition entry;
        entry.texture = texture.get();
        entry.before = before;
        entry.after = after;
        return entry;
    }
    [[nodiscard]] rhi::ResourceStateTransition buffer_transition(rhi::ResourceState before,
                                                                 rhi::ResourceState after) const {
        rhi::ResourceStateTransition entry;
        entry.buffer = buffer.get();
        entry.before = before;
        entry.after = after;
        return entry;
    }
};

} // namespace

int main() {
    using rhi::ResourceState;
    bool ok = true;

    // The shared validator's contract: exactly one resource, known states, defined after, no
    // attachment/present states on a texture/buffer, and Present only on a presentable target.
    {
        rhi::ResourceStateTransition both{};
        both.target = reinterpret_cast<const rhi::RenderTarget*>(1);
        both.texture = reinterpret_cast<const rhi::Texture*>(1);
        both.after = ResourceState::ShaderRead;
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { rhi::validate_resource_state_transition(both, false); }),
                    "two resources are refused") &&
             ok;

        rhi::ResourceStateTransition none{};
        none.after = ResourceState::ShaderRead;
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { rhi::validate_resource_state_transition(none, false); }),
                    "zero resources are refused") &&
             ok;

        rhi::ResourceStateTransition target{};
        target.target = reinterpret_cast<const rhi::RenderTarget*>(1);
        target.after = ResourceState::Undefined;
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { rhi::validate_resource_state_transition(target, false); }),
                    "after == Undefined is refused") &&
             ok;

        target.after = static_cast<ResourceState>(200);
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { rhi::validate_resource_state_transition(target, false); }),
                    "an unknown state is refused") &&
             ok;

        target.before = ResourceState::Present;
        target.after = ResourceState::ColorAttachment;
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { rhi::validate_resource_state_transition(target, false); }),
                    "Present on a non-presentable target is refused") &&
             ok;
        rhi::validate_resource_state_transition(target, true);
        target.before = ResourceState::ColorAttachment;
        target.after = ResourceState::Present;
        rhi::validate_resource_state_transition(target, true);

        rhi::ResourceStateTransition texture{};
        texture.texture = reinterpret_cast<const rhi::Texture*>(1);
        texture.after = ResourceState::ColorAttachment;
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { rhi::validate_resource_state_transition(texture, false); }),
                    "a ColorAttachment texture is refused") &&
             ok;
        texture.after = ResourceState::Present;
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { rhi::validate_resource_state_transition(texture, true); }),
                    "a Present texture is refused even when presentable") &&
             ok;

        rhi::ResourceStateTransition buffer{};
        buffer.buffer = reinterpret_cast<const rhi::Buffer*>(1);
        buffer.after = ResourceState::DepthAttachment;
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { rhi::validate_resource_state_transition(buffer, false); }),
                    "a DepthAttachment buffer is refused") &&
             ok;
        buffer.after = ResourceState::StorageRead;
        rhi::validate_resource_state_transition(buffer, false);
    }

    Fixture f;
    auto& stats = f.null_list().stats();

    // An empty batch is a no-op and records nothing.
    f.list->transition_resources({});
    ok = expect(stats.transition_calls == 0 && stats.transitions == 0 &&
                    stats.resource_state_transitions.empty() && stats.command_order.empty(),
                "an empty transition batch records nothing") &&
         ok;

    // Legal transitions record in request order, including a before == after no-op, and count as
    // one call.
    const std::array<rhi::ResourceStateTransition, 4> batch = {
        f.target_transition(ResourceState::Undefined, ResourceState::ColorAttachment),
        f.texture_transition(ResourceState::TransferDst, ResourceState::ShaderRead),
        f.buffer_transition(ResourceState::ShaderRead, ResourceState::ShaderRead),
        f.texture_transition(ResourceState::ShaderRead, ResourceState::StorageWrite),
    };
    f.list->transition_resources(batch);
    ok = expect(stats.transition_calls == 1 && stats.transitions == 4 &&
                    stats.resource_state_transitions.size() == 4 &&
                    stats.command_order.size() == 1 &&
                    stats.command_order.front() ==
                        tessera::rendering::null::NullCommandKind::TransitionResources,
                "a legal batch records one call and one entry per transition") &&
         ok;
    if (stats.resource_state_transitions.size() == 4) {
        const auto& first = stats.resource_state_transitions[0];
        const auto& second = stats.resource_state_transitions[1];
        const auto& third = stats.resource_state_transitions[2];
        const auto& fourth = stats.resource_state_transitions[3];
        ok = expect(first.target == f.target.get() && first.texture == nullptr &&
                        first.buffer == nullptr && first.before == ResourceState::Undefined &&
                        first.after == ResourceState::ColorAttachment,
                    "the target transition records its identity and states") &&
             ok;
        ok = expect(second.target == nullptr && second.texture == f.texture.get() &&
                        second.buffer == nullptr && second.before == ResourceState::TransferDst &&
                        second.after == ResourceState::ShaderRead,
                    "the first texture transition keeps request order") &&
             ok;
        ok = expect(third.target == nullptr && third.texture == nullptr &&
                        third.buffer == f.buffer.get() &&
                        third.before == ResourceState::ShaderRead &&
                        third.after == ResourceState::ShaderRead,
                    "a before == after transition is accepted and recorded") &&
             ok;
        ok = expect(fourth.texture == f.texture.get() &&
                        fourth.before == ResourceState::ShaderRead &&
                        fourth.after == ResourceState::StorageWrite,
                    "the second texture transition keeps request order") &&
             ok;
    }

    // Every refusal leaves the recorded state unchanged.
    const std::uint32_t calls_before = stats.transition_calls;
    const std::size_t records_before = stats.resource_state_transitions.size();
    {
        rhi::ResourceStateTransition invalid =
            f.target_transition(ResourceState::Undefined, ResourceState::Undefined);
        const std::array<rhi::ResourceStateTransition, 1> one = {invalid};
        ok = expect(throws_as<std::invalid_argument>([&] { f.list->transition_resources(one); }),
                    "a batch with an invalid after state is refused") &&
             ok;
    }
    {
        const std::array<rhi::ResourceStateTransition, 1> one = {
            f.texture_transition(ResourceState::Undefined, ResourceState::ColorAttachment)};
        ok = expect(throws_as<std::invalid_argument>([&] { f.list->transition_resources(one); }),
                    "a ColorAttachment texture transition is refused") &&
             ok;
    }
    {
        const std::array<rhi::ResourceStateTransition, 1> one = {
            f.target_transition(ResourceState::Undefined, ResourceState::Present)};
        ok = expect(throws_as<std::invalid_argument>([&] { f.list->transition_resources(one); }),
                    "Present on a non-presentable target is refused") &&
             ok;
    }
    ok = expect(stats.transition_calls == calls_before &&
                    stats.resource_state_transitions.size() == records_before,
                "a refused batch records nothing") &&
         ok;

    // A transition inside a render pass is a logic error and never mutates the list.
    const auto previous_order = stats.command_order.size();
    f.list->begin_render_pass(*f.target, rhi::RenderTargetDesc{{8, 8}});
    {
        const std::array<rhi::ResourceStateTransition, 1> one = {
            f.target_transition(ResourceState::Undefined, ResourceState::ColorAttachment)};
        ok = expect(throws_as<std::logic_error>([&] { f.list->transition_resources(one); }),
                    "a transition inside a render pass is refused") &&
             ok;
    }
    f.list->end_render_pass();
    ok = expect(stats.transition_calls == calls_before &&
                    stats.command_order.size() == previous_order + 2 &&
                    stats.command_order[previous_order] ==
                        tessera::rendering::null::NullCommandKind::BeginRenderPass &&
                    stats.command_order[previous_order + 1] ==
                        tessera::rendering::null::NullCommandKind::EndRenderPass,
                "the refused in-pass transition leaves no record") &&
         ok;

    if (!ok) {
        tessera::testing::err() << "resource_state_null: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "resource_state_null: all checks passed\n";
    return 0;
}
