// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/app/frame_times.hpp"
#include "tessera/app/host.hpp"
#include "tessera/app/lifecycle_sink.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/app/window_chrome.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/app/window_frame_stats.hpp"
#include "tessera/app/window_notice.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/memory.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/hal/event_source.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/runtime/config.hpp"
#include "tessera/runtime/diagnostics.hpp"
#include "tessera/ui/accessibility/snapshot_provider.hpp"
#include "tessera/ui/animation/view_transition.hpp"
#include "tessera/ui/input/key_bindings.hpp"
#include "tessera/ui/scale/aa_policy.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::rendering::rhi {
class Device;
}

namespace tessera::runtime {
class Clock;
}

namespace tessera::diagnostics {
class TraceRecorder;
}

namespace tessera::ui::assets {
class AssetBundle;
class ComposedAssetBundle;
} // namespace tessera::ui::assets

namespace tessera::ui {
class FocusManager;
class InputRouter;
struct InputEvent;
} // namespace tessera::ui

namespace tessera::ui::text {
class TextMeasurer;
class TextInputRuntime;
} // namespace tessera::ui::text

namespace tessera::app {

// Window creation and presentation options for WindowHost. `font_path` is required: the 2D sink
// shapes text through the loaded face (apps bundle the font; tools pass a file path).
struct WindowOptions {
    std::string title = "Tessera";
    std::uint32_t width = 900;
    std::uint32_t height = 620;
    bool visible = true;
    bool vsync = true;
    // Present-rate cap for the driver: 0 = uncapped (the display/vsync is the practical limit).
    // A non-zero cap makes the loop park on the pacer deadline instead of presenting early.
    // Negative or non-finite values are rejected by the WindowHost constructor.
    double max_fps = 0.0;
    // The display refresh, in Hz; 0 = unknown. A caller normally leaves this at 0: the host
    // resolves it once from the platform (`hal::Platform::displays()` for the display named by
    // `WindowMetrics::display`: the window's monitor on Windows, the active RandR CRTC on
    // X11/Xvfb, unknown elsewhere) and an explicit non-zero
    // value always wins over that query. It is the divisor base of the adaptive present cap
    // (docs/design/performance.md section 6, step 3) and the ceiling that cap may never exceed;
    // with 0 there is no divisor, so the adaptive cap stays at `max_fps` and the pacer keeps its
    // documented deadline pacing (runtime-config-v1.md section 5.2).
    double refresh_hz = 0.0;
    std::string font_path;
    std::vector<std::string> extra_font_paths; // more weights, picked per run by `font-weight`
    std::shared_ptr<const ui::text::TextMeasurer> text_measurer;
    // The embedded assets a `Path` / SVG node names (the generated `vector_assets()` bundle, the
    // project manifest bundle, or both composed). Borrowed: they must outlive the window group.
    // With neither set a vector draw is the documented no-op. A device-wide input: the first window
    // to present builds the shared vector stack from it, so later windows of a group use the same
    // one. `vector_bundles` wins over `vector_assets` when both are set (ComposedAssetBundle
    // order).
    const ui::assets::AssetBundle* vector_assets = nullptr;
    const ui::assets::ComposedAssetBundle* vector_bundles = nullptr;
    // Build the path texture cache for foreign PaintSink::draw_path calls (issue #1723) even when
    // no vector bundle is set: without it (and without a bundle) a path draw is a no-op in the
    // Batched2DSink. Set it when a CanvasSurface paints paths.
    bool path_resources = false;
    // The embedded raster images an `Image` node's `src` names (the generated `images::bundle()`
    // of issue #1299). Borrowed, like `vector_assets`: it must outlive the window group. With it
    // unset an image draw is the sink's documented no-op. A device-wide input, so every window of
    // a group paints the same images.
    const ui::assets::AssetBundle* image_assets = nullptr;
    // Creates the backend device with the Khronos validation layer (and synchronization validation)
    // enabled. Off in production; GPU tests turn it on to prove a frame run is validation-clean.
    bool validation = false;
    // Borrowed time source for the host-owned caret blink (docs/specs/text-editing-v1.md section
    // 12). Null keeps the HAL monotonic clock; tests inject a ManualClock so blink phases are
    // deterministic. It is the caret tick clock only: frame dt and pacing stay on the system clock.
    runtime::Clock* clock = nullptr;
    // Borrowed deterministic simulation clock for view-transition progress (docs/specs/
    // view-transitions-v1.md sections 4 and 12). Null integrates each frame's dt on the host's own
    // simulation timeline; tests inject a ManualClock so progress is fixed per frame. Independent
    // of the caret clock above.
    runtime::Clock* view_transition_clock = nullptr;
    // The project's `runtime` object (docs/specs/runtime-config-v1.md). Consumed in this slice:
    // `animationInterpolation` (pipeline paint interpolation), `pauseWhenOccluded`
    // (occluded/minimized pause) and the adaptive-quality keys `adaptiveQuality`, `powerPolicy`,
    // `renderScale`, `minRenderScale` and `frameBudgetMs` (the decision layer plus the
    // render-target consumer: a downgrade renders the scene into a smaller target and resamples it
    // up on present, while the window, swapchain, layout and glyph atlas keep their size).
    // Section 6.2 lists the keys still unwired. The defaults match RuntimeConfig{} exactly, so a
    // caller that does not set it keeps today's behaviour.
    tessera::RuntimeConfig runtime;
    // The OS backdrop of a translucent window (glass-v1.md section 6): the resolved root
    // `window-backdrop` request. `Disabled` keeps the window opaque, `Auto` picks the best material
    // the platform has, and a named material falls back to opaque with one
    // TESSERA_GLASS_WINDOW_UNSUPPORTED. Non-`Disabled` implies a translucent client area.
    hal::WindowBackdrop backdrop = hal::WindowBackdrop::Disabled;
    // Window chrome (docs/specs/window-chrome-v1.md): `window.titleBar` and the resolved
    // `{background, foreground, scheme}` of the startup manifest. `Custom` mounts the framework
    // `WindowChrome` on Windows and warns `TESSERA_CHROME_UNSUPPORTED` elsewhere, keeping the
    // system chrome. With `chrome` unset and `System` nothing is applied: the OS owns the title
    // bar.
    TitleBarMode title_bar = TitleBarMode::System;
    std::optional<ChromeRecord> chrome;
    // Makes the client area translucent without asking for a named material (the `Window` option of
    // glass-v1.md section 6). Where the platform (or the swapchain) cannot present per-pixel alpha,
    // the window degrades to opaque with the same diagnostic.
    bool transparent = false;
    std::optional<ui::ScrollPhysicsProfile> scroll_physics; // platform profile override (#1861)
    // Opts into the undocumented Windows 10 acrylic accent policy. Off by default; ignored on
    // Windows 11 and every other platform (glass-v1.md section 6).
    bool win10_acrylic = false;
    // The pull-side accessibility provider the shell owns (issue #189). Set it on a platform whose
    // accessibility API asks for one node at a time (Android's `AccessibilityNodeProvider`) rather
    // than being pushed a tree: the driver then keeps this provider current on the thread that owns
    // the scene, and the shell queries it from the platform's own thread. Null (the default) leaves
    // the platform's push bridge in charge, which is every desktop platform. Borrowed: the caller
    // must outlive the host, normally because it is a member of the caller's own state.
    ui::a11y::SnapshotProvider* accessibility_provider = nullptr;
    // The deliberate switch for display-aware anti-aliasing (docs/design/display-aware-rendering.md
    // section 6). On (the default) the window resolves a `ui::scale::AaPolicy` from its metrics and
    // applies it to text rasterization and border snapping, re-resolving it between frames on a
    // metrics change. Off pins `golden_aa_policy()` - the pre-policy text behavior - because
    // turning it on changes the default text hinting from the font's own hints to light
    // at 1.0-1.5x. Golden mode overrides the switch: a renderer configured with `golden_mode` (or
    // with AA disabled) uses the golden policy regardless of this value and of the display.
    bool display_aware_aa = true;
    // Requested MSAA sample count for the presentation frame: 1 (the default) or 4. The window does
    // not take the request verbatim: the AA policy resolves it (docs/design/display-aware-rendering
    // section 4, S8), keeping 4 only when AA is on, the power preset is not reduced, the render
    // scale is below `kMsaaMaxScale`, the device reports 4x support for the swapchain format, and
    // the run is not golden. Anything else presents a single sample, which is the byte-identical
    // default path. Any value other than 4 is treated as 1.
    std::uint32_t msaa_samples = 1;
    // The native surface the caller already owns, for a platform that cannot create a window on its
    // own (Android). Null on every platform that creates its own window, which is the default and
    // what every existing caller keeps. The token is opaque: only the platform backend interprets
    // it, so this header stays OS-free (ADR-020 rule 1). On Android it is the `ANativeWindow*` from
    // the `SurfaceView`/`TextureView` holder or `NativeActivity`, and `dpi_scale` is the density
    // the platform reported.
    hal::NativeSurfaceToken surface;
    float dpi_scale = 1.0f;
    // The app's caret-blink policy, pushed by the driver every iteration
    // (docs/specs/text-editing-v1.md section 12). The host owns the blink state machine, but only
    // the app knows whether a text field is focused and editable, so the app answers through this
    // callback and the host feeds the answer to `set_caret_active`. Null keeps the pre-existing
    // behaviour exactly: the caret stays inactive until the app calls `set_caret_active` itself,
    // which is what every desktop caller does today.
    //
    // It is a plain function pointer plus a context rather than a `std::function` because it runs
    // once per driver iteration, and the host must not allocate on that path.
    bool (*caret_active)(void* user) = nullptr;
    void* caret_active_user = nullptr;
    // The text runtime whose paint decoration carries the caret, when the app has one. The driver
    // pushes its blink result into it (`TextInputRuntime::set_caret_blink_visible`) and republishes
    // the decoration, which makes the caret blink instead of staying solid. Null leaves the blink
    // internal (no text field, the old behaviour). Borrowed: clear it before the runtime dies.
    ui::text::TextInputRuntime* caret_target = nullptr;
    // When set, the driver asks this for the blink target once per iteration instead of using
    // `caret_target`, so focus moving between two fields moves the blink without the app re-binding
    // the option (`app::CaretSeam` answers this and `caret_active` from the same walk, issue
    // #1273). The returned runtime is borrowed for the iteration; the driver never keeps it past
    // `sync_caret_target`. Null keeps `caret_target`.
    ui::text::TextInputRuntime* (*caret_target_fn)(void* user) = nullptr;
    void* caret_target_user = nullptr;
    // UI-thread watchdog stall threshold in seconds; non-finite/non-positive uses the 0.5 s
    // default. Device-wide for a private group; a caller-provided group keeps its own value.
    double ui_stall_threshold_seconds = 0.5;
    // Borrowed sinks for the offscreen pool's warning and counters; null: stderr, none.
    diagnostics::Logger* logger = nullptr;
    diagnostics::MetricsRegistry* metrics = nullptr;
    // Borrowed built-in tracer; null (or stopped) records no CPU zone or GPU interval.
    diagnostics::TraceRecorder* trace = nullptr;
};

// The production window driver: owns the platform window, the Vulkan device + swapchain, the
// Batched2D renderer and the font/text stack, and drives an AppHost frame loop:
//   events -> InputPump -> update scheduler -> style/layout/sync/damage -> paint -> present.
// Resize/DPI changes resize the swapchain and the host; a close event ends the loop.
//
// A static scene idles: the loop parks on the bounded platform wait for the pacer's next deadline
// (clamped by app/idle_policy.hpp) and presents nothing until input, a resize or a scheduled update
// asks for a changed frame. `run(max_frames > 0)` forces that many frames (CI smoke). The loop
// never waits on the GPU; teardown drains submitted lists with a bounded per-list poll, and a host
// can run() again (the input queue is reattached on entry).
//
// A window the platform reports as occluded or minimized is paused (docs/design/window-resize.md
// section 8): no frame is begun, so nothing is acquired, painted or presented and the animation
// runtime does not tick, while the loop keeps pumping events/input and parking on the bounded wait.
// Focus/blur alone never pauses. The pause is cleared by the platform's restore/visible event or a
// `WindowMetrics` snapshot whose `occluded` and `minimized` are both false; the resume edge
// requests a full repaint. A paused window makes `run(max_frames)` wait to become visible or close.
//
// A lost device does not end the run: the driver releases the lost generation, lets the runtime's
// DeviceRecoveryController attempt recovery, rebuilds the device when that is spent, and recreates
// the swapchain, renderer, glyph atlas and sink before repainting a full frame. The attempt budget
// is app/recovery_policy.hpp; when it is spent (or the stack cannot be rebuilt) run() returns with
// stats.stalled and stats.device_state == Lost.
//
// The host owns the window's caret blink (docs/specs/text-editing-v1.md section 12): the app sets
// set_caret_active(), a painter reads caret_visible(), and each run()/pump_once() iteration ticks
// the blink. A flip requests one frame; an inactive caret or a paused window ticks nothing.
//
// One window per host (docs/design/app-host.md section 5). The host is single-threaded and must be
// created, run and destroyed on the same thread as the window.
class WindowHost final {
public:
    // `root` and `scheduler` are borrowed; `sheet` is owned. The root's inline styles for window
    // size are host-owned; an app may set additional root inline styles before run().
    WindowHost(ui::Node& root, ui::style::CompiledStyleSheet sheet, WindowOptions options,
               ui::UpdateScheduler* scheduler = nullptr);
    // The multi-window form (issue #228): present through a shared `WindowDevice`, so every window
    // in the group shares one `rhi::Device`, one renderer, one glyph atlas, one pipeline set, one
    // `RuntimeLoop` and one `FramePacer`. `group` is borrowed, must outlive this host and serves at
    // most `kMaxWindowsPerDevice` windows. The single-window constructor builds a private group.
    WindowHost(ui::Node& root, ui::style::CompiledStyleSheet sheet, WindowOptions options,
               WindowDevice& group, ui::UpdateScheduler* scheduler = nullptr);
    // The re-resolvable forms (issue #1251): a media-independent `PreparedStyleSheet`
    // (`ui::style::prepare_stylesheet(css)`) is resolved against the window's own size and
    // re-resolved when a resize crosses an `@media` breakpoint, through `AppHost`'s prepared path
    // (issue #436). A `CompiledStyleSheet` is resolved once, at whatever context the caller
    // compiled it against; the overloads above freeze that answer, so a viewport rule compiled at
    // the default 1280x720 never follows the window. `sheet` is taken by const reference and
    // copied by the host, which keeps it for every re-resolve.
    WindowHost(ui::Node& root, const ui::style::PreparedStyleSheet& sheet, WindowOptions options,
               ui::UpdateScheduler* scheduler = nullptr);
    WindowHost(ui::Node& root, const ui::style::PreparedStyleSheet& sheet, WindowOptions options,
               WindowDevice& group, ui::UpdateScheduler* scheduler = nullptr);
    ~WindowHost();

