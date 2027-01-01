// SPDX-License-Identifier: MIT
//
// View-transition capture and compose on the null backend (issue #1810): command-level assertions
// for the two images, the old-image capture, the cross-fade / wipe / slide composites and the
// pool-charged, rotation-retired memory. Pixels need lavapipe goldens (Linux), not this test.

#include "tessera/rendering/gpu/glass_compositor.hpp"
#include "tessera/rendering/gpu/view_transition_compose.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <limits>
#include <memory>

namespace {

using namespace tessera::rendering;
using gpu::ViewTransitionComposeStatus;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_transition_compose: " << message << "\n";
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
          frame_target(
              device->create_render_target(rhi::RenderTargetDesc{rhi::Extent2D{kW, kH}, kFormat})) {
    }

    void begin_frame(std::uint64_t index) {
        frame = index;
        glass.begin_frame(index, 2, kFormat);
        compositor.begin_frame(index);
        commands = device->create_command_list();
    }
    null::NullCommandList& list() {
        return static_cast<null::NullCommandList&>(*commands);
    }
    // The frame target as it looks after the previous frame was presented.
    void present_something() {
        auto prime = device->create_command_list();
        prime->begin_render_pass(*frame_target,
                                 rhi::RenderTargetDesc{rhi::Extent2D{kW, kH}, kFormat});
        prime->end_render_pass();
    }
    void render_new_image() {
        rhi::RenderTarget* image = compositor.begin_new_image();
        commands->begin_render_pass(*image, compositor.new_image_desc());
        commands->end_render_pass();
        compositor.end_new_image();
    }
    static void resume(void* context) {
        auto* self = static_cast<Rig*>(context);
        self->commands->begin_render_pass(*self->frame_target,
                                          rhi::RenderTargetDesc{rhi::Extent2D{kW, kH}, kFormat});
        ++self->reopened;
    }
    gpu::GlassCompositor::FrameContext frame_context() {
        gpu::GlassCompositor::FrameContext ctx;
        ctx.commands = commands.get();
        ctx.target = frame_target.get();
        ctx.desc = rhi::RenderTargetDesc{rhi::Extent2D{kW, kH}, kFormat};
        ctx.extent = rhi::Extent2D{kW, kH};
        ctx.scissor = rhi::Scissor{0, 0, kW, kH};
        ctx.seam = gpu::GlassCompositor::PassSeam{this, &Rig::resume};
        return ctx;
    }

    std::unique_ptr<rhi::Device> device;
    std::unique_ptr<rhi::Pipeline> blur;
    std::unique_ptr<rhi::Pipeline> composite;
    std::unique_ptr<rhi::Pipeline> circle;
    gpu::GlassCompositor glass;
    gpu::ViewTransitionImages images;
    gpu::ViewTransitionCompositor compositor;
    std::unique_ptr<rhi::RenderTarget> frame_target;
    std::unique_ptr<rhi::CommandList> commands;
    std::uint64_t frame = 0;
    int reopened = 0;
};

// Opens frame 1 with both images captured and rendered, the state compose() needs.
bool ready_rig(Rig& rig) {
    rig.present_something();
    rig.begin_frame(1);
    return rig.images.acquire(rhi::Extent2D{kW, kH}) &&
           rig.compositor.capture_old(*rig.commands, *rig.frame_target) &&
           (rig.render_new_image(), true);
}

bool check_images_charge_the_pool_and_refuse_over_the_cap() {
    Rig rig(/*pool_bytes=*/kW * kH * 4 * 2 - 1);
    rig.begin_frame(1);
    const bool refused = !rig.images.acquire(rhi::Extent2D{kW, kH});
    Rig ok;
    ok.begin_frame(1);
    const bool taken = ok.images.acquire(rhi::Extent2D{kW, kH});
    return expect(refused && rig.images.refused_total() == 1 && !rig.images.held(),
                  "a pool cap below A plus B refuses and holds nothing") &&
           expect(taken && ok.images.held() && ok.images.bytes() == kW * kH * 4 * 2,
                  "A plus B are charged at extent times texel size") &&
           expect(ok.glass.pool_stats().bytes == kW * kH * 4 * 2, "the pool carries the charge") &&
           expect(!ok.images.acquire(rhi::Extent2D{kW, kH}), "a second acquire while held refuses");
}

