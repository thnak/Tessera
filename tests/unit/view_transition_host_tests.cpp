// SPDX-License-Identifier: MIT
//
// The view-transition host on the null backend (issue #1810): the controller's lifecycle driving
// the GPU images and compose pass, budget skips with their diagnostic, interruption, the skip
// rules, capture failure, and zero work after Finished. No wall clock: ticks carry fixed times.

#include "tessera/diagnostics/log.hpp"
#include "tessera/rendering/gpu/glass_compositor.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/frame/view_transition_host.hpp"

#include <cstdint>
#include <memory>
#include <string>

namespace {

using namespace tessera::rendering;
using namespace tessera::ui::animation;
using namespace tessera::ui::frame;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_transition_host: " << message << "\n";
    }
    return condition;
}

constexpr std::uint32_t kW = 64;
constexpr std::uint32_t kH = 32;
constexpr auto kFormat = rhi::TextureFormat::R8G8B8A8Unorm;

struct Rig {
    explicit Rig(std::uint64_t pool_bytes = 0, bool circle_clip = true)
        : device(null::create_null_device(rhi::DeviceDesc{})),
          blur(device->create_pipeline(rhi::PipelineDesc{})),
          composite(device->create_pipeline(rhi::PipelineDesc{})),
          circle(circle_clip ? device->create_pipeline(rhi::PipelineDesc{}) : nullptr),
          glass(*device, gpu::GlassPipelines{blur.get(), composite.get()},
                gpu::OffscreenTargetPoolConfig{4, pool_bytes, 0}, gpu::GlassLimits{}),
          images(glass.pool()),
          compositor(glass, images, circle.get()),
          textures(images),
          controller(&textures),
          frame_target(
              device->create_render_target(rhi::RenderTargetDesc{rhi::Extent2D{kW, kH}, kFormat})),
          reporter(&logger) {
        logger.set_config(tessera::diagnostics::LogConfig{
            tessera::diagnostics::LogLevel::Debug, tessera::diagnostics::all_categories(), true});
        logger.add_sink(sink);
        ViewTransitionEnvironment env;
        env.width = static_cast<float>(kW);
        env.height = static_cast<float>(kH);
        controller.set_environment(env);
        // The previous frame, as presented.
        auto prime = device->create_command_list();
        prime->begin_render_pass(*frame_target, pass_desc());
        prime->end_render_pass();
    }

    static rhi::RenderTargetDesc pass_desc() {
        return rhi::RenderTargetDesc{rhi::Extent2D{kW, kH}, kFormat};
    }
    static void resume(void* context) {
        auto* self = static_cast<Rig*>(context);
        self->commands->begin_render_pass(*self->frame_target, pass_desc());
    }
    null::NullCommandList& list() {
        return static_cast<null::NullCommandList&>(*commands);
    }

    ViewTransitionSpec spec(ViewTransitionEffect effect = ViewTransitionEffect::Crossfade) const {
        ViewTransitionSpec out;
        out.effect = effect;
        out.duration_ms = 100.0f;
        out.easing = Easing{};
        return out;
    }

    // One engine tick plus the frame it asks for. Returns the plan; `frames` counts command lists
    // that were recorded and submitted, which is what a present costs.
    ViewTransitionFramePlan tick(double now) {
        controller.tick(now);
        reporter.observe(controller, frame);
        const ViewTransitionFramePlan plan = plan_view_transition_frame(
            controller, images, 1.0f, compositor.circle_clip_supported());
        if (plan.kind == ViewTransitionFrameKind::Idle) {
            return plan;
        }
        ++frame;
        glass.begin_frame(frame, 2, kFormat);
        compositor.begin_frame(frame);
        commands = device->create_command_list();
        if (plan.kind == ViewTransitionFrameKind::Compose) {
            if (!capture_view_transition_old(controller, compositor, plan, *commands,
                                             *frame_target)) {
                commands->submit_async();
                ++frames;
                return plan;
            }
            rhi::RenderTarget* image = compositor.begin_new_image();
            commands->begin_render_pass(*image, compositor.new_image_desc());
            commands->end_render_pass();
            compositor.end_new_image();
            gpu::GlassCompositor::FrameContext ctx;
            ctx.commands = commands.get();
            ctx.target = frame_target.get();
            ctx.desc = pass_desc();
            ctx.extent = rhi::Extent2D{kW, kH};
            ctx.scissor = rhi::Scissor{0, 0, kW, kH};
            ctx.seam = gpu::GlassCompositor::PassSeam{this, &Rig::resume};
            (void)compose_view_transition_frame(controller, compositor, plan, ctx);
            commands->end_render_pass();
        } else {
            commands->begin_render_pass(*frame_target, pass_desc());
            commands->end_render_pass();
        }
        commands->submit_async();
        ++frames;
        return plan;
    }

