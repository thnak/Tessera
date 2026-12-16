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
    explicit Rig(std::uint64_t pool_bytes = 0)
        : device(null::create_null_device(rhi::DeviceDesc{})),
          blur(device->create_pipeline(rhi::PipelineDesc{})),
          composite(device->create_pipeline(rhi::PipelineDesc{})),
          glass(*device, gpu::GlassPipelines{blur.get(), composite.get()},
                gpu::OffscreenTargetPoolConfig{4, pool_bytes, 0}, gpu::GlassLimits{}),
          images(glass.pool()),
          compositor(glass, images),
          frame_target(device->create_render_target(
              rhi::RenderTargetDesc{rhi::Extent2D{kW, kH}, kFormat})) {}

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
    auto other = rig.device->create_render_target(
        rhi::RenderTargetDesc{rhi::Extent2D{kW / 2, kH}, kFormat});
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
           expect(rig.compositor.layer_draws() == 2 && rig.compositor.composes() == 1,
                  "counters");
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
    gpu::ViewTransitionComposePlan circle;
    circle.new_layer.circle_clip = true;
    const auto unsupported = rig.compositor.compose(rig.frame_context(), circle);

    auto small = rig.device->create_render_target(
        rhi::RenderTargetDesc{rhi::Extent2D{kW / 2, kH}, kFormat});
    auto ctx = rig.frame_context();
    ctx.target = small.get();
    const auto mismatch = rig.compositor.compose(ctx, {});
    return expect(unsupported == ViewTransitionComposeStatus::UnsupportedClip,
                  "a circle clip is reported, not guessed") &&
           expect(mismatch == ViewTransitionComposeStatus::Unavailable, "size mismatch") &&
           expect(rig.list().stats().draws == 0 && rig.reopened == 0, "nothing recorded");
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
    ok = check_invisible_layers_still_reopen_the_pass() && ok;
    ok = check_circle_clip_and_size_mismatch_record_nothing() && ok;
    ok = check_release_retires_behind_the_frames_in_flight() && ok;
    ok = check_release_complete_frees_at_once() && ok;
    if (!ok) {
        tessera::testing::err() << "view_transition_compose: FAILED\n";
        return 1;
    }
    tessera::testing::out() << "view_transition_compose: all checks passed\n";
    return 0;
}
