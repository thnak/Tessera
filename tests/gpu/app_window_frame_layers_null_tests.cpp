// SPDX-License-Identifier: MIT
//
// The window frame's underlay/overlay graph passes (ADR-146 landing 4, issue #1850) on the null
// backend: with the hooks absent the compiled plan is exactly the plain paint/compose
// configuration, with them present the passes are ordered underlay -> paint -> overlay -> compose,
// each declares the frame target's write state (ColorAttachment for a render hook, TransferDst for
// a transfer hook), the compiler derives the required transitions, and recording calls the
// callbacks in that order. Clearing the hooks compiles byte-for-byte the plain plan again.

#include "frame_layer_pass.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace {

namespace app = tessera::app;
namespace detail = tessera::app::detail;
namespace fg = tessera::rendering::frame_graph;
namespace rhi = tessera::rendering::rhi;

constexpr std::uint32_t kUnderlay = 1;
constexpr std::uint32_t kPaint = 2;
constexpr std::uint32_t kOverlay = 3;
constexpr std::uint32_t kCompose = 4;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_window_frame_layers_null: " << message << "\n";
    }
    return condition;
}

rhi::RenderTargetDesc small_target(rhi::Color clear = {}) {
    rhi::RenderTargetDesc desc;
    desc.extent = {8, 8};
    desc.clear_color = clear;
    return desc;
}

struct OrderLog {
    std::vector<std::uint32_t> calls;

    void push(std::uint32_t marker) {
        calls.push_back(marker);
    }
};

struct LayerProbe {
    OrderLog* log = nullptr;
    std::uint32_t marker = 0;
};

void layer_record(void* user, const app::FrameLayerContext& context) {
    auto* probe = static_cast<LayerProbe*>(user);
    probe->log->push(probe->marker);
    // The hook owns its pass, like a real render hook: a clear pass over the frame target.
    rhi::RenderTargetDesc desc = small_target();
    desc.extent = context.target.extent();
    desc.format = context.target.format();
    desc.sample_count = context.target.sample_count();
    context.commands.begin_render_pass(context.target, desc);
    context.commands.end_render_pass();
}

bool never_requests(void*) {
    return false;
}

struct GraphProbe {
    OrderLog* log = nullptr;
    std::uint32_t marker = 0;
    rhi::RenderTarget* target = nullptr;
};

void paint_record(void* user, const fg::FrameGraphPassContext& context) {
    auto* probe = static_cast<GraphProbe*>(user);
    probe->log->push(probe->marker);
    context.commands->begin_render_pass(*probe->target, small_target());
    context.commands->end_render_pass();
}

void compose_record(void* user, const fg::FrameGraphPassContext& context) {
    auto* probe = static_cast<GraphProbe*>(user);
    probe->log->push(probe->marker);
    context.commands->begin_render_pass(*probe->target, small_target());
    context.commands->end_render_pass();
}

// One compiled window-like configuration: the frame target resource, the layer passes supplied by
// the shared helper, the UI paint pass in the middle and, optionally, a compose pass reading the
// target (the offscreen/blit configuration). Holds every pass's user state for the plan's lifetime.
struct Configuration {
    explicit Configuration()
        : graph(fg::FrameGraphLimits{4, 6, 16, 4, 16, 16}),
          plan(fg::FrameGraphLimits{4, 6, 16, 4, 16, 16}) {}

    fg::FrameGraph graph;
    fg::CompiledFrameGraph plan;
    detail::FrameLayerPassState underlay;
    detail::FrameLayerPassState overlay;
    OrderLog log;
    GraphProbe paint_probe;
    GraphProbe compose_probe;
    fg::ResourceId paint{};
    fg::ResourceId image{};