    WindowHost(const WindowHost&) = delete;
    WindowHost& operator=(const WindowHost&) = delete;
    WindowHost(WindowHost&&) = delete;
    WindowHost& operator=(WindowHost&&) = delete;

    // False when the platform has no window backend or the device cannot present; run() then
    // returns immediately with stats().available == false.
    [[nodiscard]] bool available() const;

    // The platform window the host owns (a borrow), or null; Android's shell forwards input here.
    [[nodiscard]] hal::Window* window() const;

    // The process platform behind this host's group (ADR-142); null if none exists. Borrowed.
    [[nodiscard]] hal::Platform* platform() const noexcept;

    // Runs until the window closes. With max_frames > 0 it stops after that many presented frames,
    // forcing a frame even when the scene is clean (the bounded CI path). Callable more than once.
    WindowFrameStats run(std::uint32_t max_frames = 0);

    // One bounded driver iteration for automation and tests: pump the platform event queue and
    // queued input, honour the occlusion/minimize pause, tick the loop and paint/present at most
    // one frame. Returns true when that iteration presented a frame. It never parks, never retries
    // and never services a lost device (run() owns pacing, retry and recovery), so a caller decides
    // when to call it again; it is not a loop of its own and must not be called in a tight spin.
    //
    // It shares state with run(): the input queue is reattached on entry, the first call paints
    // (startup frames are a frame cause), device_state starts Ready on a healthy host, and every
    // counter accumulates in stats() exactly as run() does. Paused iterations count in
    // paused_iterations and return false.
    bool pump_once();

