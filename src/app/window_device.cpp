// SPDX-License-Identifier: MIT
//
// `WindowDevice` (issue #228): the shared device, per-device caches and runtime loop. See
// docs/design/multi-window.md for the ownership table and the reasoning behind each row.

#include "tessera/app/idle_policy.hpp"
#include "tessera/app/window.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/appfw/net_image_host.hpp" // complete for the network-image member's destructor
#include "tessera/diagnostics/ui_thread_watchdog.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/rendering/vulkan/path_raster_pipeline.hpp"
#include "window_async_effects.hpp"
#include "window_config.hpp"
#include "window_image.hpp"
#include "window_impl.hpp" // complete `WindowHost::Impl` for the T4 metrics clear in ~WindowDevice
#include "window_internal.hpp"
#include "window_vector.hpp"

#include <cstdio>
#include <exception>
#include <utility>

namespace tessera::app {

WindowDevice::WindowDevice(const WindowDeviceOptions& options)
    : platform_(hal::create_platform(hal::PlatformDesc{hal::LoopMode::Owned, false})),
      pacer_(runtime::FramePacerConfig{0.0, 0.0, false}),
      ui_watchdog_(std::make_unique<diagnostics::UiThreadWatchdog>(clock_)),
      // The group's activity table (app/activity_guard.hpp): built once from the options'
      // borrowed diagnostics collaborators, in declaration order with the other group state.
      activity_registry_(ActivityRegistry::kDefaultCapacity, options.logger, options.metrics),
      timer_host_(clock_, timers_, platform_.get()),
      async_(std::make_unique<detail::WindowAsyncEffects>(clock_, timers_, options.logger,
                                                          options.metrics)) {
    // Issue #1611: the one wall-clock read of the timer path, so `useNow` reads Unix ms.
    timer_host_.set_epoch_offset_ms(appfw::system_epoch_offset_ms(clock_));
    ui_watchdog_->set_diagnostics(options.logger, options.metrics, options.trace);
    // A fresh scope cannot refuse its first service or its freeze; if it ever does, the app still
    // runs, only without app-provided timers, so this reports instead of failing the window.
    if (auto provided = services_.provide<appfw::TimerHost>(timer_host_); !provided) {
        std::fputs("tessera: the window could not provide its TimerHost\n", stderr);
    }
    if (auto provided = services_.provide<appfw::AsyncEffectHost>(async_->host); !provided) {
        std::fputs("tessera: the window could not provide its AsyncEffectHost\n", stderr);
    }
    if (auto frozen = services_.freeze(); !frozen) {
        std::fputs("tessera: the window service scope could not be frozen\n", stderr);
    }
    device_ = detail::create_device(options.validation, options.surface, options.backend);
    if (device_ == nullptr) {
        return;
    }
    loop_ = std::make_unique<runtime::RuntimeLoop>(clock_);
    loop_->set_timer_queue(&timers_);
    loop_->set_completion_queue(&async_->completions);
    set_completion_wake(&async_->completions);
    recovery_ = std::make_unique<runtime::DeviceRecoveryController>(*device_);
    loop_->set_device_recovery(recovery_.get());
    install_network_images(options);
}

WindowDevice::~WindowDevice() {
    uninstall_network_images();
    // The loop borrows the recovery controller, so it is detached before the controller dies. A
    // window that outlives its group is a caller bug, but the detach keeps teardown from reading a
    // freed controller rather than turning that bug into a crash.
    if (loop_ != nullptr) {
        loop_->set_device_recovery(nullptr);
    }
    release_presentation();
}

bool WindowDevice::register_window(WindowHost& window) noexcept {
    if (window_list_size_ >= kMaxWindowsPerDevice) {
        return false;
    }
    // Idempotent: a host registers once in its constructor, and a second registration would make
    // `pump_windows_once` drive it twice per iteration.
    for (std::size_t index = 0; index < window_list_size_; ++index) {
        if (windows_[index] == &window) {
            return true;
        }
    }
    windows_[window_list_size_] = &window;
    ++window_list_size_;
    return true;
}

bool WindowDevice::unregister_window(WindowHost& window) noexcept {
    for (std::size_t index = 0; index < window_list_size_; ++index) {
        if (windows_[index] != &window) {
            continue;
        }
        // Preserve attach order, like the appfw registry: the walk order is the order a caller
        // registered in, which is what makes a two-window test's expected sequence readable.
        for (std::size_t move = index; move + 1 < window_list_size_; ++move) {
            windows_[move] = windows_[move + 1];
        }
        --window_list_size_;
        return true;
    }
    return false;
}

std::size_t WindowDevice::pump_windows_once() {
    if (loop_ == nullptr) {
        return 0;
    }
    // One tick for the whole group. `RuntimeLoop::tick()` *consumes* the render request, so a
    // second window that ticked the loop itself would see `should_render == false` and never paint
    // - which is exactly the bug the two-window pacing case caught. The tick is taken here and
    // handed to every window, so one tick can produce one frame per window.
    const runtime::RuntimeTick tick = loop_->tick();
    pump_async_completions();
    std::size_t presented = 0;
    // The size is read once: a window that closes during its own iteration unregisters itself, and
    // walking a shrinking list by index would skip the window that moved into the freed slot.
    const std::size_t count = window_list_size_;
    for (std::size_t index = 0; index < count; ++index) {
        // A window that unregistered itself during an earlier iteration of this same walk is gone
        // from the list, so re-read the slot rather than trusting the snapshot.
        if (index >= window_list_size_) {
            break;
        }
        WindowHost* const window = windows_[index];
        if (window == nullptr) {
            continue;
        }
        // `false`: the pacer gates ticks, not windows. It is advanced once below, after every
        // window has had its turn, so no window can consume the interval ahead of its siblings.
        if (window->pump_once(tick, false)) {
            ++presented;
        }
    }
    // One tick, one present interval. Advancing the pacer here rather than per window is what makes
    // two windows present in the same tick instead of the first one starving the second.
    if (presented > 0) {
        pacer_.present(hal::steady_now_seconds());
    }
    return presented;
}

double WindowDevice::next_wait_seconds() {
    // The nearer of the two deadlines the app has: the pacer's next present and the next timer.
    // `kNoDeadline` is infinity, so the minimum picks whichever is scheduled and stays infinite
    // when neither is - which the clamp below turns into the documented park.
    const double now = hal::steady_now_seconds();
    const runtime::PaceDecision pace = pacer_.ready(now);
    // With no window there is nothing to present, so the pacer is never satisfied and would answer
    // "render now" forever: a tray app's group would spin instead of parking. Only a timer (or a
    // wake, see `set_completion_wake`) can give a window-less group work.
    const double pacer_wait =
        window_list_size_ == 0 ? runtime::kNoDeadline : (pace.render_now ? 0.0 : pace.wait_seconds);
    const double timer_wait =
        loop_ != nullptr ? loop_->next_timer_wait_seconds() : runtime::kNoDeadline;
    // Behavior wake deadlines (#1890): the earliest across the group's windows joins the park too,
    // so an idle menu's hover-idle threshold wakes the group loop exactly like a timer would.
    double timer_or_behavior_wait = timer_wait;
    for (std::size_t index = 0; index < window_list_size_; ++index) {
        const WindowHost* const window = windows_[index];
        if (window == nullptr) {
            continue;
        }
        const double behavior_wait = window->behavior_wait_seconds();
        if (behavior_wait < timer_or_behavior_wait) {
            timer_or_behavior_wait = behavior_wait;
        }
    }
    double wait = pacer_wait < timer_or_behavior_wait ? pacer_wait : timer_or_behavior_wait;
    if (!(wait > 0.0)) {
        // A pacer due by itself is not frame work: `render_now` stays true forever once the
        // pacer goes uncapped (or a capped one passes its deadline without another present),
        // so a settled group would spin here instead of parking. Only a timer due (its work
        // is real) or a frame the loop actually wants keeps the zero; the settled case falls
        // through to the clamp, like the single-window driver does in `idle_wait_seconds`.
        // `should_render()` is the same settled judgement the next pump will read before it
        // ticks - and taking it costs no tick, so `pump_windows_once` still owns the one it
        // hands to the windows. (The group always runs render-on-demand: no app-driver caller
        // ever calls `set_continuous`, so `should_render()` is the complete judgement here.)
        // The ActivityGuard poll below still applies when guards are held. A timer due still
        // asks for 0 even when settled - its callback may re-arm frame work.
        const bool window_wants_frame = loop_ == nullptr || loop_->should_render();
        if (timer_or_behavior_wait <= 0.0 || window_wants_frame) {
            return 0.0;
        }
        // The zero was the pacer's alone; the settled group parks on the timer (or the clamp
        // below), not on the stale pacer-wait that produced the zero.
        wait = timer_or_behavior_wait;
    }
    // An uncapped pacer has no future deadline and a loop with no timer has none either, so a
    // settled app would otherwise park forever. While an `ActivityGuard` is held the clamp drops
    // to the activity poll instead (app/activity_guard.hpp): "do not suspend while this runs" is
    // honoured by re-checking at the poll cadence, never by lengthening the park past a nearer
    // deadline, so the join is still the minimum. Otherwise a platform with a real unbounded wait
    // (ADR-142) parks unbounded on its process wake; backends without one keep the idle clamp.
    if (activity_registry_.has_active()) {
        return wait < kActivityPollSeconds ? wait : kActivityPollSeconds;
    }
    if (platform_ != nullptr && platform_->supports_infinite_wait()) {
        return wait;
    }
    return wait < kMaxIdleWaitSeconds ? wait : kMaxIdleWaitSeconds;
}

WindowDevice::RunStats WindowDevice::run_windows(std::uint32_t max_frames) {
    RunStats stats;
    if (loop_ == nullptr || platform_ == nullptr) {
        return stats;
    }
    // The group run checks a stop before the bounded no-window return, matching the pre-ADR-142
    // order: request_stop() ends even a bounded run on an empty group.
    if (stop_requested_) {
        stop_requested_ = false;
        stats.stopped = true;
        return stats;
    }
    if (max_frames > 0 && window_list_size_ == 0) {
        return stats;
    }
    run_stats_ = RunStats{};
    run_mode_ = RunMode::Group;
    run_target_ = nullptr;
    run_max_frames_ = max_frames;
    run_wait_armed_ = false;
    run_first_tick_ = true;
    loop_->mark_render_dirty();
    platform_->set_client(this);
    platform_->run();
    platform_->set_client(nullptr);
    run_mode_ = RunMode::None;
    stats = run_stats_;
    return stats;
}

WindowDevice::RunStats WindowDevice::run_host(WindowHost& target, std::uint32_t max_frames) {
    RunStats stats;
    if (loop_ == nullptr || platform_ == nullptr) {
        return stats;
    }
    run_stats_ = RunStats{};
    run_mode_ = RunMode::Host;
    run_target_ = &target;
    run_max_frames_ = max_frames;
    run_wait_armed_ = false;
    run_first_tick_ = true;
    platform_->set_client(this);
    platform_->run();
    platform_->set_client(nullptr);
    run_mode_ = RunMode::None;
    run_target_ = nullptr;
    stats = run_stats_;
    return stats;
}

bool WindowDevice::ensure_presentation(rhi::TextureFormat format, const WindowOptions& options) {
    if (device_ == nullptr) {
        return false;
    }
    if (renderer_ != nullptr) {
        // Two windows in one group must present through one format: the pipelines are created
        // against it, and a second format would need a second pipeline set, which is exactly the
        // duplication this type exists to remove. A mismatch is reported rather than silently
        // rebuilding the pipelines under the first window.
        if (format != format_) {
            std::fprintf(
                stderr, "TESSERA_WINDOW_FORMAT_MISMATCH: a window in this group presents through a "
                        "different swapchain format; the shared pipelines cannot serve both\n");
            return false;
        }
        return true;
    }
    format_ = format;
    has_format_ = true;

    // The sample count is resolved by the first window's AA policy and then shared, because the
    // pipeline, the renderer config and every window's offscreen frame target must agree on it.
    const std::uint32_t sample_count = presentation_sample_count_;
    if (sample_count > 1) {
        present_pipeline_ = detail::create_present_pipeline(*device_, format);
        if (present_pipeline_ == nullptr) {
            presentation_sample_count_ = 1;
        }
    }
    pipeline_ = detail::create_pipeline(*device_, format, presentation_sample_count_);
    if (pipeline_ == nullptr) {
        release_presentation();
        return false;
    }
    lcd_pipeline_ = detail::create_lcd_pipeline(*device_, format, presentation_sample_count_);
    detail::GlassPipelines glass = detail::create_glass_pipelines(*device_, format);
    if (glass.blur == nullptr || glass.composite == nullptr) {
        release_presentation();
        return false;
    }
    // The window-wide view-transition SDF composite (issue #1810): optional like blend_composite.
    // A device without the second sampled target refuses it, and circle-reveal then degrades to a
    // cross-fade at the host instead of failing the window.
    try {
        view_transition_pipeline_ =
            device_->create_pipeline(rendering::vulkan::view_transition_pipeline_desc(format));
    } catch (const std::exception&) {
        view_transition_pipeline_.reset();
    }
    white_ = detail::create_white(*device_);
    if (white_ == nullptr) {
        release_presentation();
        return false;
    }
    glass_blur_pipeline_ = std::move(glass.blur);
    glass_mask_pipeline_ = std::move(glass.mask);
    glass_mask_out_pipeline_ = std::move(glass.mask_out);
    glass_mask_xor_pipeline_ = std::move(glass.mask_xor);
    glass_blend_pipeline_ = std::move(glass.blend);
    glass_composite_pipeline_ = std::move(glass.composite);

    rendering::gpu::Batched2DConfig renderer_config{4096, true, false};
    // The one number the refactor changes: one renderer serves every window in the group, and one
    // tick can call begin() once per window, so the frame ring must hold that many frames.
    renderer_config.frames_in_flight = renderer_frames_in_flight();
    renderer_config.sample_count = presentation_sample_count_;
    renderer_config.max_offscreen_targets = options.runtime.glass_max_blur_targets;
    renderer_config.glass.max_blur_radius = options.runtime.glass_max_blur_radius;
    renderer_config.glass.max_backdrop_area = options.runtime.glass_max_backdrop_area;
    renderer_config.max_offscreen_bytes = window_offscreen_max_bytes(options.runtime);
    renderer_config.cull_draws = options.runtime.cull_draws;
    // `layerCacheBudgetMb` bounds the retained layers (issue #476); 0 disables them.
    renderer_config.max_retained_bytes = window_retained_layer_bytes(options.runtime);
    if (renderer_config.max_retained_bytes == 0) {
        renderer_config.max_retained_layers = 0;
    }

    renderer_ = std::make_unique<rendering::gpu::Batched2DRenderer>(
        *device_, *pipeline_, *white_, renderer_config,
        rendering::gpu::GlassPipelines{glass_blur_pipeline_.get(), glass_composite_pipeline_.get(),
                                       glass_mask_pipeline_.get(), glass_mask_out_pipeline_.get(),
                                       glass_mask_xor_pipeline_.get(),
                                       glass_blend_pipeline_.get()});
    renderer_->set_lcd_pipeline(lcd_pipeline_.get());
    // The text stack owns the glyph atlas textures, so it is recreated with the device generation
    // instead of reusing an atlas whose images died with the old device.
    text_ =
        std::make_unique<detail::TextStack>(*device_, options.font_path, options.extra_font_paths);
    // The vector stack is built against this device and format, so it lives and dies with them: a
    // device generation change rebuilds it (and its GPU pipelines) with the rest.
    vector_ = std::make_unique<detail::VectorStack>(
        *device_, format, options.vector_assets, options.vector_bundles,
        rendering::vulkan::path_raster_pipeline_descs(), true, options.path_resources);
    // The image stack owns its decode and texture caches, built against this device and format, so
    // it lives and dies with the device generation like the vector stack.
    image_ = std::make_unique<detail::ImageStack>(*device_, format, options.image_assets);
    sink_ = std::make_unique<ui::paint::Batched2DSink>(
        *renderer_, text_->renderer.get(), text_->shaper.get(),
        vector_->available() ? vector_->config(1.0f) : ui::paint::VectorPaintConfig{},
        image_->available() ? image_->config(1.0f) : ui::paint::ImagePaintConfig{});
    return true;
}

void WindowDevice::release_presentation() {
    // Slice T4: clear every registered window's selection-metrics lend before the text stack
    // that backs it is reset below. The borrow must never outlive the lender, and this is the
    // one place that knows the stack is about to die - including for a window that already
    // unregistered itself (its host died with its bridge, so the clear is a no-op there) and
    // for a window whose own `release_presentation` ran first (idempotent).
    for (std::size_t index = 0; index < window_list_size_; ++index) {
        if (WindowHost* window_host = windows_[index]; window_host != nullptr &&
                                                       window_host->impl_ != nullptr &&
                                                       window_host->impl_->host != nullptr) {
            window_host->impl_->host->set_selection_metrics(nullptr);
        }
    }
    // Destruction order is the dependency order: the sink borrows the renderer, the text
    // renderer and the vector stack, and the renderer borrows the pipeline and the white texture.
    sink_.reset();
    image_.reset();
    vector_.reset();
    renderer_.reset();
    text_.reset();
    white_.reset();
    pipeline_.reset();
    present_pipeline_.reset();
    lcd_pipeline_.reset();
    glass_mask_pipeline_.reset();
    glass_mask_out_pipeline_.reset();
    glass_mask_xor_pipeline_.reset();
    glass_blend_pipeline_.reset();
    glass_blur_pipeline_.reset();
    glass_composite_pipeline_.reset();
    view_transition_pipeline_.reset();
    format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    has_format_ = false;
    presentation_sample_count_ = 1;
}

bool WindowDevice::replace_device(const WindowDeviceOptions& options) {
    if (loop_ != nullptr) {
        loop_->set_device_recovery(nullptr);
    }
    recovery_.reset();
    release_presentation();
    try {
        device_ = detail::create_device(options.validation, options.surface, options.backend);
    } catch (const std::exception&) {
        // Backend factory calls throw only on contract violations (a lost/invalid device); a
        // recovery attempt reports a value instead of unwinding the driver (ADR-025 boundary).
        device_.reset();
    }
    if (device_ == nullptr) {
        return false;
    }
    recovery_ = std::make_unique<runtime::DeviceRecoveryController>(*device_);
    if (loop_ != nullptr) {
        loop_->set_device_recovery(recovery_.get());
    }
    return true;
}

bool WindowDevice::tick() {
    if (loop_ == nullptr || platform_ == nullptr) {
        return false;
    }
    const diagnostics::UiThreadWatchdog::TickScope heartbeat(*ui_watchdog_);
    if (run_mode_ == RunMode::Group) {
        run_first_tick_ = false;
        if (run_wait_armed_) {
            ++run_stats_.idle_waits;
            run_wait_armed_ = false;
        }
        if (stop_requested_) {
            stop_requested_ = false;
            run_stats_.stopped = true;
            platform_->stop();
            return false;
        }
        ++run_stats_.iterations;
        run_stats_.presented += pump_windows_once();
        if (run_max_frames_ > 0 && run_stats_.presented >= run_max_frames_) {
            platform_->stop();
            return false;
        }
        if (stop_requested_) {
            stop_requested_ = false;
            run_stats_.stopped = true;
            platform_->stop();
            return false;
        }
        const double wait = next_wait_seconds();
        run_wait_armed_ = wait > 0.0;
        return false;
    }
    if (run_mode_ == RunMode::Host && run_target_ != nullptr && run_target_->impl_ != nullptr) {
        run_first_tick_ = false;
        WindowHost::Impl& target = *run_target_->impl_;
        if (target.run_state.finished) {
            platform_->stop();
            return false;
        }
        ++run_stats_.iterations;
        // A one-window group: tick only the target host, so a sibling window in a shared group is
        // driven by the group run rather than by this host's run(). The loop tick and pacer advance
        // are the same as `pump_windows_once`.
        target.prepare_run_tick();
        const runtime::RuntimeTick tick = loop_->tick();
        pump_async_completions();
        if (run_target_->pump_once(tick, false)) {
            ++run_stats_.presented;
            pacer_.present(hal::steady_now_seconds());
        }
        if (target.run_state.finished) {
            platform_->stop();
        }
        return false;
    }
    const std::size_t presented = pump_windows_once();
    return presented > 0 || (loop_ != nullptr && loop_->should_render());
}

double WindowDevice::next_deadline_seconds() {
    if (run_first_tick_) {
        return 0.0;
    }
    if (run_mode_ == RunMode::Host && run_target_ != nullptr && run_target_->impl_ != nullptr) {
        WindowHost::Impl& target = *run_target_->impl_;
        if (target.run_state.finished) {
            return 0.0;
        }
        const double wait = target.run_state.wait_seconds;
        return wait > 0.0 ? wait : 0.0;
    }
    if (run_mode_ == RunMode::Group && stop_requested_) {
        return 0.0;
    }
    return next_wait_seconds();
}

} // namespace tessera::app