bool check_capture_copies_the_presented_frame_into_a() {
    Rig rig;
    rig.present_something();
    rig.begin_frame(1);
    if (!expect(rig.images.acquire(rhi::Extent2D{kW, kH}), "acquire")) {
        return false;
    }
    if (!expect(rig.compositor.capture_old(*rig.commands, *rig.frame_target), "capture runs")) {
        return false;
    }
    const auto& copies = rig.list().stats().target_region_copies;
    return expect(copies.size() == 1 && copies[0].source_region.width == kW &&
                      copies[0].source_region.height == kH && copies[0].destination_offset.x == 0,
                  "one full-frame copy into A") &&
           expect(rig.images.old_captured(), "A is marked captured");
}

bool check_capture_refuses_a_mismatched_or_missing_image() {
    Rig rig;
    rig.begin_frame(1);
    auto other =
        rig.device->create_render_target(rhi::RenderTargetDesc{rhi::Extent2D{kW / 2, kH}, kFormat});
    const bool no_images = !rig.compositor.capture_old(*rig.commands, *rig.frame_target);
    (void)rig.images.acquire(rhi::Extent2D{kW, kH});
    const bool wrong_size = !rig.compositor.capture_old(*rig.commands, *other);
    return expect(no_images, "no images held: no capture") &&
           expect(wrong_size && rig.list().stats().region_copies == 0,
                  "a size mismatch records nothing");
}

bool check_compose_requires_both_images() {
    Rig rig;
    rig.present_something();
    rig.begin_frame(1);
    (void)rig.images.acquire(rhi::Extent2D{kW, kH});
    const auto before = rig.compositor.compose(rig.frame_context(), {});
    (void)rig.compositor.capture_old(*rig.commands, *rig.frame_target);
    const auto only_old = rig.compositor.compose(rig.frame_context(), {});
    return expect(before == ViewTransitionComposeStatus::NotReady &&
                      only_old == ViewTransitionComposeStatus::NotReady,
                  "compose waits for A and B") &&
           expect(rig.list().stats().draws == 0, "nothing was drawn");
}