    // --- host-driven loop (issue #1852) --------------------------------------
    // One iteration for an app that owns its event loop (ASIO, a game loop, a host toolkit): pump
    // the platform for at most `timeout_seconds` (0 polls), then one bounded iteration (at most
    // one present; a settled scene presents nothing). Call it instead of run(), never beside it.
    bool run_once(double timeout_seconds = 0.0);
    bool pump(); // run_once(0.0): the wake handle fired, do your work
    // Seconds until this host next needs a tick (pacer, timer, behavior, activity or caret flip);
    // never negative, `runtime::kNoDeadline` when settled. The host loop sleeps at most this long.
    [[nodiscard]] double next_wait_seconds();
    // The fd/OS handle for the host loop's wait set; signalled on async completions, system events
    // and registered sources. Timers are not signalled: bound the wait by `next_wait_seconds()`.
    [[nodiscard]] hal::WakeHandle wake_handle() const;

    // One live-resize frame as the Windows modal drag loop and its timer drive it (test seam).
    void pump_live_frame();
    // run() installs the live-resize callback itself; a pump_once() caller (a scripted run, a test
    // harness) passes true around an OS resize loop, or the window shows the last frame stretched.
    // Pass false before the host is destroyed or run() is called.
    void set_live_resize_frames(bool enabled);
    // Queues one normalized input event as if the platform had produced it; the next run() pumps
    // it through the same InputPump/InputRouter path as real OS input (automation, tests).
    bool post_input(const ui::InputEvent& event);

