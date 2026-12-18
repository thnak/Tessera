// SPDX-License-Identifier: MIT
//
// Frame graph execution on Vulkan (ADR-146, issue #1854): executor-managed grouped render pass,
// per-pass and terminal abstract transitions lowered to barriers, and a transfer pass reading the
// cleared target, all clean under validation and synchronization validation. Skips without Vulkan.

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <vector>

namespace {

namespace fg = tessera::rendering::frame_graph;
namespace rhi = tessera::rendering::rhi;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_graph_vulkan: " << message << "\n";
    }
    return condition;
}

struct Fixture {
    rhi::RenderTarget* target = nullptr;
    rhi::Buffer* buffer = nullptr;
    std::uint32_t grouped_calls = 0;
    std::uint32_t transfer_calls = 0;
};

void record_grouped(void* user, const fg::FrameGraphPassContext& context) {
    auto* fixture = static_cast<Fixture*>(user);
    if (context.render_pass != fg::kInvalidFrameGraphIndex) {
        ++fixture->grouped_calls;
    }
    context.commands->set_scissor(rhi::Scissor{0, 0, 8, 8});
}

void record_transfer(void* user, const fg::FrameGraphPassContext& context) {
    auto* fixture = static_cast<Fixture*>(user);
    ++fixture->transfer_calls;
    context.commands->copy_target_to_buffer(*fixture->target, *fixture->buffer);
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
        tessera::testing::out() << "frame_graph_vulkan: skipped (Vulkan device unavailable: "
                                << error.what() << ")\n";
        return 0;
    }
    tessera::rendering::vulkan::reset_validation_message_count();
    bool ok = true;
    constexpr std::uint32_t kExtent = 8;
    constexpr std::size_t kBytes = static_cast<std::size_t>(kExtent) * kExtent * 4U;
    auto target = device->create_render_target(rhi::RenderTargetDesc{{kExtent, kExtent}});
    auto buffer = device->create_buffer(rhi::BufferDesc{kBytes, rhi::BufferUsage::Readback});
    Fixture fixture{target.get(), buffer.get()};

    const fg::FrameGraphLimits limits{4, 4, 16, 4, 16, 16};
    fg::FrameGraph graph(limits);
    fg::ResourceDesc target_desc;
    target_desc.kind = fg::ResourceKind::RenderTarget;
    target_desc.lifetime = fg::ResourceLifetime::Transient;
    target_desc.extent = {kExtent, kExtent};
    target_desc.final_state = fg::ResourceState::TransferSrc;
    const fg::ResourceId graph_target = *graph.add_resource(target_desc);
    fg::ResourceDesc buffer_desc;
    buffer_desc.kind = fg::ResourceKind::Buffer;
    buffer_desc.lifetime = fg::ResourceLifetime::Transient;
    buffer_desc.byte_size = static_cast<std::uint32_t>(kBytes);
    const fg::ResourceId graph_buffer = *graph.add_resource(buffer_desc);

    fg::ResourceAccess target_write[]{
        fg::ResourceAccess{graph_target, fg::ResourceState::ColorAttachment}};
    fg::PassDesc first;
    first.name = "first";
    first.side_effect = true;
    first.writes = target_write;
    first.record = &record_grouped;
    first.user = &fixture;
    const auto added_first = graph.add_pass(first);
    fg::PassDesc second = first;
    second.name = "second";
    const auto added_second = graph.add_pass(second);

    fg::ResourceAccess target_read[]{
        fg::ResourceAccess{graph_target, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess buffer_write[]{
        fg::ResourceAccess{graph_buffer, fg::ResourceState::TransferDst}};
    fg::PassDesc transfer;
    transfer.kind = fg::PassKind::Transfer;
    transfer.name = "transfer";
    transfer.side_effect = true;
    transfer.reads = target_read;
    transfer.writes = buffer_write;
    transfer.record = &record_transfer;
    transfer.user = &fixture;
    const auto added_transfer = graph.add_pass(transfer);
    ok = expect(added_first.has_value() && added_second.has_value() && added_transfer.has_value(),
                "the Vulkan execution graph is declared") &&
         ok;

    fg::CompiledFrameGraph plan(limits);
    const auto compiled = plan.compile(graph, fg::CompileDesc{});
    ok = expect(compiled.has_value() && plan.valid(), "the Vulkan execution graph compiles") && ok;
    if (!compiled) {
        return 1;
    }
    ok = expect(plan.render_passes().size() == 1 && plan.render_passes()[0].pass_count == 2 &&
                    plan.render_passes()[0].attachment == graph_target &&
                    plan.passes()[2].render_pass == fg::kInvalidFrameGraphIndex,
                "the two compatible graphics passes form one group") &&
         ok;
    std::vector<fg::FrameGraphResourceBinding> bindings(plan.resource_count());
    bindings[graph_target.index].target = target.get();
    bindings[graph_buffer.index].buffer = buffer.get();
    std::vector<rhi::ResourceStateTransition> scratch(limits.max_transitions);
    auto commands = device->create_command_list();
    ok = expect(fg::record_frame_graph(plan, *commands, bindings, scratch),
                "the Vulkan graph records with transitions and grouping") &&
         ok;
    commands->submit();
    device->wait_idle();
    ok = expect(fixture.grouped_calls == 2 && fixture.transfer_calls == 1,
                "the grouped callbacks and transfer pass each ran once") &&
         ok;
    std::array<std::uint8_t, kBytes> pixels{};
    buffer->read(pixels.data(), pixels.size());
    ok = expect(pixels[3] == 0xFFU && pixels[kBytes - 1] == 0xFFU,
                "the copied target carries the cleared color with opaque alpha") &&
         ok;
    ok = expect(tessera::rendering::vulkan::validation_message_count() == 0,
                "grouped pass and abstract transitions are validation-clean") &&
         ok;
    if (!ok) {
        tessera::testing::err() << "frame_graph_vulkan: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "frame_graph_vulkan: all checks passed\n";
    return 0;
}
