// SPDX-License-Identifier: MIT
//
// Bounded device-loss recovery for the app window driver (docs/design/window-resize.md
// section 7.2).
//
// A loss is state, not an exception: the runtime's DeviceRecoveryController reports it blocked and
// owns the backend's single bounded in-place `Device::recover()`. This file owns the caller side -
// release the lost generation, recreate the device when the in-place attempt is spent, recreate the
// whole presentation stack for the window's current metrics, request a full repaint - and charges
// the explicit attempt budget in app/recovery_policy.hpp. It never waits device-wide on the UI
// thread: the only device-wide wait is the backend's own simulated-loss teardown inside recover().

#include "tessera/app/idle_policy.hpp"
#include "tessera/app/recovery_policy.hpp"
#include "window_impl.hpp"
#include "window_view_transition.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace tessera::app {

namespace hal = tessera::hal;
namespace rhi = tessera::rendering::rhi;

bool WindowHost::Impl::create_presentation() {
    if (device == nullptr || window == nullptr) {
        return false;
    }
    const hal::WindowMetrics metrics = window->metrics();
    // The platform resolved whether the window system can present a translucent client area; the
    // frame clear follows the swapchain's actual composite mode (set below), not this flag alone.
    translucent_presentation = false;
    // The RHI probe is the only authority on the GPU frame-time signal (docs/design/performance.md
    // section 6.1). It is resolved once per presentation generation; a device without timestamp
    // queries, a zero period or a non-graphics queue leaves the CPU fallback in place.
    frame_time.reset(device->timestamp_capability().usable());
    rhi::SwapchainDesc swap_desc;
    swap_desc.extent = {metrics.physical_width, metrics.physical_height};
    swap_desc.image_count = 2;
    swap_desc.vsync = options.vsync;
    // A translucent window needs per-pixel alpha from the presentation surface (glass-v1.md section
    // 6). The platform already resolved whether the window system can present it; the swapchain is
    // the final gate. The request is a value: a surface without a premultiplied mode presents
    // opaque and the fallback below reports it once.
    const bool wants_transparency = metrics.transparent;
    swap_desc.per_pixel_alpha = wants_transparency;
    // ADR-083: the frame target's retention canary reads swapchain tiles back.
    swap_desc.present_readback = options.runtime.frame_target != tessera::FrameTargetMode::Off;
    swap_desc.native_window = window->native_handle().window;
    swap_desc.native_display = window->native_handle().display;
    auto created = device->create_swapchain(swap_desc);
    if (!created && swap_desc.per_pixel_alpha) {
        // The surface refused a per-pixel-alpha swapchain (a driver or surface without the mode,
        // even though the window system reported it can show one). Retrying opaque keeps the window
        // usable instead of failing the host, and the fallback is reported once below.
        swap_desc.per_pixel_alpha = false;
        created = device->create_swapchain(swap_desc);
    }
    if (!created) {
        return false;
    }
    swapchain = std::move(*created);
    const bool alpha_presented = swapchain->alpha_mode() == rhi::SwapchainAlphaMode::PreMultiplied;
    translucent_presentation = wants_transparency && alpha_presented;
    if (wants_transparency && !alpha_presented && !alpha_fallback_reported) {
        alpha_fallback_reported = true;
        std::fprintf(stderr, "TESSERA_GLASS_WINDOW_UNSUPPORTED: the presentation surface offers no "
                             "per-pixel alpha; the window stays opaque\n");
    }
    // Fixed for this swapchain generation: whether a smaller render target (the adaptive render
    // scale) can be resampled into the presented images (docs/design/performance.md section 6.1).
    scaled_targets.reset(swapchain->supports_scaled_present());
    // ADR-083: whether the frame target can be copied into this generation's images.
    frame_target.reset(swapchain->supports_copy_present(), swapchain->supports_present_readback(),
                       swapchain->image_count());

    // The AA policy's renderer inputs are the config the renderer is actually built with, so the
    // policy can never claim AA is on when the pipeline has it off (section 6). `reduce_effects` is
    // the paint pass's own consumer; the AA policy reads the same power preset directly.
    aa_options.display_aware_aa = options.display_aware_aa;
    aa_options.aa_enabled = true;
    aa_options.golden_mode = false;
    aa_options.msaa_samples =
        static_cast<std::uint8_t>(std::min<std::uint32_t>(options.msaa_samples, 255u));
    aa_options.reduced_quality = options.runtime.power_policy == PowerPolicy::PowerSave;
    // The policy is resolved before the shared pipelines exist because its MSAA decision selects
    // the pipeline, the renderer config and the offscreen frame target's sample count together
    // (S8). The first window in a group resolves it and the group keeps the answer, because every
    // window presents through the same pipelines and must agree on the sample count.
    const ui::scale::AaPolicy resolved_policy = window_aa_policy(metrics, aa_options);
    const std::uint32_t resolved_samples =
        presentation_sample_count(resolved_policy.msaa_samples, aa_options.golden_mode,
                                  device->supports_sample_count(swapchain->format(), 4));
    if (group->window_count() == 1 || !group->has_presentation()) {
        group->set_presentation_sample_count(resolved_samples);
    }
    presentation_sample_count_ = group->presentation_sample_count();
    // The shared caches are created by the first window to present and reused by every later one.
    // A format mismatch is refused by the group rather than silently rebuilding the pipelines under
    // the first window (docs/design/multi-window.md section 3).
    if (!group->ensure_presentation(swapchain->format(), options)) {
        return false;
    }
    // LCD text needs a per-channel pipeline on a device that can blend that way. Whether it exists
    // is an input of the policy (`Auto` resolves grayscale without it), and the policy applied to
    // the text renderer below reads `aa_options`, so the two can never disagree. The pipeline is
    // the group's, so this reads it after `ensure_presentation` created it.
    aa_options.lcd_supported = group->lcd_pipeline() != nullptr;
    // Slice T4: (re-)lend the current generation's paint metrics to this window's selection
    // bridge. `ensure_presentation` may have rebuilt the text stack (device loss), in which
    // case `release_presentation` already cleared the old lend below; on the shared-caches path
    // this rewrites the same pointer. Between frames only - the same moment the AA policy is
    // re-applied - so no hit can observe a half-built stack.
    if (host != nullptr && text() != nullptr && text()->paint_metrics != nullptr) {
        host->set_selection_metrics(text()->paint_metrics.get());
    }
    // Creation is a between-frames moment exactly like a metrics change, so the shared text
    // renderer (which starts on the golden policy) adopts this window's policy here. A device-loss
    // recovery calls this again, which is why the policy is not applied from the constructor
    // instead.
    apply_aa_policy(metrics);
    // The view-transition driver is per presentation generation: its pool and composite pipeline
    // are bound to the swapchain format and device generation, so it is rebuilt with them.
    if (view_transition != nullptr) {
        view_transition->init();
    }
    return true;
}