    // Drains `completions` on this host's loop each tick and wakes its park on a post (the
    // single-window `WindowDevice::set_completion_wake`, #1160). Null detaches; do so before the
    // queue dies.
    void attach_completions(runtime::CompletionQueue* completions);

    // The focus manager the window's input router drives. Generated components that use
    // `ref.focus()`/`ref.blur()` take it through `set_focus_manager` (issue #226); lives as long as
    // the window.
    [[nodiscard]] ui::FocusManager& focus_manager();

    // The pump's router, and the hook run after each consumed input batch (UI thread, must not
    // block) with the accelerators that fired; null clears it. Use `bind_behaviors` (#1183).
    [[nodiscard]] ui::InputRouter& input_router();
    using InputHook = void (*)(void* user, ui::InputRouter&, std::span<const ui::BindingId> fired);
    void set_input_hook(InputHook hook, void* user = nullptr);

    // The frame-boundary hook (#1225): once per driver iteration (`run()` and `pump_once()`) after
    // input dispatch and before the frame decision, UI thread, must not block; independent of the
    // input hook (`bind_behaviors` owns that one). Null clears it; clear before `user` dies.
    using FrameHook = void (*)(void* user);
    void set_frame_hook(FrameHook hook, void* user = nullptr);

    // The per-frame hook (issue #1376): called once at the top of every frame with the runtime
    // clock, after the pause guard, so a behavior deadline (a Toast timer, the clipboard "Copied"
    // reset) advances exactly once per frame. Unlike the input-side `FrameHook` it runs even when
    // no input was dispatched. Null clears it; do so before `user` dies.
    using FrameTickHook = void (*)(void* user, double now_s);
    void set_frame_tick_hook(FrameTickHook hook, void* user = nullptr);
    // Behavior wake-deadline query (#1890): earliest absolute instant a behavior needs ticking, or
    // infinity; the driver joins it into idle parks and ticks the frame hook when due.
    using BehaviorDeadlineHook = double (*)(void* user);
    void set_behavior_deadline_hook(BehaviorDeadlineHook hook, void* user = nullptr);