    std::unique_ptr<rhi::Device> device;
    std::unique_ptr<rhi::Pipeline> blur;
    std::unique_ptr<rhi::Pipeline> composite;
    std::unique_ptr<rhi::Pipeline> circle;
    gpu::GlassCompositor glass;
    gpu::ViewTransitionImages images;
    gpu::ViewTransitionCompositor compositor;
    GpuViewTransitionTextures textures;
    ViewTransitionController controller;
    std::unique_ptr<rhi::RenderTarget> frame_target;
    std::unique_ptr<rhi::CommandList> commands;
    tessera::diagnostics::Logger logger;
    tessera::diagnostics::MemoryLogSink sink;
    ViewTransitionReporter reporter;
    std::uint64_t frame = 0;
    std::uint32_t frames = 0;
};

bool check_full_lifecycle_then_zero_work() {
    Rig rig;
    int applied = 0;
    auto handle = rig.controller.start([&applied] { ++applied; }, rig.spec());
    const auto first = rig.tick(0.0);
    if (!expect(applied == 1 && first.kind == ViewTransitionFrameKind::Compose && first.capture_old,
                "the first tick updates and asks for a capture plus compose") ||
        !expect(rig.images.held() && rig.images.old_captured() && rig.images.new_rendered(),
                "A was captured and B rendered in that frame") ||
        !expect(rig.list().stats().region_copies == 1 && rig.list().stats().draws == 1,
                "one capture copy, and at progress 0 only the opaque old base is drawn")) {
        return false;
    }
    const auto mid = rig.tick(0.05);
    if (!expect(mid.kind == ViewTransitionFrameKind::Compose && !mid.capture_old,
                "later frames do not capture again") ||
        !expect(rig.list().stats().region_copies == 0 && rig.list().stats().draws == 2,
                "no copy after the first frame; at progress 0.5 both layers are drawn")) {
        return false;
    }
    rig.tick(0.1); // progress 1: the last composed frame
    const auto done = rig.tick(0.11);
    const bool finished =
        handle.finished.resolved() && handle.finished.reason() == ViewTransitionSkipReason::None;
    const std::uint32_t frames_at_end = rig.frames;
    const auto after = rig.tick(0.2);
    rig.tick(0.3);
    return expect(done.kind == ViewTransitionFrameKind::Direct,
                  "Finished draws the live UI once") &&
           expect(after.kind == ViewTransitionFrameKind::Idle, "then asks for no frame") &&
           expect(finished && !rig.controller.needs_tick(), "finished resolved, loop may sleep") &&
           expect(!rig.images.held(), "images released at Finished") &&
           expect(rig.frames == frames_at_end,
                  "zero presents and zero submissions after Finished") &&
           expect(rig.sink.records().size() == 1 && rig.sink.records()[0].message.find(
                                                        ViewTransitionReporter::kFinishedCode) == 0,
                  "one finished record");
}

bool check_retirement_is_rotation_not_a_wait() {
    Rig rig;
    (void)rig.controller.start([] {}, rig.spec());
    rig.tick(0.0);
    rig.tick(0.1);
    rig.tick(0.11); // Finished: released, frame index unchanged
    const bool retained = rig.glass.pool_stats().bytes == kW * kH * 4 * 2;
    rig.glass.begin_frame(rig.frame + 2, 2, kFormat);
    return expect(retained, "the GPU may still read A and B: they are retired, not destroyed") &&
           expect(rig.glass.pool_stats().bytes == 0, "freed after the frames in flight rotated");
}