void WindowHost::Impl::release_presentation() {
    // Only the per-window objects are released here. The shared caches belong to the group and are
    // released by it, once, when the device generation ends (docs/design/multi-window.md section
    // 2): a window closing must not destroy the renderer its siblings are still drawing through.
    //
    // Destruction order is the dependency order: the adaptive-scale target is an independent
    // offscreen image, released before the swapchain it presents through.
    // Slice T4: clear this window's selection-metrics lend BEFORE any release that can destroy
    // the shared text stack (the group's `release_presentation`, which follows this window's in
    // every recovery path, and the group's own teardown). The remaining windows' lends are
    // cleared by `WindowDevice::release_presentation` itself before it resets the stack.
    if (host != nullptr) {
        host->set_selection_metrics(nullptr);
    }
    if (view_transition != nullptr) {
        view_transition->release();
    }
    scaled_targets.reset(false);
    frame_target.reset(false, false, 0);
    frame_time.reset(false);
    presentation_sample_count_ = 1;
    swapchain.reset();
    for (auto& commands : in_flight) {
        commands.reset();
    }
}

bool WindowHost::Impl::recreate_presentation() {
    release_presentation();
    try {
        if (create_presentation()) {
            return true;
        }
    } catch (const std::exception&) {
        // Backend factory calls throw only on contract violations (a lost/invalid device); a
        // recovery attempt reports a value instead of unwinding the driver (ADR-025 boundary).
    }
    release_presentation();
    return false;
}

bool WindowHost::Impl::replace_device() {
    // The one-shot in-place recover() of this loss is spent, so the backend device object itself is
    // rebuilt. The device belongs to the group (issue #228), so this replaces it once for every
    // window; each window then recreates its own swapchain against the same native window, which
    // outlives every device generation. The input queue and the accessibility root seam live on the
    // window and stay attached.
    release_in_flight(detail::kRecoveryDrainBudgetSeconds);
    release_presentation();
    WindowDeviceOptions device_options;
    device_options.validation = options.validation;
    device_options.surface = detail::surface_platform_for(window->window_system());
    device_options.font_path = options.font_path;
    device_options.extra_font_paths = options.extra_font_paths;
    if (!group->replace_device(device_options)) {
        return false;
    }
    device = group->device_or_null();
    recovery = group->recovery();
    return device != nullptr;
}