    // Starts a window-wide view transition (docs/specs/view-transitions-v1.md, issue #1810): queues
    // `update` to run at the next tick boundary, captures the previous presented frame into the old
    // image, renders the committed new UI offscreen and composites both through the built-in
    // effect. The update must commit the new UI; `finished` resolves at a tick boundary after the
    // last composed frame is presented (or when the transition is skipped). The previous frame
    // must have been painted into the window's readable frame target (frameTarget `always`, or a
    // partial frame); otherwise the transition ends with the `capture` skip and the new UI is
    // drawn directly. Without a usable presentation the returned handle is inert.
    ui::animation::ViewTransitionHandle
    start_view_transition(std::function<void()> update,
                          const ui::animation::ViewTransitionSpec& spec = {});

    // The window title (`useDocumentTitle`, dom-substitutes-v1.md section 9). `title()` is what the
    // host last set, starting at `WindowOptions::title`; `set_title` forwards to the platform
    // window on the UI thread (a platform with no title keeps the value and shows nothing) and
    // never blocks.
    [[nodiscard]] std::string title() const;
    void set_title(std::string_view title);

    // The committed layout, for behaviors that measure (`useElementSize`); see
    // `AppHost::layout_read_model`. Lives as long as the window.
    [[nodiscard]] const ui::layout::LayoutReadModel& layout_read_model() const;
    // The post-layout hook: forwarded to `AppHost::set_post_layout_hook`. Use `bind_behaviors`.
    using PostLayoutHook = void (*)(void* user);
    void set_post_layout_hook(PostLayoutHook hook, void* user = nullptr);