    bool build(rhi::Device& device, rhi::RenderTarget& target, rhi::RenderTarget* image_target,
               const app::FrameLayerHook* underlay_hook, const app::FrameLayerHook* overlay_hook,
               bool with_compose) {
        graph.reset();
        log.calls.clear();

        fg::ResourceDesc paint_desc;
        paint_desc.kind = fg::ResourceKind::RenderTarget;
        paint_desc.lifetime = fg::ResourceLifetime::Imported;
        paint_desc.extent = {8, 8};
        paint_desc.initial_state = fg::ResourceState::ColorAttachment;
        const auto paint_id = graph.add_resource(paint_desc);
        if (!paint_id) {
            return false;
        }
        paint = *paint_id;

        underlay.hook = underlay_hook;
        underlay.device = &device;
        underlay.target = &target;
        overlay.hook = overlay_hook;
        overlay.device = &device;
        overlay.target = &target;
        if (!detail::add_frame_layer_pass(graph, underlay, "underlay", paint)) {
            return false;
        }

        const fg::ResourceAccess paint_write[]{
            fg::ResourceAccess{paint, fg::ResourceState::ColorAttachment}};
        fg::PassDesc paint_pass;
        paint_pass.kind = fg::PassKind::Graphics;
        paint_pass.self_managed = true;
        paint_pass.side_effect = true;
        paint_pass.name = "paint";
        paint_pass.writes = paint_write;
        paint_pass.record = &paint_record;
        paint_probe = GraphProbe{&log, kPaint, &target};
        paint_pass.user = &paint_probe;
        if (!graph.add_pass(paint_pass)) {
            return false;
        }
        if (!detail::add_frame_layer_pass(graph, overlay, "overlay", paint)) {
            return false;
        }

        if (with_compose) {
            fg::ResourceDesc image_desc;
            image_desc.kind = fg::ResourceKind::PresentTarget;
            image_desc.lifetime = fg::ResourceLifetime::Imported;
            image_desc.extent = {8, 8};
            image_desc.initial_state = fg::ResourceState::TransferDst;
            const auto image_id = graph.add_resource(image_desc);
            if (!image_id) {
                return false;
            }
            image = *image_id;
            const fg::ResourceAccess reads[]{
                fg::ResourceAccess{paint, fg::ResourceState::TransferSrc}};
            const fg::ResourceAccess writes[]{
                fg::ResourceAccess{image, fg::ResourceState::TransferDst}};
            fg::PassDesc compose_pass;
            compose_pass.kind = fg::PassKind::Transfer;
            compose_pass.self_managed = true;
            compose_pass.side_effect = true;
            compose_pass.name = "compose";
            compose_pass.reads = reads;
            compose_pass.writes = writes;
            compose_pass.record = &compose_record;
            compose_probe = GraphProbe{&log, kCompose, image_target};
            compose_pass.user = &compose_probe;
            if (!graph.add_pass(compose_pass)) {
                return false;
            }
        }

        fg::CompileDesc desc;
        desc.key.extent = {8, 8};
        return plan.compile(graph, desc).has_value() && plan.valid();
    }
};

// Every fact the configuration gate compares: resources, pass order and the declared reads/writes,
// and every transition and terminal transition. Two plans with equal text are the same
// configuration; the unregister test compares the plain plan with the cleared one this way.
std::string describe(const fg::CompiledFrameGraph& plan) {
    std::string out;
    out += "resources " + std::to_string(plan.resources().size()) + "\n";
    for (const fg::ResourceDesc& resource : plan.resources()) {
        out += "  resource kind=" + std::to_string(static_cast<int>(resource.kind)) +
               " lifetime=" + std::to_string(static_cast<int>(resource.lifetime)) +
               " extent=" + std::to_string(resource.extent.width) + "x" +
               std::to_string(resource.extent.height) +
               " init=" + std::to_string(static_cast<int>(resource.initial_state)) + "\n";
    }
    out += "passes " + std::to_string(plan.passes().size()) + "\n";
    for (const fg::CompiledPass& pass : plan.passes()) {
        out += "  pass " + std::string(pass.name) +
               " kind=" + std::to_string(static_cast<int>(pass.kind)) +
               " queue=" + std::to_string(static_cast<int>(pass.queue)) +
               " side_effect=" + (pass.side_effect ? "1" : "0") +
               " self_managed=" + (pass.self_managed ? "1" : "0") + "\n";
        for (const fg::ResourceAccess& read : plan.reads(pass)) {
            out += "    read " + std::to_string(read.resource.index) +
                   " state=" + std::to_string(static_cast<int>(read.state)) + "\n";
        }
        for (const fg::ResourceAccess& write : plan.writes(pass)) {
            out += "    write " + std::to_string(write.resource.index) +
                   " state=" + std::to_string(static_cast<int>(write.state)) + "\n";
        }
        for (const fg::ResourceTransition& transition : plan.transitions(pass)) {
            out += "    transition " + std::to_string(transition.resource.index) + " " +
                   std::to_string(static_cast<int>(transition.before)) + "->" +
                   std::to_string(static_cast<int>(transition.after)) + "\n";
        }
    }
    for (const fg::ResourceTransition& transition : plan.terminal_transitions()) {
        out += "  terminal " + std::to_string(transition.resource.index) + " " +
               std::to_string(static_cast<int>(transition.before)) + "->" +
               std::to_string(static_cast<int>(transition.after)) + "\n";
    }
    return out;
}

} // namespace