// Charges one non-presented attempt to the right budget. A busy slot is backpressure, not a fault
// (ADR-021 forbids waiting on the GPU), so it is retried against its own far larger budget: the
// fault guard's eight retries at 2 ms are only ~16 ms, less than one 60 Hz frame, and would stop a
// run that only needed the in-flight command list to complete. Every other non-presented outcome is
// a real fault and keeps the bounded fault budget, so a lost device or a swapchain that never
// yields an image still terminates the run instead of spinning.
WindowHost::Impl::FrameRetry WindowHost::Impl::charge_frame_attempt(FrameResult outcome,
                                                                    FrameFailureGuard& failures,
                                                                    BusyRetryBudget& busy) {
    if (outcome == FrameResult::Busy) {
        // The attempt consumed the damage plan without painting: carry its regions into the retry
        // or it would present nothing. Latching the whole target instead defeated partial frames
        // on a GPU whose slots stay busy longer than a frame (ADR-083 follow-up 10).
        host->carry_unpainted(host->last_render().redraw_plan);
        if (busy.retried()) {
            stats.stalled = true;
            return FrameRetry::Stop;
        }
        return FrameRetry::Continue;
    }
    busy.succeeded();
    if (failures.failed()) {
        stats.stalled = true;
        if (outcome == FrameResult::DeviceLost) {
            stats.device_state = WindowDeviceState::Lost;
        }
        return FrameRetry::Stop;
    }
    if (outcome == FrameResult::Skipped) {
        // A failed acquire drew nothing but consumed the plan, exactly like a busy slot.
        host->carry_unpainted(host->last_render().redraw_plan);
    }
    return FrameRetry::Continue;
}

bool WindowHost::Impl::service_device_loss(const runtime::RuntimeTick& tick, RecoveryPolicy& policy,
                                           FrameFailureGuard& failures) {
    run_state.service_retry_wait = 0.0;
    stats.device_state = WindowDeviceState::Lost;
    if (tick.device_failed) {
        // The backend's in-place attempt for this loss failed. A rebuilt device is the only
        // remaining move, and it is charged like any other attempt.
        const RecoveryAction action = policy.on_failed();
        stats.recovery_attempts = policy.attempts();
        if (action != RecoveryAction::Rebuild) {
            stats.stalled = true;
            return false;
        }
        if (!replace_device() || !recreate_presentation()) {
            // No device, or no presentation surface, for the fresh generation: nothing is left to
            // try in this run.
            stats.stalled = true;
            return false;
        }
        ++stats.recovered;
        stats.device_state = WindowDeviceState::Ready;
        failures.succeeded();
        // The damage/redraw state describes the lost generation, so the next frame is a full
        // repaint of the current window metrics.
        loop->mark_render_dirty();
        return true;
    }

    switch (policy.on_blocked()) {
    case RecoveryAction::Release:
        // Destroy the lost-generation RHI objects once: the controller's next probe can only
        // succeed after they are gone (`ResourcesOutstanding` otherwise).
        //
        // The shared caches hold RHI resources too (the renderer's vertex ring and offscreen pool,
        // the glyph atlas textures, the pipelines, the white texture), so the group releases them
        // here as well. Without this the in-place `recover()` fails with `ResourcesOutstanding` and
        // the run gives up on its first attempt. `release_presentation` is idempotent, so a second
        // window reaching this branch costs nothing.
        release_in_flight(detail::kRecoveryDrainBudgetSeconds);
        if (host != nullptr) {
            host->notify_device_lost(); // textures the paint hooks own (video imports)
        }
        release_presentation();
        if (group != nullptr) {
            group->release_presentation();
        }
        break;
    case RecoveryAction::GiveUp:
        stats.stalled = true;
        return false;
    default:
        break;
    }
    stats.recovery_attempts = policy.attempts();
    ++stats.idle_waits;
    // A controller that never reports a recovery must still terminate the run, and the wait between
    // attempts is bounded (a lost device has no pacer deadline to park on).
    if (failures.failed()) {
        stats.stalled = true;
        return false;
    }
    run_state.service_retry_wait = kFrameRetryWaitSeconds;
    return true;
}

bool WindowHost::Impl::service_recovery(RecoveryPolicy& policy, FrameFailureGuard& failures) {
    policy.on_recovered();
    stats.recovery_attempts = policy.attempts();
    // The window outlives the device, so its input queue and accessibility root seam stayed
    // attached; re-asserting the queue costs nothing and keeps the pump the single owner.
    window->set_input_queue(&pump.queue());
    // OS-compositor layers lose their presentation targets with the device. Drop the handles now
    // and let each layer recreate them in its next present, after the rebuilt UI target (ADR-146
    // section 4, landing 5); no layer waits on the device here.
    layers.registry.device_lost();
    if (!recreate_presentation()) {
        // The device is healthy but the presentation stack did not come back (a swapchain the
        // surface refuses, a lost font, an out-of-memory creation). One budgeted rebuild on a fresh
        // device is the remaining move.
        if (policy.on_failed() != RecoveryAction::Rebuild || !replace_device() ||
            !recreate_presentation()) {
            stats.stalled = true;
            stats.device_state = WindowDeviceState::Lost;
            return false;
        }
        stats.recovery_attempts = policy.attempts();
    }
    ++stats.recovered;
    stats.device_state = WindowDeviceState::Ready;
    failures.succeeded();
    // Damage state referred to the lost swapchain generation: repaint the whole frame.
    loop->mark_render_dirty();
    return true;
}

} // namespace tessera::app