    // The window-notice hook (`useWindowEvent`): called once per kind per driver iteration, after
    // the queued input has been dispatched, for a resize, focus or blur since the last call. Null
    // clears it; do so before `user` dies. Use `bind_behaviors`.
    void set_window_notice_hook(WindowNoticeHook hook, void* user = nullptr);

    // Applies a metrics snapshot as if the platform had reported a resize/DPI change: the swapchain
    // is resized, the AppHost re-lays out at the new logical size and the next frame is requested.
    void apply_metrics(const hal::WindowMetrics& metrics);

    // Installs (or clears, with null) the lifecycle seam (ADR-050 section 1 rule 1). The driver
    // forwards the transitions it already folds into its occlusion/minimize pause - `Focus`,
    // `Blur`, `Minimized`, `Occluded`, `Restored`, `Close`, in poll order, plus the same
    // transitions when a `WindowMetrics` snapshot reports them - so a layer above can derive the
    // app state without the driver naming an app state. The sink is borrowed and must outlive its
    // installation; installing nothing (the default) leaves the driver's behaviour unchanged.
    void set_lifecycle_sink(LifecycleSink* sink);

    // Enters or leaves full-screen (docs/specs/window-chrome-v1.md section 13, issue #232). The
    // platform owns the mechanism and the bounds to restore: the boundary is asynchronous on X11,
    // and `fullscreen()` is the state the window manager resolved, not the last request. Escape and
    // OS shortcuts are the app's, not the framework's (media-components-v1.md section 8); a
    // platform that cannot do full-screen reports one TESSERA_WINDOW_UNSUPPORTED and does nothing.
    void set_fullscreen(bool fullscreen);

    // The state the platform currently reports: true only while the window really is full-screen.
    [[nodiscard]] bool fullscreen() const;

    // Shows or hides the platform window (issue #181). A hidden window is the tray app's steady
    // state: it keeps pumping events, input and services, but acquires, paints and presents
    // nothing. This is the runtime half of `WindowOptions::visible` (creation state); a window
    // created `visible = false` still presents (the offscreen/CI pattern). Hiding is not closing:
    // the scene, swapchain and group place stay, so showing is one repaint, and showing latches a
    // full repaint because nothing painted while hidden can be trusted.
    void set_visible(bool visible);

    // Whether the app has this window on screen: false after `set_visible(false)`, and false for a
    // host with no window at all. It reports the app's decision, not the platform's occlusion state
    // (which `stats()` and the lifecycle seam already carry).
    [[nodiscard]] bool visible() const;

    // Low power signal (element-transitions-v1 section 6): keeps `layout-animation: position`,
    // drops size tweens and shapes view transitions as crossfade without shared names. Forwarded
    // to the AppHost; no OS power-state producer exists yet, so a driver calls this.
    void set_low_power(bool enabled);

    // False when this platform cannot do full-screen at all (no window backend, a display with no
    // EWMH window manager). A UI that would offer a full-screen control hides or disables it,
    // rather than calling set_fullscreen() and hoping.
    [[nodiscard]] bool fullscreen_supported() const;