bool check_budget_skip_has_a_diagnostic() {
    Rig rig;
    ViewTransitionEnvironment env = rig.controller.environment();
    env.max_texture_bytes = kW * kH * 4 * 2 - 1;
    rig.controller.set_environment(env);
    int applied = 0;
    auto handle = rig.controller.start([&applied] { ++applied; }, rig.spec());
    const auto plan = rig.tick(0.0);
    const auto& records = rig.sink.records();
    return expect(applied == 1, "the update still ran: an instant change") &&
           expect(plan.kind == ViewTransitionFrameKind::Idle && rig.images.acquired_total() == 0,
                  "no image was created") &&
           expect(handle.finished.reason() == ViewTransitionSkipReason::Budget, "budget reason") &&
           expect(records.size() == 1 && records[0].level == tessera::diagnostics::LogLevel::Warn &&
                      records[0].message.find("reason=budget") != std::string::npos &&
                      records[0].message.find("limit=" + std::to_string(kW * kH * 4 * 2 - 1)) !=
                          std::string::npos,
                  "a Warn record names the reason, the bytes and the limit") &&
           expect(rig.reporter.budget_skips() == 1, "budget skips are counted");
}

bool check_pool_cap_refusal_is_a_budget_skip() {
    Rig rig(/*pool_bytes=*/16);
    auto handle = rig.controller.start([] {}, rig.spec());
    rig.tick(0.0);
    return expect(handle.finished.reason() == ViewTransitionSkipReason::Budget &&
                      rig.images.refused_total() == 1 && !rig.images.held(),
                  "the pool's own cap refusing the images also skips as budget");
}

bool check_interruption_recaptures_the_composed_output() {
    Rig rig;
    auto first = rig.controller.start([] {}, rig.spec());
    rig.tick(0.0);
    auto second = rig.controller.start([] {}, rig.spec());
    const auto plan = rig.tick(0.04);
    return expect(first.finished.reason() == ViewTransitionSkipReason::Interrupted,
                  "the running transition ends at once") &&
           expect(plan.kind == ViewTransitionFrameKind::Compose && plan.capture_old &&
                      rig.controller.old_image_is_composed_output(),
                  "the new transition captures the composed output as A") &&
           expect(rig.images.acquired_total() == 2 && rig.images.held(), "fresh images") &&
           expect(!second.finished.resolved(), "the second transition is still running");
}

bool check_resize_dpi_and_hide_skip_and_redraw_directly() {
    struct Change {
        const char* name;
        ViewTransitionSkipReason reason;
    };
    for (const Change change : {Change{"resize", ViewTransitionSkipReason::Resize},
                                Change{"dpi", ViewTransitionSkipReason::Resize},
                                Change{"hidden", ViewTransitionSkipReason::Hidden}}) {
        Rig rig;
        auto handle = rig.controller.start([] {}, rig.spec());
        rig.tick(0.0);
        ViewTransitionEnvironment env = rig.controller.environment();
        if (change.reason == ViewTransitionSkipReason::Hidden) {
            env.visible = false;
        } else if (change.name[0] == 'r') {
            env.width = static_cast<float>(kW) * 2.0f;
        } else {
            env.dpi_scale = 2.0f;
        }
        rig.controller.set_environment(env);
        const auto plan = rig.tick(0.02);
        if (!expect(handle.finished.reason() == change.reason, change.name) ||
            !expect(plan.kind == ViewTransitionFrameKind::Direct,
                    "the committed new UI is drawn directly with full damage") ||
            !expect(!rig.images.held(), "stale-size images are never kept")) {
            return false;
        }
        const std::uint32_t frames = rig.frames;
        rig.tick(0.04);
        if (!expect(rig.frames == frames, "idle after the direct redraw")) {
            return false;
        }
    }
    return true;
}

