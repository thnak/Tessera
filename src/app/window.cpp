// SPDX-License-Identifier: MIT

#include "tessera/app/frame_guard.hpp"
#include "tessera/app/idle_policy.hpp"
#include "tessera/app/recovery_policy.hpp"
#include "tessera/app/system_motion.hpp"
#include "tessera/appfw/shell_path.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/refresh_rate.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/rendering/rhi/swapchain.hpp"
#include "tessera/runtime/frame_time_source.hpp"
#include "tessera/ui/input.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scale/render_target_extent.hpp"
#include "window_backdrop_request.hpp"
#include "window_impl.hpp"
#include "window_view_transition.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>

namespace tessera::app {
namespace {

namespace hal = tessera::hal;
namespace rhi = tessera::rendering::rhi;

// The refresh rate of the display the window landed on, from the platform's topology: the
// display named by `WindowMetrics::display` when the platform measured its refresh, else unknown.
double platform_display_refresh_hz(const hal::Platform& platform, hal::DisplayId display_id) {
    std::array<hal::DisplayInfo, hal::kMaxDisplays> displays{};
    const std::size_t count = platform.displays(displays);
    const hal::DisplayInfo* active =
        hal::find_display(std::span<const hal::DisplayInfo>(displays.data(), count), display_id);
    if (active == nullptr || active->refresh_hz_assumed) {
        return hal::kUnknownRefreshHz;
    }
    return hal::sanitize_display_refresh_hz(static_cast<double>(active->refresh_hz));
}

} // namespace

// The shared body behind both sheet forms (issue #1251). The compiled form freezes its `@media`
// answers; the prepared form is resolved against the window this constructor creates and kept by
// the AppHost for every later breakpoint crossing.
WindowHost::Impl::Impl(
    ui::Node& root,
    std::variant<ui::style::CompiledStyleSheet, ui::style::PreparedStyleSheet> sheet_variant,
    WindowOptions window_options, ui::UpdateScheduler* update_scheduler, WindowDevice& group_ref,
    WindowHost& owner_ref)
    : root(root),
      sheet(std::move(sheet_variant)),
      options(std::move(window_options)),
      scheduler(update_scheduler),
      group(&group_ref),
      owner(&owner_ref),
      timer_host(group_ref.timer_host()),
      services(4, &group_ref.services()) {
    // This window's service scope resolves its own surface TimerHost over the group's built-ins
    // (ADR-104 follow-up 4, issue #1526). A refusal leaves the window running without a surface
    // timer host rather than failing startup, like the group's own scope below.
    if (auto provided = services.provide<appfw::TimerHost>(timer_host); !provided) {
        std::fputs("tessera: the window could not provide its TimerHost\n", stderr);
    }
    // The transition driver exists before the presentation stack (create_presentation builds its
    // per-generation pool and pipelines) and is also the window's `ViewTransitionHost`: the service
    // a compiled handler's `startViewTransition` calls (ADR-151).
    view_transition = std::make_unique<ViewTransition>(*this);
    if (auto provided = services.provide<appfw::ViewTransitionHost>(*view_transition); !provided) {
        std::fputs("tessera: the window could not provide its ViewTransitionHost\n", stderr);
    }
    if (auto frozen = services.freeze(); !frozen) {
        std::fputs("tessera: the window service scope could not be frozen\n", stderr);
    }
    // The shared device, loop and pacer are views into the group (issue #228). A group with no
    // device leaves every view null, which is the "no usable device" path the rest of the driver
    // already handles.
    init_offscreen_diagnostics();
    // Graph counters publish through the same borrowed registry (ADR-146 landing 6, #1854). A null
    // registry keeps the internal counters without publishing.
    frame_graph.init_diagnostics(options.metrics);
    device = group->device_or_null();
    loop = group->available() ? &group->loop() : nullptr;
    pacer = group->available() ? &group->pacer() : nullptr;
    recovery = group->recovery();
    if (loop == nullptr || device == nullptr) {
        return;
    }
    group->attach_window();
    // The pacer is app-scoped: the first window seeds it from its own options, and a later window
    // adopts the group's existing rate rather than resetting it. That is what keeps two windows
    // from drifting into two pacing regimes (docs/design/multi-window.md section 5).
    if (group->window_count() == 1) {
        pacer->update(runtime::FramePacerConfig{options.max_fps, options.refresh_hz, false},
                      hal::steady_now_seconds());
    }
    // No field owns focus until the app says so. An inactive blink is not ticked, so a window that
    // never gains an editable field never requests a caret frame (ADR-019: static UI idles).
    (void)caret.set_active(false, caret_now_seconds());
    // The app's text runtime, when it has one: the blink result is pushed into its decoration so
    // the caret actually blinks. Borrowed, so it is only recorded here.
    caret_target = options.caret_target;
    applied_present_cap_hz = options.max_fps;
    // The runtime config's lifecycle keys are mapped here, once: the pause policy owns occlusion
    // and minimization, and the pipeline config owns paint interpolation.
    pause_policy = window_pause_policy(options.runtime);
    const hal::WindowBackdrop backdrop_request = window_backdrop_request(root, options.backdrop);
    hal::WindowDesc desc;
    desc.title = options.title;
    desc.width = options.width;
    desc.height = options.height;
    desc.visible = options.visible;
    desc.backdrop = backdrop_request;
    desc.transparent = options.transparent;
    desc.win10_acrylic = options.win10_acrylic;
    // A platform that cannot create a window on its own (Android) needs the surface the caller
    // already owns. Null everywhere else, which is what every existing caller keeps.
    desc.surface = options.surface;
    desc.dpi_scale = options.dpi_scale;
    configure_chrome_desc(desc);
    hal::Platform* const platform = group->platform();
    window = platform != nullptr ? platform->create_window(desc) : nullptr;
    if (window == nullptr) {
        return;
    }
    // Resolve the display refresh now that the platform window exists: the platform query fills in
    // WindowOptions::refresh_hz when the caller left it at 0 (unknown), and an explicit non-zero
    // value still wins. No query runs on the explicit path.
    //
    // The pacer is deliberately not reconfigured here. Its uncapped interval would become one
    // display refresh, which would gate the deterministic single-iteration seam (pump_once) on the
    // wall clock: an automation caller that changes the scene and pumps once must still present,
    // and a settled default window keeps the documented present-when-ready behaviour. When the
    // adaptive present cap actually applies a divisor, apply_present_cap() hands the pacer both
    // that cap and this refresh through its normal rate-change path, so the divisor grid engages
    // exactly when there is a cap to place on it. An explicit refresh keeps its existing pacing.
    const double reported_refresh_hz =
        options.refresh_hz == 0.0 && platform != nullptr
            ? platform_display_refresh_hz(*platform, window->metrics().display)
            : hal::kUnknownRefreshHz;
    options.refresh_hz = hal::resolve_display_refresh_hz(options.refresh_hz, reported_refresh_hz);
    // The device is the group's (issue #228): a window never creates one, so two windows cannot end
    // up with two devices. The window tells the device which window system it presents through
    // (issue #155) only when the group was created without one.
    if (device == nullptr) {
        window.reset();
        return;
    }
    if (!create_presentation()) {
        release_presentation();
        window.reset();
        return;
    }

    const hal::WindowMetrics metrics = window->metrics();
    // The lifecycle seam's baselines come from the window the platform just created: a window
    // created visible and focused is not a transition, so its first snapshot forwards nothing.
    seed_lifecycle_baseline(metrics);
    // The platform resolved the requested OS backdrop at creation (glass-v1.md section 6). The
    // unsupported path is one warning and the opaque fallback; it never delays, retries or fails
    // startup for a cosmetic material. The stylesheet's `@media (window-backdrop: none)` rule is
    // what supplies an opaque background.
    if (metrics.backdrop_fallback) {
        const std::string_view requested = hal::window_backdrop_name(backdrop_request);
        std::fprintf(stderr,
                     "TESSERA_GLASS_WINDOW_UNSUPPORTED: window backdrop `%.*s` is unavailable on "
                     "this platform; the window stays opaque\n",
                     static_cast<int>(requested.size()), requested.data());
    }
    HostConfig config;
    config.width = static_cast<float>(metrics.logical_width);
    config.height = static_cast<float>(metrics.logical_height);
    config.dpi_scale = metrics.dpi_scale;
    config.text_measurer = options.text_measurer;
    if (text() != nullptr) {
        config.text_measurer = detail::layout_measurer(options.text_measurer, *text());
    } else {
        // The faces are still loading: hold the first frame (window_fonts.cpp).
        font_hold.active = true;
        if (config.text_measurer == nullptr) {
            font_hold.measurer = std::make_shared<detail::DeferredTextMeasurer>();
            config.text_measurer = font_hold.measurer;
        }
    }
    // The OS appearance (issue #187) is read once from the process platform, the one normalized
    // source for both preferences on every backend: Windows answers from
    // SPI_GETCLIENTAREAANIMATION + AppsUseLightTheme, Linux from the settings portal (or the GTK
    // fallback) through its one process watcher. A platform with neither returns the documented
    // fallback with both assumptions set, so this never blocks and never guesses.
    const hal::AppearancePreference appearance =
        platform != nullptr ? platform->appearance() : hal::assumed_appearance();
    config.appearance = appearance;
    config.reduced_motion = appearance.reduced_motion || system_prefers_reduced_motion();
    config.pipeline = window_pipeline_config(options.runtime);
    config.adaptive_quality = window_adaptive_quality_policy(options.runtime, options.refresh_hz);
    // ADR-041's round budget (`layoutObservationMaxRounds`): the config loader already clamped it
    // into 1..16, and the settle component clamps again so a hand-built HostConfig is safe too.
    config.layout_observation_max_rounds =
        static_cast<std::uint32_t>(options.runtime.layout_observation_max_rounds);
    config.presence_exit_timeout_ms = options.runtime.presence_exit_timeout_ms;
    config.presence_max_exiting = options.runtime.presence_max_exiting;
    config.view_transition_max_shared_elements =
        options.runtime.view_transition_max_shared_elements;
    config.view_transition_max_mb = options.runtime.view_transition_max_mb;
    config.view_transition_clock = options.view_transition_clock;
    config.layout_animation_max_nodes = options.runtime.layout_animation_max_nodes;
    config.skip_animations = options.runtime.power_policy == PowerPolicy::PowerSave;
    config.scroll_platform = ui::current_scroll_platform();
    config.scroll_physics = options.scroll_physics;
    const ui::ScrollPhysicsProfile scroll_physics = ui::resolve_scroll_physics(
        config.scroll_platform, config.scroll_physics ? &*config.scroll_physics : nullptr);
    pump.set_scroll_physics(scroll_physics);
    config.logger = options.logger;
    config.trace = options.trace;
    // The startup preference is recorded once so a later broadcast only moves the host when the
    // value actually changed (Win32 broadcasts settings for unrelated changes too).
    motion = MotionPreference(config.reduced_motion);
    // The prepared form resolves against THIS window's metrics (issue #1251): the platform window
    // exists by now, so `metrics` is the rectangle the first frame presents at, and `AppHost`'s
    // prepared constructor keeps the sheet for every resize that crosses a breakpoint afterwards.
    // `config.appearance` is already set above, so the first resolution sees the OS scheme too.
    if (const auto* prepared = std::get_if<ui::style::PreparedStyleSheet>(&sheet)) {
        host = std::make_unique<AppHost>(root, *prepared, *loop, config);
    } else {
        host = std::make_unique<AppHost>(
            root, std::move(std::get<ui::style::CompiledStyleSheet>(sheet)), *loop, config);
    }
    // The transition renderer attaches to the host, which did not exist when the presentation stack
    // (and its first `init`) was built.
    view_transition->init();
    // The first insets apply at once, so a SafeArea never animates in from zero on startup.
    host->set_window_metrics(metrics);
    // ADR-142 landing 5: the process clipboard is borrowed from the platform and set before the
    // router attaches, so both the context menu and static-selection copy see the same service.
    host->set_clipboard(&platform->clipboard());
    host->attach_input_router(pump.router());
    // Slice T4: lend the text stack's real-face paint metrics to the static-selection bridge,
    // so selection hit-testing measures the face paint draws with, not the stub. The borrow is
    // cleared before every text-stack release (`release_presentation` below via the group
    // teardown) and re-lent after every presentation recreation; see `AppHost::Impl`'s
    // `selection_metrics` comment for the lifetime rule.
    if (text() != nullptr && text()->paint_metrics != nullptr) {
        host->set_selection_metrics(text()->paint_metrics.get());
    }
    // The gesture pipeline is on for window apps (issue #1328): the long-press recognizer feeds
    // scene `onLongPress` handlers, and the drag recognizer feeds gesture-pan scrolling. Time-
    // driven recognizers are advanced by pump_input() on every iteration.
    pump.enable_gestures();
    // Issue #1327: a surviving ContextMenu request (secondary press, Shift+F10 / Menu key, or a
    // touch long-press) opens the host's default text menu, backed by the platform clipboard set
    // above; the controller and context menu borrow it for as long as the platform lives.
    pump.set_context_menu_hook(
        [](void* user, ui::Node&, const ui::InputDispatchResult& result) {
            (void)static_cast<Impl*>(user)->host->handle_context_menu_request(result);
        },
        this);
    // The view-transition `"pointer"` origin rule (view-transitions-v1.md section 3.1): remember
    // the most recent pointer-down/up position without allocating or blocking.
    pump.set_pointer_observer(
        [](void* user, const ui::InputEvent& event) {
            auto* self = static_cast<Impl*>(user);
            if (self->view_transition != nullptr) {
                self->view_transition->has_pointer = true;
                self->view_transition->pointer_x = event.x;
                self->view_transition->pointer_y = event.y;
            }
        },
        this);
    // Overlays see input first: Escape and back dismiss, a press outside closes popovers.
    pump.set_input_filter(
        [](void* user, ui::Node&, const ui::InputEvent& event) {
            auto* self = static_cast<Impl*>(user);
            // An input method's delete-surrounding goes to the focused field (issue #1130); the
            // scene has no text layer, so it is applied here and never reaches the router.
            if (event.type == ui::InputEventType::DeleteSurrounding) {
                return detail::apply_delete_surrounding(
                    self->pump.router().focus_manager().focused(), event);
            }
            return self->host->handle_overlay_input(event);
        },
        this);
    if (scheduler != nullptr) {
        host->set_update_scheduler(scheduler);
    }
    // Dropped paths obey the shell module's one rule (platform-shell-v1.md section 8).
    pump.set_file_filter([](std::string_view path) {
        return appfw::shell_path_check(path) == appfw::PathRejection::None;
    });
    window->set_input_queue(&pump.queue());
    // A platform can create the window already occluded or minimized; start paused in that case so
    // the first iteration does not acquire and present a frame the user cannot see. The policy can
    // disable that pause (`pauseWhenOccluded=false`), in which case the window keeps rendering.
    //
    // A window created with `visible = false` is deliberately *not* paused: that is the
    // offscreen/CI pattern, where the app paints into a window the user never sees, and it must
    // keep presenting. The tray app's zero-present state comes from `set_visible(false)` instead
    // (issue #181).
    metrics_paused_ = pause_policy.pauses(metrics.occluded, metrics.minimized);
    paused_ = metrics_paused_;
    timer_host.set_paused(paused_);
    last_tick_seconds_ = hal::steady_now_seconds();
    mount_chrome(metrics);
    // Accessibility last: it needs the AppHost's computed-style provider for its snapshot source.
    // A failed start reports one diagnostic and leaves the window fully functional.
    start_accessibility();
    available = true;
    // The window joins the group's list (issue #180), so one loop can drive every window in the
    // group. Registration is last: a window that failed to build never joins the list, and a walk
    // therefore never has to skip a half-constructed host.
    (void)group->register_window(*owner);
}

WindowHost::Impl::~Impl() {
    // The accessibility controller goes first: it uninstalls the UIA root and joins the bridge or
    // AT-SPI session while the platform window (and its native handle) is still alive.
    accessibility.reset();
    if (window != nullptr) {
        window->set_input_queue(nullptr);
    }
    // No device-wide wait_idle(): drain only the lists this loop submitted, with a hard budget, and
    // let the device's own destruction be the deferred full drain.
    release_in_flight(detail::kDrainBudgetSeconds);
    // The device, loop and recovery controller belong to the group (issue #228), so this host only
    // detaches from it. A window closing must not tear down the device its siblings present
    // through.
    if (group != nullptr) {
        (void)group->unregister_window(*owner);
        group->detach_window();
    }
}

// The funnel behind all four public constructors: the single-window form builds a private group
// from the device-describing fields of `options`, the group form registers the window once the
// Impl exists. One body so a new sheet form cannot drift from the validation and registration.
void WindowHost::construct_impl(
    ui::Node& root,
    std::variant<ui::style::CompiledStyleSheet, ui::style::PreparedStyleSheet> sheet,
    WindowOptions options, WindowDevice* shared_group, ui::UpdateScheduler* scheduler) {
    if (!std::isfinite(options.max_fps) || options.max_fps < 0.0) {
        throw std::invalid_argument("tessera app window: max_fps must be finite and non-negative");
    }
    if (!std::isfinite(options.refresh_hz) || options.refresh_hz < 0.0) {
        throw std::invalid_argument("tessera app window: refresh_hz must be finite and >= 0");
    }
    // The single-window path (issue #228): a private one-window group, built from the fields of
    // `options` that describe the device. This is exactly the pre-refactor behaviour, which is what
    // keeps every existing caller and test byte-identical. `Auto` keeps the environment-based
    // surface-family resolution the old per-window `create_device` call used.
    WindowDeviceOptions device_options;
    device_options.validation = options.validation;
    device_options.surface = rhi::SurfacePlatform::Auto;
    // The private group's activity registry (app/activity_guard.hpp) publishes through the same
    // borrowed diagnostics collaborators the offscreen reporter uses, so a single-window app
    // that supplied a logger/metrics pair sees the `app.activity.*` series there too.
    device_options.logger = options.logger;
    device_options.metrics = options.metrics;
    device_options.trace = options.trace;
    device_options.ui_stall_threshold_seconds = options.ui_stall_threshold_seconds;
    device_options.health_report = options.health_report;
    device_options.app_name = options.title;
    std::unique_ptr<WindowDevice> owned_group;
    WindowDevice* group = shared_group;
    if (group == nullptr) {
        owned_group = std::make_unique<WindowDevice>(device_options);
        group = owned_group.get();
    }
    impl_ = std::make_unique<Impl>(root, std::move(sheet), std::move(options), scheduler, *group,
                                   *this);
    impl_->owned_group = std::move(owned_group);
    // Registration ran inside Impl, before impl_ existed, so the group could not reach this native
    // window to join it to its completion wake; the idempotent re-registration does that now. For
    // the private group this is a no-op (it is already registered), and it costs one list walk.
    if (impl_->available) {
        (void)group->register_window(*this);
    }
}

WindowHost::WindowHost(ui::Node& root, ui::style::CompiledStyleSheet sheet, WindowOptions options,
                       ui::UpdateScheduler* scheduler)
    : impl_(nullptr) {
    construct_impl(root, std::move(sheet), std::move(options), nullptr, scheduler);
}

WindowHost::WindowHost(ui::Node& root, ui::style::CompiledStyleSheet sheet, WindowOptions options,
                       WindowDevice& group, ui::UpdateScheduler* scheduler)
    : impl_(nullptr) {
    construct_impl(root, std::move(sheet), std::move(options), &group, scheduler);
}

WindowHost::WindowHost(ui::Node& root, const ui::style::PreparedStyleSheet& sheet,
                       WindowOptions options, ui::UpdateScheduler* scheduler)
    : impl_(nullptr) {
    construct_impl(root, sheet, std::move(options), nullptr, scheduler);
}

WindowHost::WindowHost(ui::Node& root, const ui::style::PreparedStyleSheet& sheet,
                       WindowOptions options, WindowDevice& group, ui::UpdateScheduler* scheduler)
    : impl_(nullptr) {
    construct_impl(root, sheet, std::move(options), &group, scheduler);
}

void WindowHost::Impl::apply_metrics(const hal::WindowMetrics& metrics) {
    if (!available) {
        return;
    }
    apply_metrics_lifecycle(metrics);
    notices.note_metrics(metrics);
    // A hidden window can report a zero client area (a minimized Win32 window does), so a target
    // resize or a 0x0 relayout is skipped whenever the metrics say invisible - even when the pause
    // policy keeps rendering (pauseWhenOccluded=false). The scene tree stays intact
    // (docs/design/window-resize.md section 2 rule 6); the restore's metrics apply the real size.
    // A zero-area window (sized to nothing, not minimized) is skipped for the same reason: AppHost
    // rejects a sub-pixel root and a swapchain needs at least one pixel. Throwing here ended the
    // process from inside the window procedure (issue: notes crash on a tiny window).
    if (!metrics.occluded && !metrics.minimized && !zero_area_) {
        resize_swapchain(metrics);
        host->resize(static_cast<float>(metrics.logical_width),
                     static_cast<float>(metrics.logical_height), metrics.dpi_scale);
    }
    host->set_window_metrics(metrics);
    publish_chrome_regions(metrics);
    apply_aa_policy(metrics);
    loop->mark_render_dirty();
}

// Full-screen (docs/specs/window-chrome-v1.md section 13, issue #232). The platform owns the
// mechanism, the pre-full-screen bounds and the window manager's answer; the driver's part is the
// one diagnostic a platform without the feature owes its caller. Nothing is cached here: a request
// that a window manager refuses simply leaves fullscreen() false, and the next frame's metrics tell
// the caller so.
void WindowHost::Impl::set_fullscreen(bool fullscreen) {
    if (!available || window == nullptr) {
        return;
    }
    if (!window->supports_fullscreen()) {
        if (!fullscreen_unsupported_reported) {
            fullscreen_unsupported_reported = true;
            std::fprintf(
                stderr,
                "TESSERA_WINDOW_UNSUPPORTED: full-screen is unavailable on this platform "
                "(no window manager with EWMH state support); the window keeps its windowed "
                "mode\n");
        }
        return;
    }
    window->set_fullscreen(fullscreen);
    // The mode change resizes the client area (the platform also reports a Resize), so request the
    // frame that lays out and paints at the new size. Asking for the repaint here is what makes a
    // programmatic toggle present promptly instead of waiting for the next dirty source.
    loop->mark_render_dirty();
    host->request_full_repaint();
}

bool WindowHost::Impl::fullscreen() const {
    return available && window != nullptr && window->metrics().fullscreen;
}

bool WindowHost::Impl::fullscreen_supported() const {
    return available && window != nullptr && window->supports_fullscreen();
}

// Showing or hiding the platform window (issue #181). Hiding is the app's own decision that the
// window is not on screen, so it is tracked separately from the platform's occlusion report: a
// `pauseWhenOccluded=false` config must not be able to make a hidden window paint.
void WindowHost::Impl::set_visible(bool visible) {
    if (!available || window == nullptr) {
        return;
    }
    if (visible) {
        window->show();
    } else {
        window->hide();
    }
    hidden_by_app_ = !visible;
    timer_host.set_paused(paused());
    if (host != nullptr) {
        host->snap_layout_motion(); // changes while hidden, or a running move, land at once
    }
    if (visible) {
        // Nothing painted while hidden describes the screen, so the first frame after showing is a
        // full one. `request_full_repaint` also marks the loop dirty, which is what wakes an
        // on-demand loop that has been parked since the hide.
        host->request_full_repaint();
    }
}

bool WindowHost::Impl::visible() const {
    return available && window != nullptr && !hidden_by_app_;
}

} // namespace tessera::app