    // The app's one focus/editability/selection input for the caret: pass `focused && !read_only &&
    // !has_selection` (EditController::caret_blink_active). Deactivating hides the caret and stops
    // ticking (no frames); activating shows it, restarts the cycle and requests one frame.
    void set_caret_active(bool active);

    // What a painter reads: the caret's visibility (false while inactive).
    [[nodiscard]] bool caret_visible() const;

    [[nodiscard]] const WindowFrameStats& stats() const;
    // This window's services (#1611, ADR-104 follow-up 4): the group's built-ins with this
    // surface's `TimerHost` in front, so timers pause while the window is hidden or occluded (and a
    // `keepAlive` timer ignores it). Mount a root with it, or make it the parent of the app's own
    // scope; the other group services resolve through the parent (`WindowDevice::services()`).
    [[nodiscard]] const appfw::ServiceContext& services() const;
    // The device group's activity registry (app/activity_guard.hpp, appfw-vs-gpui section 9
    // item 4): acquire an `ActivityGuard` for capture/compute/export spans ("do not suspend
    // while this runs"). While any guard is held the driver's idle park drops to the activity
    // poll (`kActivityPollSeconds`) instead of the full clamp, in both `WindowHost::run()` and
    // the group's `next_wait_seconds()`. Thread-safe; the registry is the group's member, so a
    // guard must not outlive the group (releasing one afterwards still settles safely).
    [[nodiscard]] ActivityRegistry& activity_registry();
    [[nodiscard]] const ActivityRegistry& activity_registry() const;
    // The RHI device this window presents through: the group's device (issue #1703, the window-mode
    // twin of `CaptureOptions::lend_device`), for an app that hosts caller-owned textures in a node
    // (the gallery `ChartsHost` shape). Null while the group has no device, so skip hosted content
    // exactly as you skip painting when `available()` is false. Borrowed: a device-loss recovery
    // replaces it, so re-read after recovery and never outlive the host (or group). Never waits.
    [[nodiscard]] rendering::rhi::Device* device() const noexcept;

    // The host the driver feeds; expose for tests and late root style changes. Reference is stable
    // for the WindowHost lifetime.
    [[nodiscard]] AppHost& host();

    // Test and diagnostics seam (ADR-083): a blocking readback of the persistent frame target as
    // painted by the last frame (`runtime.frameTarget`). It submits and waits on the GPU, so it is
    // never called from a frame path. Nullopt without a frame target. Channel order is the
    // swapchain format's (BGRA on most desktop surfaces).
    [[nodiscard]] std::optional<CapturedFrame> capture_frame_target();

#if defined(TESSERA_VULKAN_TEST_HOOKS)
    // Test seam, compiled only when the backend's fault-injection hooks are on: the live RHI
    // device, so a GPU test can inject one device-lost fault through the backend's existing seam
    // (VulkanDevice::inject_fault_for_testing). Not part of the public contract; the type stays
    // opaque to app code.
    [[nodiscard]] rendering::rhi::Device& device_for_testing();
#endif

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;

    // The one body behind the four constructors above: validates the pacing options, builds the
    // private one-window group when none was handed over, constructs the Impl and re-registers the
    // window with the group (registration inside Impl precedes `impl_`, see window.cpp).
    void
    construct_impl(ui::Node& root,
                   std::variant<ui::style::CompiledStyleSheet, ui::style::PreparedStyleSheet> sheet,
                   WindowOptions options, WindowDevice* shared_group,
                   ui::UpdateScheduler* scheduler);

    // The group drives this window's iteration (issue #180). `WindowDevice::pump_windows_once()`
    // walks its window list and calls this form with the tick it already took:
    // `RuntimeLoop::tick()` consumes the render request, so a second window that ticked the loop
    // itself would never paint. The pacer is likewise advanced once per tick by the group, not once
    // per window.
    friend class WindowDevice;
    bool pump_once(const runtime::RuntimeTick& tick, bool advance_pacer);
    [[nodiscard]] double behavior_wait_seconds() const;
};

} // namespace tessera::app