bool check_capture_failure_ends_with_the_capture_reason() {
    Rig rig;
    auto other =
        rig.device->create_render_target(rhi::RenderTargetDesc{rhi::Extent2D{kW / 2, kH}, kFormat});
    rig.frame_target = std::move(other); // the presented frame no longer matches the images
    auto handle = rig.controller.start([] {}, rig.spec());
    rig.tick(0.0);
    const auto next = rig.tick(0.02);
    return expect(handle.finished.reason() == ViewTransitionSkipReason::Capture,
                  "an unreadable presented frame skips with the capture reason") &&
           expect(next.kind == ViewTransitionFrameKind::Direct && !rig.images.held(),
                  "the new UI is drawn directly and the images are released") &&
           expect(rig.sink.records().size() == 1 &&
                      rig.sink.records()[0].level == tessera::diagnostics::LogLevel::Warn,
                  "reported as a warning");
}

bool check_circle_reveal_composes_with_the_sdf_clip() {
    Rig rig;
    (void)rig.controller.start([] {}, rig.spec(ViewTransitionEffect::CircleReveal));
    rig.tick(0.0);
    const auto plan = rig.tick(0.05);
    return expect(!plan.degraded_effect && plan.compose.new_layer.circle_clip,
                  "the SDF clip pipeline runs circle-reveal un-degraded") &&
           expect(plan.compose.new_layer.circle_x == static_cast<float>(kW) * 0.5f &&
                      plan.compose.new_layer.circle_y == static_cast<float>(kH) * 0.5f &&
                      plan.compose.new_layer.circle_radius > 15.0f &&
                      plan.compose.new_layer.circle_radius < 20.0f,
                  "the centre origin and progress-scaled radius reach the layer") &&
           expect(rig.list().stats().draws == 1,
                  "one fullscreen SDF composite replaces the two glass layers") &&
           expect(rig.images.held(), "images stay held while composing");
}

bool check_circle_reveal_degrades_without_the_sdf_pipeline() {
    Rig rig(0, /*circle_clip=*/false);
    (void)rig.controller.start([] {}, rig.spec(ViewTransitionEffect::CircleReveal));
    rig.tick(0.0);
    const auto plan = rig.tick(0.05);
    return expect(plan.degraded_effect && !plan.compose.new_layer.circle_clip,
                  "no SDF clip pipeline: composed as a cross-fade") &&
           expect(plan.compose.new_layer.opacity == 0.5f, "the fallback uses the progress") &&
           expect(rig.list().stats().draws == 2, "both layers are still drawn");
}

bool check_plan_scales_the_pseudo_tree_by_dpi() {
    Rig rig;
    ViewTransitionEnvironment env = rig.controller.environment();
    env.width = static_cast<float>(kW) / 2.0f;
    env.height = static_cast<float>(kH) / 2.0f;
    env.dpi_scale = 2.0f;
    rig.controller.set_environment(env);
    ViewTransitionSpec wipe = rig.spec(ViewTransitionEffect::Wipe);
    wipe.wipe_direction = WipeDirection::Right;
    (void)rig.controller.start([] {}, wipe);
    rig.controller.tick(0.0);
    rig.controller.tick(0.05); // progress 0.5
    const auto plan = plan_view_transition_frame(rig.controller, rig.images, 2.0f,
                                                 rig.compositor.circle_clip_supported());
    return expect(plan.kind == ViewTransitionFrameKind::Compose, "composing") &&
           expect(plan.compose.new_layer.inset_right == 32.0f,
                  "half of the 32 css px window width, as 32 device px at 2x");
}

} // namespace

int main() {
    bool ok = true;
    ok = check_full_lifecycle_then_zero_work() && ok;
    ok = check_retirement_is_rotation_not_a_wait() && ok;
    ok = check_budget_skip_has_a_diagnostic() && ok;
    ok = check_pool_cap_refusal_is_a_budget_skip() && ok;
    ok = check_interruption_recaptures_the_composed_output() && ok;
    ok = check_resize_dpi_and_hide_skip_and_redraw_directly() && ok;
    ok = check_capture_failure_ends_with_the_capture_reason() && ok;
    ok = check_circle_reveal_composes_with_the_sdf_clip() && ok;
    ok = check_circle_reveal_degrades_without_the_sdf_pipeline() && ok;
    ok = check_plan_scales_the_pseudo_tree_by_dpi() && ok;
    if (!ok) {
        tessera::testing::err() << "view_transition_host: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "view_transition_host: all checks passed\n";
    return 0;
}