int main() {
    bool ok = true;
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    auto target = device->create_render_target(small_target());
    auto image = device->create_render_target(small_target());

    LayerProbe underlay_probe{};
    LayerProbe overlay_probe{};
    app::FrameLayerHook underlay_hook;
    underlay_hook.record = &layer_record;
    underlay_hook.wants_frame = &never_requests;
    underlay_hook.user = &underlay_probe;
    app::FrameLayerHook overlay_hook;
    overlay_hook.usage = app::FrameLayerUsage::TransferWrite;
    overlay_hook.record = &layer_record;
    overlay_hook.user = &overlay_probe;
    const app::FrameLayerHook inactive_hook{};

    // 1. No hooks: the plain configuration, one paint pass writing the target.
    Configuration plain;
    underlay_probe = LayerProbe{&plain.log, kUnderlay};
    overlay_probe = LayerProbe{&plain.log, kOverlay};
    ok = expect(plain.build(*device, *target, image.get(), nullptr, nullptr, false),
                "the plain configuration compiles") &&
         ok;
    ok = expect(plain.plan.passes().size() == 1 && plain.plan.passes()[0].name == "paint",
                "without hooks the plan is only the paint pass") &&
         ok;
    ok = expect(!plain.plan.passes().empty() &&
                    plain.plan.writes(plain.plan.passes()[0]).size() == 1 &&
                    plain.plan.writes(plain.plan.passes()[0])[0].state ==
                        fg::ResourceState::ColorAttachment,
                "the paint pass writes the frame target as a color attachment") &&
         ok;
    ok = expect(plain.plan.passes()[0].transition_count == 0,
                "the plain paint pass needs no derived transition") &&
         ok;
    const std::string plain_description = describe(plain.plan);

    // 2. Both hooks: compile order underlay -> paint -> overlay, then the compose pass.
    Configuration layered;
    underlay_probe = LayerProbe{&layered.log, kUnderlay};
    overlay_probe = LayerProbe{&layered.log, kOverlay};
    ok = expect(layered.build(*device, *target, image.get(), &underlay_hook, &overlay_hook, true),
                "the layered configuration compiles") &&
         ok;
    const auto passes = layered.plan.passes();
    ok = expect(passes.size() == 4, "both hooks add one pass each around the paint pass") && ok;
    if (passes.size() == 4) {
        ok = expect(passes[0].name == "underlay" && passes[1].name == "paint" &&
                        passes[2].name == "overlay" && passes[3].name == "compose",
                    "the compiled order is underlay, paint, overlay, compose") &&
             ok;
        const auto underlay_writes = layered.plan.writes(passes[0]);
        const auto overlay_writes = layered.plan.writes(passes[2]);
        ok = expect(underlay_writes.size() == 1 && underlay_writes[0].resource == layered.paint &&
                        underlay_writes[0].state == fg::ResourceState::ColorAttachment,
                    "the render underlay declares the frame target as a color attachment") &&
             ok;
        ok = expect(overlay_writes.size() == 1 && overlay_writes[0].resource == layered.paint &&
                        overlay_writes[0].state == fg::ResourceState::TransferDst,
                    "the transfer overlay declares the frame target as a transfer destination") &&
             ok;
        const auto overlay_transitions = layered.plan.transitions(passes[2]);
        ok = expect(overlay_transitions.size() == 1 &&
                        overlay_transitions[0].resource == layered.paint &&
                        overlay_transitions[0].before == fg::ResourceState::ColorAttachment &&
                        overlay_transitions[0].after == fg::ResourceState::TransferDst,
                    "a transition into TransferDst precedes the transfer overlay") &&
             ok;
        const auto compose_reads = layered.plan.reads(passes[3]);
        const auto compose_transitions = layered.plan.transitions(passes[3]);
        ok = expect(compose_reads.size() == 1 && compose_reads[0].resource == layered.paint &&
                        compose_reads[0].state == fg::ResourceState::TransferSrc,
                    "the compose pass reads the frame target as a transfer source") &&
             ok;
        ok = expect(compose_transitions.size() == 1 &&
                        compose_transitions[0].resource == layered.paint &&
                        compose_transitions[0].before == fg::ResourceState::TransferDst &&
                        compose_transitions[0].after == fg::ResourceState::TransferSrc,
                    "a transition into TransferSrc precedes the compose pass") &&
             ok;
    }

    // 3. Recording calls the callbacks in compile order and emits the barriers.
    {
        auto commands = device->create_command_list();
        std::array<fg::FrameGraphResourceBinding, 4> bindings{};
        bindings[0].target = target.get();
        bindings[1].target = image.get();
        std::vector<rhi::ResourceStateTransition> scratch(16);
        const bool recorded =
            fg::record_frame_graph(layered.plan, *commands,
                                   std::span<const fg::FrameGraphResourceBinding>{
                                       bindings.data(), layered.plan.resource_count()},
                                   scratch);
        ok = expect(recorded, "the layered plan records") && ok;
        const std::vector<std::uint32_t> expected{kUnderlay, kPaint, kOverlay, kCompose};
        ok = expect(layered.log.calls == expected,
                    "the recording order is underlay, paint, overlay, compose") &&
             ok;
        const auto& stats =
            static_cast<const tessera::rendering::null::NullCommandList&>(*commands).stats();
        ok = expect(stats.transitions == 2,
                    "the transfer overlay and the compose pass each record one transition") &&
             ok;
        bool saw_overlay = false;
        bool saw_compose = false;
        for (const auto& transition : stats.resource_state_transitions) {
            if (transition.target != target.get()) {
                continue;
            }
            saw_overlay =
                saw_overlay || (transition.before == rhi::ResourceState::ColorAttachment &&
                                transition.after == rhi::ResourceState::TransferDst);
            saw_compose = saw_compose || (transition.before == rhi::ResourceState::TransferDst &&
                                          transition.after == rhi::ResourceState::TransferSrc);
        }
        ok = expect(saw_overlay, "the null log carries the color -> transfer-dst barrier") && ok;
        ok = expect(saw_compose, "the null log carries the transfer-dst -> transfer-src barrier") &&
             ok;
    }

    // 4. Clearing the hooks restores the plain configuration exactly.
    Configuration cleared;
    underlay_probe = LayerProbe{&cleared.log, kUnderlay};
    overlay_probe = LayerProbe{&cleared.log, kOverlay};
    ok = expect(cleared.build(*device, *target, image.get(), &inactive_hook, &inactive_hook, false),
                "an inactive (default-constructed) hook compiles as the plain configuration") &&
         ok;
    ok = expect(describe(cleared.plan) == plain_description,
                "unregistering restores the plain configuration byte-for-byte") &&
         ok;

    // 5. A registered hook that never asks for a frame is still no frame driver; the poll itself is
    //    covered on the host path (app_window_frame_layers). The graph half only asserts that the
    //    pass set depends on `record`, not on `wants_frame`.
    app::FrameLayerHook wants_only;
    wants_only.wants_frame = &never_requests;
    Configuration wants_only_config;
    underlay_probe = LayerProbe{&wants_only_config.log, kUnderlay};
    overlay_probe = LayerProbe{&wants_only_config.log, kOverlay};
    ok = expect(wants_only_config.build(*device, *target, image.get(), &wants_only, &wants_only,
                                        false),
                "a hook without a record callback compiles as the plain configuration") &&
         ok;
    ok = expect(describe(wants_only_config.plan) == plain_description,
                "a hook with no record callback declares no pass") &&
         ok;

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "app_window_frame_layers_null: ok\n";
    return 0;
}
