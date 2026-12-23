// SPDX-License-Identifier: MIT
//
// `WindowDevice` (issue #228): the shared device, per-device caches and runtime loop. See
// docs/design/multi-window.md for the ownership table and the reasoning behind each row.

#include "pipeline_cache_service.hpp"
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
      ui_watchdog_(std::make_unique<diagnostics::UiThreadWatchdog>(
          clock_, diagnostics::UiThreadWatchdog::Config{options.ui_stall_threshold_seconds, true})),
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
    glyph_page_ = options.glyph_page;
    recovery_ = std::make_unique<runtime::DeviceRecoveryController>(*device_);
    loop_->set_device_recovery(recovery_.get());
    install_network_images(options);
    // A group that names its faces starts loading them now, ahead of the first window.
    if (!options.font_path.empty()) {
        group_fonts().start({options.font_path,
                             options.extra_font_paths,
                             {},
                             options.blocking_font_load,
                             options.font_executor});
    }
    // ADR-145: queue the persisted-blob read now; the first frame runs cold and the completion
    // applies the blob when the loop drains it.
    pipeline_cache_ = detail::create_pipeline_cache_for_app(
        options.app_name, options.image_cache_directory, *device_, async_->completions);
}

diagnostics::UiThreadWatchdog* WindowDevice::ui_thread_watchdog() noexcept {
    return ui_watchdog_.get();
}

