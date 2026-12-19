// SPDX-License-Identifier: MIT
//
// RHI 1.31 abstract resource transitions (ADR-146, issue #1854) on the Vulkan backend: the
// lowered barriers record without validation errors around a render pass, a before == after
// transition is a no-op, and refusals leave the list usable. Skips cleanly without Vulkan.

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <stdexcept>

namespace {

namespace rhi = tessera::rendering::rhi;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "resource_state_vulkan: " << message << "\n";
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

} // namespace

int main() {
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::Vulkan;
    desc.validation = true;

    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "resource_state_vulkan: skipped (Vulkan device unavailable: "
                                << error.what() << ")\n";
        return 0;
    }

    using rhi::ResourceState;
    tessera::rendering::vulkan::reset_validation_message_count();
    bool ok = true;
    constexpr rhi::Extent2D kExtent{8, 8};
    auto target = device->create_render_target(rhi::RenderTargetDesc{kExtent});
    auto texture = device->create_texture(rhi::TextureDesc{{4, 4}});
    auto buffer = device->create_buffer(rhi::BufferDesc{64, rhi::BufferUsage::Vertex});

    auto target_transition = [&](ResourceState before, ResourceState after) {
        rhi::ResourceStateTransition entry;
        entry.target = target.get();
        entry.before = before;
        entry.after = after;
        return entry;
    };
    auto texture_transition = [&](ResourceState before, ResourceState after) {
        rhi::ResourceStateTransition entry;
        entry.texture = texture.get();
        entry.before = before;
        entry.after = after;
        return entry;
    };
    auto buffer_transition = [&](ResourceState before, ResourceState after) {
        rhi::ResourceStateTransition entry;
        entry.buffer = buffer.get();
        entry.before = before;
        entry.after = after;
        return entry;
    };

    // Transitions before and after a render pass lower to barriers and keep the target's layout
    // tracked. The pass writes ColorAttachment; the batch then hands the image to TransferSrc.
    {
        auto commands = device->create_command_list();
        const std::array<rhi::ResourceStateTransition, 2> before = {
            target_transition(ResourceState::Undefined, ResourceState::ColorAttachment),
            texture_transition(ResourceState::Undefined, ResourceState::TransferDst),
        };
        commands->transition_resources(before);
        commands->begin_render_pass(*target, rhi::RenderTargetDesc{kExtent});
        commands->end_render_pass();
        const std::array<rhi::ResourceStateTransition, 3> after = {
            target_transition(ResourceState::ColorAttachment, ResourceState::TransferSrc),
            texture_transition(ResourceState::TransferDst, ResourceState::ShaderRead),
            buffer_transition(ResourceState::Undefined, ResourceState::StorageWrite),
        };
        commands->transition_resources(after);
        commands->submit();
        ok = expect(commands->wait(1000), "the transition batch completes") && ok;
    }
    // Empty and before == after batches are accepted no-ops.
    {
        auto commands = device->create_command_list();
        commands->transition_resources({});
        const std::array<rhi::ResourceStateTransition, 2> same = {
            buffer_transition(ResourceState::StorageWrite, ResourceState::StorageWrite),
            texture_transition(ResourceState::ShaderRead, ResourceState::ShaderRead),
        };
        commands->transition_resources(same);
        commands->submit();
        ok = expect(commands->wait(1000), "the transition batch completes") && ok;
    }
    // Refusals throw before recording and leave the list usable.
    {
        auto commands = device->create_command_list();
        const std::array<rhi::ResourceStateTransition, 1> present = {
            target_transition(ResourceState::Undefined, ResourceState::Present)};
        ok = expect(
                 throws_as<std::invalid_argument>([&] { commands->transition_resources(present); }),
                 "Present on a non-presentable target is refused") &&
             ok;
        const std::array<rhi::ResourceStateTransition, 1> bad_texture = {
            texture_transition(ResourceState::ShaderRead, ResourceState::ColorAttachment)};
        ok = expect(throws_as<std::invalid_argument>(
                        [&] { commands->transition_resources(bad_texture); }),
                    "a ColorAttachment texture transition is refused") &&
             ok;
        // A transition inside a pass throws, and the pass can still close cleanly.
        commands->begin_render_pass(*target, rhi::RenderTargetDesc{kExtent});
        const std::array<rhi::ResourceStateTransition, 1> target_after = {
            target_transition(ResourceState::ColorAttachment, ResourceState::TransferSrc)};
        ok = expect(
                 throws_as<std::logic_error>([&] { commands->transition_resources(target_after); }),
                 "a transition inside a render pass is refused") &&
             ok;
        commands->end_render_pass();
        commands->submit();
        ok = expect(commands->wait(1000), "the transition batch completes") && ok;
    }

    device->wait_idle();
    ok = expect(tessera::rendering::vulkan::validation_message_count() == 0,
                "the lowered transitions record without validation errors") &&
         ok;
    if (!ok) {
        tessera::testing::err() << "resource_state_vulkan: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "resource_state_vulkan: all checks passed\n";
    return 0;
}