bool check_crossfade_draws_an_opaque_base_then_the_new_image() {
    Rig rig;
    if (!expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    gpu::ViewTransitionComposePlan plan;
    plan.old_layer.opacity = 0.5f;
    plan.old_layer.z_index = 1;
    plan.new_layer.opacity = 0.5f;
    plan.new_layer.z_index = 2;
    const auto status = rig.compositor.compose(rig.frame_context(), plan);
    const auto& stats = rig.list().stats();
    return expect(status == ViewTransitionComposeStatus::Composed, "composed") &&
           expect(stats.draws == 2 && stats.sampled_target_binds == 2 && rig.reopened == 2,
                  "two layer composites, each reopening the frame pass") &&
           expect(stats.draw_records[0].scissor.width == kW &&
                      stats.draw_records[1].scissor.width == kW,
                  "both cover the window") &&
           expect(rig.compositor.layer_draws() == 2 && rig.compositor.composes() == 1, "counters");
}

bool check_wipe_cuts_the_new_image_by_its_inset() {
    Rig rig;
    if (!expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    gpu::ViewTransitionComposePlan plan;
    plan.new_layer.z_index = 2;
    plan.new_layer.inset_right = 40.0f; // new image visible over the left 24 px
    const auto status = rig.compositor.compose(rig.frame_context(), plan);
    const auto& records = rig.list().stats().draw_records;
    return expect(status == ViewTransitionComposeStatus::Composed && records.size() == 2,
                  "composed") &&
           expect(records[1].scissor.x == 0 && records[1].scissor.width == 24 &&
                      records[1].scissor.height == kH,
                  "the top layer is scissored to its inset rectangle");
}

bool check_slide_translates_and_clips_to_the_window() {
    Rig rig;
    if (!expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    gpu::ViewTransitionComposePlan plan;
    plan.old_layer.translate_x = -16.0f;
    plan.new_layer.translate_x = 48.0f;
    plan.new_layer.z_index = 2;
    const auto status = rig.compositor.compose(rig.frame_context(), plan);
    const auto& records = rig.list().stats().draw_records;
    return expect(status == ViewTransitionComposeStatus::Composed && records.size() == 2,
                  "composed") &&
           expect(records[0].scissor.x == 0 && records[0].scissor.width == 48,
                  "old image moved left leaves its right 48 px") &&
           expect(records[1].scissor.x == 48 && records[1].scissor.width == 16,
                  "new image entering from the right shows 16 px");
}

// covers() lets a caller skip painting under the composite, so it must be false whenever one pixel
// of what the target held before could show.
bool check_covers_only_when_the_base_hides_the_window() {
    using gpu::ViewTransitionCompositor;
    const auto covers = [](auto change) {
        gpu::ViewTransitionComposePlan plan;
        plan.old_layer.z_index = 1;
        plan.new_layer.z_index = 2;
        change(plan);
        return ViewTransitionCompositor::covers(plan, rhi::Extent2D{kW, kH});
    };
    using Plan = gpu::ViewTransitionComposePlan;
    return expect(covers([](Plan& p) { p.new_layer.opacity = 0.5f; }), "crossfade covers") &&
           expect(covers([](Plan& p) { p.new_layer.inset_right = 40.0f; }), "wipe covers") &&
           expect(covers([](Plan& p) {
                      p.new_layer.circle_clip = true;
                      p.old_layer.translate_x = 9.0f;
                  }),
                  "the clip pass writes every pixel") &&
           expect(covers([](Plan& p) {
                      p.old_layer.translate_x = -16.0f;
                      p.new_layer.translate_x = 48.0f;
                  }),
                  "a slide's images meet") &&
           expect(!covers([](Plan& p) {
               p.old_layer.translate_x = -16.0f;
               p.new_layer.translate_x = 49.0f;
           }),
                  "a slide may leave a gap") &&
           expect(!covers([](Plan& p) {
               p.old_layer.translate_x = -16.0f;
               p.new_layer.translate_x = 48.0f;
               p.new_layer.opacity = 0.5f;
           }),
                  "a translucent half of a slide") &&
           expect(!covers([](Plan& p) { p.old_layer.inset_top = 1.0f; }), "a cut base") &&
           expect(!covers([](Plan& p) {
               p.old_layer.z_index = 3;
               p.new_layer.translate_y = 4.0f;
           }),
                  "the new image is the base when it is lower") &&
           expect(!covers([](Plan& p) {
               p.opaque_base = false;
               p.old_layer.opacity = 0.9f;
           }),
                  "a translucent base") &&
           expect(!ViewTransitionCompositor::covers(Plan{}, rhi::Extent2D{}), "no window");
}

bool check_invisible_layers_still_reopen_the_pass() {
    Rig rig;
    if (!expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    gpu::ViewTransitionComposePlan plan;
    plan.old_layer.translate_x = static_cast<float>(kW); // off the window
    plan.new_layer.translate_x = static_cast<float>(kW);
    plan.new_layer.z_index = 2;
    const auto status = rig.compositor.compose(rig.frame_context(), plan);
    return expect(status == ViewTransitionComposeStatus::Composed &&
                      rig.list().stats().draws == 0 && rig.reopened == 1,
                  "no draw, but the broken pass is reopened once");
}

bool check_circle_clip_and_size_mismatch_record_nothing() {
    Rig rig;
    if (!expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    auto small =
        rig.device->create_render_target(rhi::RenderTargetDesc{rhi::Extent2D{kW / 2, kH}, kFormat});
    auto ctx = rig.frame_context();
    ctx.target = small.get();
    const auto mismatch = rig.compositor.compose(ctx, {});
    return expect(mismatch == ViewTransitionComposeStatus::Unavailable, "size mismatch") &&
           expect(rig.list().stats().draws == 0 && rig.reopened == 0, "nothing recorded");
}

bool check_circle_clip_without_a_pipeline_is_unsupported() {
    Rig rig(/*pool_bytes=*/0, /*circle_clip=*/false);
    if (!expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    gpu::ViewTransitionComposePlan plan;
    plan.new_layer.circle_clip = true;
    plan.new_layer.circle_x = 32.0f;
    plan.new_layer.circle_y = 16.0f;
    plan.new_layer.circle_radius = 10.0f;
    return expect(!rig.compositor.circle_clip_supported(), "no SDF clip pipeline") &&
           expect(rig.compositor.compose(rig.frame_context(), plan) ==
                      ViewTransitionComposeStatus::UnsupportedClip,
                  "a circle clip is reported, not guessed") &&
           expect(rig.list().stats().draws == 0 && rig.reopened == 0, "nothing recorded");
}

bool check_circle_clip_records_the_sdf_composite() {
    Rig rig;
    if (!expect(rig.compositor.circle_clip_supported(), "null device supports the SDF clip") ||
        !expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    gpu::ViewTransitionComposePlan plan;
    plan.old_layer.z_index = 1;
    plan.new_layer.z_index = 2;
    plan.new_layer.circle_clip = true;
    plan.new_layer.circle_x = 32.0f;
    plan.new_layer.circle_y = 16.0f;
    plan.new_layer.circle_radius = 12.0f;
    const auto status = rig.compositor.compose(rig.frame_context(), plan);
    const auto& stats = rig.list().stats();
    const auto& order = stats.command_order;
    const std::size_t tail = order.size() >= 6 ? order.size() - 6 : 0;
    const auto kind_at = [&](std::size_t index) {
        return index < order.size() ? order[index] : null::NullCommandKind::Submit;
    };
    return expect(status == ViewTransitionComposeStatus::Composed, "composed") &&
           expect(stats.draws == 1 && stats.vertices == 3, "one fullscreen draw for both layers") &&
           expect(stats.sampled_target_binds == 2 && stats.sampled_targets.size() == 2 &&
                      stats.sampled_targets[0].slot == 0 && stats.sampled_targets[1].slot == 1,
                  "old and new are bound as sampled targets at slots 0 and 1") &&
           expect(rig.reopened == 1, "the broken frame pass is reopened once") &&
           expect(order.size() >= 6 && kind_at(tail) == null::NullCommandKind::BindPipeline &&
                      kind_at(tail + 1) == null::NullCommandKind::BindSampledTarget &&
                      kind_at(tail + 2) == null::NullCommandKind::BindSampledTarget &&
                      kind_at(tail + 3) == null::NullCommandKind::BeginRenderPass &&
                      kind_at(tail + 4) == null::NullCommandKind::BindPipeline &&
                      kind_at(tail + 5) == null::NullCommandKind::Draw,
                  "pipeline and both sampled binds precede the render pass") &&
           expect(rig.compositor.layer_draws() == 1 && rig.compositor.composes() == 1, "counters");
}

// A pre-warmed clip pipeline arrives after the compositor exists. It is lent to the live one: the
// images a submitted frame may still read stay where they are, and nothing is rebuilt.
bool check_a_late_circle_pipeline_keeps_the_images() {
    Rig rig(/*pool_bytes=*/0, /*circle_clip=*/false);
    if (!expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    const rhi::RenderTarget* const old_image = rig.images.old_image();
    const std::uint64_t held = rig.glass.pool_stats().bytes;
    const auto late = rig.device->create_pipeline(rhi::PipelineDesc{});
    rig.compositor.set_circle_clip_pipeline(late.get());
    gpu::ViewTransitionComposePlan plan;
    plan.new_layer.z_index = 2;
    plan.new_layer.circle_clip = true;
    plan.new_layer.circle_radius = 12.0f;
    return expect(rig.compositor.circle_clip_supported(), "the late pipeline is used") &&
           expect(rig.images.old_image() == old_image && rig.glass.pool_stats().bytes == held,
                  "no target was destroyed or created") &&
           expect(rig.compositor.compose(rig.frame_context(), plan) ==
                      ViewTransitionComposeStatus::Composed,
                  "the circle clip composes");
}

bool check_shader_constants_pack_and_fold_the_opaque_base() {
    gpu::ViewTransitionComposePlan plan;
    plan.old_layer.opacity = 0.25f;
    plan.old_layer.translate_x = -4.0f;
    plan.old_layer.translate_y = 3.0f;
    plan.old_layer.z_index = 1;
    plan.new_layer.opacity = 2.0f;
    plan.new_layer.translate_x = std::numeric_limits<float>::quiet_NaN();
    plan.new_layer.circle_clip = true;
    plan.new_layer.circle_x = 32.0f;
    plan.new_layer.circle_y = 16.0f;
    plan.new_layer.circle_radius = -5.0f;
    plan.new_layer.z_index = 2;
    const auto pc = gpu::ViewTransitionCompositor::shader_constants({kW, kH}, plan);
    const bool packed =
        expect(pc.extent_flags[0] == kW && pc.extent_flags[1] == kH, "extent packs") &&
        expect(pc.old_style[0] == 1.0f && pc.old_style[1] == -4.0f && pc.old_style[2] == 3.0f &&
                   pc.old_style[3] == 0.0f,
               "the lower layer's opacity is folded to 1 by opaque_base") &&
        expect(pc.new_style[0] == 1.0f && pc.new_style[1] == 0.0f && pc.new_style[3] == 1.0f,
               "new style clamps opacity, sanitizes NaN and packs the circle clip") &&
        expect(pc.new_circle[0] == 32.0f && pc.new_circle[1] == 16.0f && pc.new_circle[2] == 0.0f &&
                   pc.new_circle[3] == 2.0f,
               "circle packs centre, clamped radius and z-order");

    // When the new image is the lower layer, the fold follows z-order instead of the old/new slots,
    // and the inset clip wins the kind when its edges are non-zero.
    gpu::ViewTransitionComposePlan swapped;
    swapped.opaque_base = false;
    swapped.old_layer.z_index = 2;
    swapped.old_layer.opacity = 0.5f;
    swapped.old_layer.inset_top = 1.0f;
    swapped.new_layer.z_index = 1;
    swapped.new_layer.opacity = 0.75f;
    const auto swapped_pc = gpu::ViewTransitionCompositor::shader_constants({kW, kH}, swapped);
    return packed &&
           expect(swapped_pc.old_style[0] == 0.5f && swapped_pc.old_style[3] == 2.0f &&
                      swapped_pc.old_inset[0] == 1.0f,
                  "opaque_base off keeps both opacities and packs an inset clip") &&
           expect(swapped_pc.new_style[0] == 0.75f && swapped_pc.new_style[3] == 0.0f,
                  "the new layer keeps its opacity");
}

bool check_release_retires_behind_the_frames_in_flight() {
    Rig rig;
    if (!expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    const std::uint64_t held = rig.glass.pool_stats().bytes;
    rig.images.release();
    const bool still_charged_same_frame = rig.glass.pool_stats().bytes == held;
    rig.begin_frame(2);
    const bool still_charged_next = rig.glass.pool_stats().bytes == held;
    rig.begin_frame(3);
    return expect(held == kW * kH * 4 * 2, "A plus B were charged") &&
           expect(still_charged_same_frame && still_charged_next,
                  "targets live until the frames that may read them rotated") &&
           expect(rig.glass.pool_stats().bytes == 0, "freed once rotated, with no wait") &&
           expect(!rig.images.held(), "released");
}

bool check_release_complete_frees_at_once() {
    Rig rig;
    if (!expect(ready_rig(rig), "rig ready")) {
        return false;
    }
    rig.images.release_complete();
    return expect(rig.glass.pool_stats().bytes == 0 && !rig.images.held(),
                  "drained windows free immediately");
}

} // namespace

int main() {
    bool ok = true;
    ok = check_images_charge_the_pool_and_refuse_over_the_cap() && ok;
    ok = check_capture_copies_the_presented_frame_into_a() && ok;
    ok = check_capture_refuses_a_mismatched_or_missing_image() && ok;
    ok = check_compose_requires_both_images() && ok;
    ok = check_crossfade_draws_an_opaque_base_then_the_new_image() && ok;
    ok = check_wipe_cuts_the_new_image_by_its_inset() && ok;
    ok = check_slide_translates_and_clips_to_the_window() && ok;
    ok = check_covers_only_when_the_base_hides_the_window() && ok;
    ok = check_invisible_layers_still_reopen_the_pass() && ok;
    ok = check_circle_clip_and_size_mismatch_record_nothing() && ok;
    ok = check_circle_clip_without_a_pipeline_is_unsupported() && ok;
    ok = check_circle_clip_records_the_sdf_composite() && ok;
    ok = check_a_late_circle_pipeline_keeps_the_images() && ok;
    ok = check_shader_constants_pack_and_fold_the_opaque_base() && ok;
    ok = check_release_retires_behind_the_frames_in_flight() && ok;
    ok = check_release_complete_frees_at_once() && ok;
    if (!ok) {
        tessera::testing::err() << "view_transition_compose: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "view_transition_compose: all checks passed\n";
    return 0;
}