WindowDevice::~WindowDevice() {
    // ADR-145: serialize and post the blob, then drain the bounded executor so the write lands
    // before the device and its store die. No device-wide wait is involved.
    detail::release_pipeline_cache_service(pipeline_cache_, device_, async_->completions);
    async_->retired.finish(async_->completions);
    uninstall_network_images();
    // The loop borrows the recovery controller, so it is detached before the controller dies. A
    // window that outlives its group is a caller bug, but the detach keeps teardown from reading a
    // freed controller rather than turning that bug into a crash.
    if (loop_ != nullptr) {
        loop_->set_device_recovery(nullptr);
    }
    release_presentation();
    fonts_.reset();               // abandons a load still in a read after the executor's deadline
    async_->report_abandonment(); // every pool this group owned is gone by now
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
    const diagnostics::UiThreadWatchdog::TickScope heartbeat(*ui_watchdog_);
    // One tick for the whole group: `RuntimeLoop::tick()` consumes the render request, so the
    // group takes it once and hands it to every window (otherwise a second window could never
    // paint - the two-window pacing case).
    const runtime::RuntimeTick tick = loop_->tick();
    pump_async_completions();
    std::size_t presented = 0;
    // The size is read once: a window that closes during its own iteration unregisters itself, and
    // walking a shrinking list by index would skip the window that moved into the freed slot.
    const std::size_t count = window_list_size_;
    for (std::size_t index = 0; index < count; ++index) {
        // A window that unregistered itself earlier in this walk is gone; re-read the slot.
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
    // One tick, one present interval: advancing the pacer per window would starve siblings.
    if (presented > 0) {
        pacer_.present(hal::steady_now_seconds());
    }
    service_pipeline_cache(presented);
    if (run_mode_ == RunMode::None) {
        throw_if_fonts_failed(); // a run reports it after the platform loop has returned
    }
    return presented;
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
    throw_if_fonts_failed();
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
    throw_if_fonts_failed();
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
    // The first window to get here names the faces unless the group did; a path load runs on a
    // worker and the text stack and sink follow it (`poll_fonts`). Throws once a load failed.
    group_fonts().start({options.font_path, options.extra_font_paths, options.font_data,
                         options.blocking_font_load, nullptr});
    if (glyph_page_.empty()) {
        glyph_page_ = options.glyph_page;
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
    // ADR-145 decision 4: the first frame creates the mandatory blur/composite and the optional
    // glass set synchronously; the view-transition composite (impossible on a first frame) is
    // queued for pre-warm after it.
    detail::GlassPipelines glass = detail::create_core_glass_pipelines(*device_, format);
    if (glass.blur == nullptr || glass.composite == nullptr) {
        release_presentation();
        return false;
    }
    white_ = detail::create_white(*device_);
    if (white_ == nullptr) {
        release_presentation();
        return false;
    }
    glass_blur_pipeline_ = std::move(glass.blur);
    glass_composite_pipeline_ = std::move(glass.composite);
    if (pipeline_cache_ != nullptr) {
        // A non-persistent service builds the optional set synchronously here; a persistent one
        // queues it for the background lane after the first frame.
        pipeline_cache_->configure_presentation(*device_, format);
    }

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
        rendering::gpu::GlassPipelines{
            glass_blur_pipeline_.get(), glass_composite_pipeline_.get(),
            pipeline_cache_ != nullptr ? pipeline_cache_->glass_mask() : nullptr,
            pipeline_cache_ != nullptr ? pipeline_cache_->glass_mask_out() : nullptr,
            pipeline_cache_ != nullptr ? pipeline_cache_->glass_mask_xor() : nullptr,
            pipeline_cache_ != nullptr ? pipeline_cache_->glass_blend() : nullptr});
    renderer_->set_lcd_pipeline(lcd_pipeline_.get());
    // The vector stack is built against this device and format, so it lives and dies with them: a
    // device generation change rebuilds it (and its GPU pipelines) with the rest.
    vector_ = std::make_unique<detail::VectorStack>(
        *device_, format, options.vector_assets, options.vector_bundles,
        rendering::vulkan::path_raster_pipeline_descs(), true, options.path_resources);
    // The image stack owns its caches and a bounded off-thread decoder (#1859).
    image_ = detail::make_image_stack(
        *device_, format, options.image_assets, &async_->completions, loop_.get(), [this] {
            for (std::size_t index = 0; index < window_list_size_; ++index) {
                if (WindowHost* const window = windows_[index]; window != nullptr &&
                                                                window->impl_ != nullptr &&
                                                                window->impl_->host != nullptr) {
                    window->impl_->host->request_full_repaint();
                }
            }
        });
    // Its decode/prefetch pool is the group's continuous I/O lane; the loop publishes its health
    // once per tick rather than a second timer (issue #1859, ADR-147 decision 5).
    if (loop_ != nullptr) {
        loop_->set_io_health(async_->io_health.get(), image_->executor());
    }
    if (fonts_->ready()) {
        finish_text_presentation();
    }
    return true;
}

void WindowDevice::release_presentation() {
    // The optional pipelines are format-specific and owned by the cache service; release them with
    // the rest of the presentation so a later format cannot reuse them.
    if (pipeline_cache_ != nullptr) {
        pipeline_cache_->reset_presentation();
    }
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
    // The loop borrows the decode pool through its I/O-health pair: detach it before the pool
    // (inside `image_`) is destroyed.
    if (loop_ != nullptr) {
        loop_->set_io_health(async_->io_health.get(), nullptr);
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
    nv12_pipeline_.reset();
    glass_blur_pipeline_.reset();
    glass_composite_pipeline_.reset();
    format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    has_format_ = false;
    presentation_sample_count_ = 1;
}

bool WindowDevice::replace_device(const WindowDeviceOptions& options) {
    if (loop_ != nullptr) {
        loop_->set_device_recovery(nullptr);
    }
    recovery_.reset();
    // The cache store and every pre-warm build belong to the old device generation. Its worker
    // writes the blob; the old pair is parked until that is done, so the UI thread never joins it.
    if (pipeline_cache_ != nullptr) {
        pipeline_cache_->shutdown(device_.get());
    }
    release_presentation();
    async_->retired.retire(std::move(device_), std::move(pipeline_cache_));
    try {
        device_ = detail::create_device(options.validation, options.surface, options.backend);
    } catch (const std::exception&) {
        // Backend factory calls throw only on contract violations (a lost/invalid device); a
        // recovery attempt reports a value instead of unwinding the driver (ADR-025 boundary).
        device_.reset();
    }
    async_->retired.poll(async_->completions);
    if (device_ == nullptr) {
        return false;
    }
    recovery_ = std::make_unique<runtime::DeviceRecoveryController>(*device_);
    if (loop_ != nullptr) {
        loop_->set_device_recovery(recovery_.get());
    }
    // Two stores never share one directory: no persistence while the old worker still writes.
    const bool persist = !async_->retired.pending();
    pipeline_cache_ = detail::create_pipeline_cache_for_app(
        persist ? options.app_name : "", persist ? options.image_cache_directory : "", *device_,
        async_->completions);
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
            service_pipeline_cache(1);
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
