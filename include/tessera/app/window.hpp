// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/app/frame_times.hpp"
#include "tessera/app/host.hpp"
#include "tessera/app/lifecycle_sink.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/app/window_device.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/memory.hpp"
#include "tessera/diagnostics/metrics.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/runtime/config.hpp"
#include "tessera/runtime/diagnostics.hpp"
#include "tessera/ui/accessibility/snapshot_provider.hpp"
#include "tessera/ui/input/key_bindings.hpp"
#include "tessera/ui/scale/aa_policy.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace tessera::rendering::rhi {
class Device;
}

namespace tessera::runtime {
class Clock;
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
    // resolves it once from the platform (`hal::Window::display_refresh_hz()`: the window's monitor
    // on Windows, the active RandR CRTC on X11/Xvfb, unknown elsewhere) and an explicit non-zero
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
    // Creates the backend device with the Khronos validation layer (and synchronization validation)
    // enabled. Off in production; GPU tests turn it on to prove a frame run is validation-clean.
    bool validation = false;
    // Borrowed time source for the host-owned caret blink (docs/specs/text-editing-v1.md section
    // 12). Null keeps the HAL monotonic clock; tests inject a ManualClock so blink phases are
    // deterministic. It is the caret tick clock only: frame dt and pacing stay on the system clock.
    runtime::Clock* clock = nullptr;
    // The project's `runtime` object (docs/specs/runtime-config-v1.md). Consumed in this slice:
    // `animationInterpolation` (pipeline paint interpolation), `pauseWhenOccluded`
    // (occluded/minimized pause) and the adaptive-quality keys `adaptiveQuality`, `powerPolicy`,
    // `renderScale`, `minRenderScale` and `frameBudgetMs` (the decision layer plus the
    // render-target consumer: a downgrade renders the scene into a smaller target and resamples it
    // up on present, while the window, swapchain, layout and glyph atlas keep their size).
    // Section 6.2 lists the keys still unwired. The defaults match RuntimeConfig{} exactly, so a
    // caller that does not set it keeps today's behaviour.
    tessera::RuntimeConfig runtime;
    // The OS backdrop of a translucent window (docs/specs/glass-v1.md section 6). This is the
    // resolved root `window-backdrop` request: `Disabled` keeps the window opaque, `Auto` picks the
    // best material the platform has, and a named material falls back to opaque with one
    // TESSERA_GLASS_WINDOW_UNSUPPORTED diagnostic where the platform cannot draw it. A
    // non-`Disabled` value implies a translucent client area.
    hal::WindowBackdrop backdrop = hal::WindowBackdrop::Disabled;
    // Makes the client area translucent without asking for a named material (the `Window` option of
    // glass-v1.md section 6). Where the platform (or the swapchain) cannot present per-pixel alpha,
    // the window degrades to opaque with the same diagnostic.
    bool transparent = false;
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
    // Borrowed sinks for the offscreen pool's warning and counters; null: stderr, none.
    diagnostics::Logger* logger = nullptr;
    diagnostics::MetricsRegistry* metrics = nullptr;
};

// Device health when run() returned. A caller distinguishes a clean exit (Ready, or Unavailable for
// a host that never had a presentation surface) from a run that stopped because a lost device could
// not be recovered (Lost; run() also sets WindowFrameStats::stalled).
enum class WindowDeviceState : std::uint8_t {
    Unavailable,
    Ready,
    Lost,
};

// Counters of one run() call (or the accumulation of pump_once() calls); a skipped run (no window
// backend or no presentation surface) reports available == false and zero frames.
struct WindowFrameStats {
    bool available = false;
    bool stalled = false;     // run() gave up after repeated frame failures (lost device, no image)
    std::uint32_t frames = 0; // frames painted and submitted
    std::uint32_t presented = 0;
    // Presented frames whose damage plan covered the whole target. The window path paints the whole
    // scene on every present, so this is the plan's verdict: a resume after a pause repaints fully.
    std::uint32_t full_repaints = 0;
    // Paint pass of the last painted frame (`runtime.cullDraws`): nodes painted, subtrees skipped.
    std::uint32_t painted_nodes = 0;
    std::uint32_t culled_subtrees = 0;
    // Vector (SVG) draws painted, and how the shared vector stack rasterized them: misses queued on
    // the GPU rasterizer, and GPU requests that fell back to ThorVG (ADR-071); group totals.
    std::uint64_t vector_draws = 0;
    std::uint64_t vector_gpu_rasterizations = 0;
    std::uint64_t vector_gpu_fallbacks = 0;
    std::uint32_t idle_waits = 0;
    std::uint32_t input_events = 0;
    // Memory at the end of the run: the process's resident set (0 and invalid where the OS gives no
    // answer) and the device allocator's bytes by purpose (all zero where untracked);
    // `diagnostics::format_memory_report` renders both. `blocks` far above `allocations` is memory
    // a driver pinned for nothing; it is how the 68 MB-for-6 MB block default was found.
    diagnostics::ProcessMemory process_memory;
    diagnostics::GpuMemory gpu_memory;
    // The offscreen pool (offscreen-layers.md 5e): targets and bytes held now, the peak live
    // together in any frame, and the requests a cap refused over the run (each painted without its
    // effect).
    std::uint32_t offscreen_peak_live = 0;
    std::uint64_t offscreen_bytes = 0;
    std::uint64_t offscreen_refused = 0;
    // Caret visibility flips produced by a blink tick (two per visible+hidden period). A flip
    // requests exactly one frame, so this also counts the caret's frames.
    std::uint32_t caret_blinks = 0;
    // Loop iterations that parked because the window was occluded/minimized. They acquire, paint
    // and present nothing and are not counted as idle_waits (different reason, same no-work rule).
    std::uint32_t paused_iterations = 0;
    // Bounded device-loss recovery (docs/design/window-resize.md section 7): successful recoveries
    // in this run, attempts charged against the budget (app/recovery_policy.hpp), and the final
    // health.
    std::uint32_t recovered = 0;
    std::uint32_t recovery_attempts = 0;
    WindowDeviceState device_state = WindowDeviceState::Unavailable;
    // Swapchain frame pacing (docs/design/gpu/frames.md section 5.1), sampled once per frame
    // attempt from a host counter query: the completion value the GPU reached, how many frame slots
    // are still in flight (0..2), and how many acquires skipped the tick because no slot was
    // reusable. All zero on backends without timeline pacing.
    std::uint64_t timeline_value = 0;
    std::uint32_t frames_in_flight = 0;
    std::uint32_t slots_skipped = 0;
    // Adaptive render scale (docs/design/performance.md section 6.1): the controller's multiplier
    // in force for the last frame, the extent the scene actually rendered into, and the swapchain
    // extent it was presented at. At the default `renderScale` of 1.0 the two extents are equal,
    // `scaled_frames` stays 0 and the frame is the unchanged full-quality direct path.
    float render_scale = 1.0f;
    rendering::rhi::Extent2D target_extent{};
    rendering::rhi::Extent2D present_extent{};
    // Frames presented through a resample of the smaller target (a downgrade was in force), and
    // frames that stayed at full quality because the backend refused the extra target.
    std::uint32_t scaled_frames = 0;
    std::uint32_t scale_fallbacks = 0;
    // ADR-083 frame target (`runtime.frameTarget`): frames painted into the window's persistent
    // target and copied into the swapchain image, and frames that painted directly instead because
    // the target could not be allocated.
    std::uint32_t frame_target_frames = 0;
    std::uint32_t frame_target_fallbacks = 0;
    // Of `frame_target_frames`, those that replayed only the damage plan's regions over the
    // previous frame (LoadOp::Load) instead of redrawing the whole target (ADR-083 follow-up 2).
    std::uint32_t frame_target_partial_frames = 0;
    // ADR-083 follow-up 3. Of `frame_target_frames`, those whose composite copied only the regions
    // the acquired image missed, and those that carried a retention canary probe. The verdict of
    // the canary: 0 not verified yet (whole-target copies), 1 verified (damage-only copies), 2
    // failed (whole-target copies for good).
    std::uint32_t frame_target_damage_copies = 0;
    std::uint32_t frame_target_canary_probes = 0;
    std::uint8_t frame_target_retention = 0;
    // Adaptive present cap (docs/design/performance.md section 6, step 3): the cap the pacer is
    // currently applying (0 = uncapped), the present interval that cap derives (0 = present when
    // ready), and how many times a quality change moved the cap. The cap is applied through the
    // pacer's existing rate-change path, so a downgrade takes effect at the next frame boundary
    // without a blocking wait or a swapchain recreation.
    double present_cap_hz = 0.0;
    double present_interval_seconds = 0.0;
    std::uint32_t present_cap_changes = 0;
    // GPU frame-time signal (docs/design/performance.md section 6.1): which source produced the
    // last adaptive-quality observation, how many observations used a completed submission's GPU
    // interval, and how many fell back to the CPU time even though the device reported usable
    // timestamps (the first frame after startup, a skipped read, a missing interval). A fallback is
    // counted, never reported as a GPU number.
    runtime::FrameTimeSource frame_time_source = runtime::FrameTimeSource::Cpu;
    std::uint32_t gpu_frame_time_samples = 0;
    // The latest GPU timestamp interval read back (ms; at most two frames old, 0 before the first),
    // for measurement tools that want the per-frame series rather than the adaptive signal.
    double last_gpu_frame_time_ms = 0.0;
    std::uint32_t gpu_frame_time_fallbacks = 0;
    // The resolved OS backdrop of the window and whether it presents a translucent client area
    // (docs/specs/glass-v1.md section 6). They are read from the platform's WindowMetrics when the
    // run starts, and the opaque fallback reports the first two as `NoMaterial`/false.
    hal::BackdropMaterial backdrop = hal::BackdropMaterial::NoMaterial;
    bool transparent = false;
    // Display capabilities (docs/specs/os-events-v1.md sections 2 and 11, ADR-023 rule 4): how many
    // times a `RefreshRateChanged`/topology event moved the pacer's divisor base away from its
    // creation-time value (0 for a static window), and the topology list length read at the last
    // display event (0 when the backend has no per-monitor source). The display id and refresh are
    // already observable through `WindowMetrics`, so they are not duplicated here.
    std::uint32_t refresh_rate_changes = 0;
    std::uint8_t display_count = 0;
    // Display-aware AA (docs/design/display-aware-rendering.md section 6): the device scale the
    // last frame was painted at and the policy resolved from the window's latest metrics. Both are
    // resolved between frames - at creation and on a metrics change - so a frame never moves them;
    // they are reported here so a test can prove the window wired the policy rather than leaving
    // the renderer on its golden default.
    float device_scale = 1.0f;
    ui::scale::AaPolicy aa_policy = ui::scale::golden_aa_policy();
    // The frame's composed CSS -> target factor (device scale x adaptive render-scale factor),
    // which the window hands to the batched renderer so the CSS-painted scene and the T1 glyph
    // quads land on the physical pixel grid. 1.0/1.0 is the path where the transform is not applied
    // at all.
    float content_scale_x = 1.0f;
    float content_scale_y = 1.0f;
    // MSAA sample count of the presentation stack (1 or 4; display-aware-rendering.md section 4,
    // S8), resolved once per presentation generation.
    std::uint32_t sample_count = 1;
    // Present intervals of run() with the first warmup drop (kBenchWarmupFrames); bench_report.hpp.
    FrameTimeSummary frame_times;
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
    ~WindowHost();

    WindowHost(const WindowHost&) = delete;
    WindowHost& operator=(const WindowHost&) = delete;
    WindowHost(WindowHost&&) = delete;
    WindowHost& operator=(WindowHost&&) = delete;

    // False when the platform has no window backend or the device cannot present; run() then
    // returns immediately with stats().available == false.
    [[nodiscard]] bool available() const;

    // The platform window the host owns (a borrow, invalid after the host is destroyed), or null.
    //
    // It exists for a platform whose input arrives through a callback the host does not own
    // (Android's `onInputEvent`), so the shell can forward an event to the window's translator;
    // every other platform pumps input from `run()`.
    [[nodiscard]] hal::Window* window() const;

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

    // One live-resize frame as the Windows modal drag loop and its timer drive it (test seam).
    void pump_live_frame();
    // run() installs the live-resize callback itself; a caller that drives the window with
    // pump_once() (a scripted run, a test harness) gets none, and while the OS holds the thread in
    // its resize loop the window then shows the last frame stretched to the new size. Pass true
    // around such a loop and false before the host is destroyed or run() is called.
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

    // The frame-boundary hook (#1225): runs once per driver iteration (`run()` and `pump_once()`),
    // right after the queued input has been dispatched and before the frame is decided, on the UI
    // thread, so it must not block. It is the place for work that has to land between input and the
    // next frame, such as committing a router controller or syncing a virtual list; a change it
    // makes to the scene is seen by that same iteration's dirty check. Independent of the input
    // hook
    // (`bind_behaviors` owns that one). Null clears it; do so before `user` dies.
    using FrameHook = void (*)(void* user);
    void set_frame_hook(FrameHook hook, void* user = nullptr);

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

    // Enters or leaves full-screen on the platform window (docs/specs/window-chrome-v1.md
    // section 13, issue #232). The platform owns the mechanism and the bounds to restore, so this
    // is the whole app-facing surface: the boundary is asynchronous on X11, and `fullscreen()` is
    // the state the window manager resolved, not the last request. Escape and the OS shortcuts are
    // the app's, not the framework's (media-components-v1.md section 8); they come back as a
    // metrics change, so a caller that mirrors the state should read fullscreen() rather than cache
    // the last request. A platform that cannot do full-screen reports one
    // TESSERA_WINDOW_UNSUPPORTED diagnostic on the first request and does nothing.
    void set_fullscreen(bool fullscreen);

    // The state the platform currently reports: true only while the window really is full-screen.
    [[nodiscard]] bool fullscreen() const;

    // Shows or hides the platform window (issue #181). A hidden window is the tray app's steady
    // state: it keeps pumping events and input and its services keep running, but it acquires,
    // paints and presents nothing, so a hidden app costs no GPU work.
    //
    // This is the runtime half of `WindowOptions::visible`, which only sets the creation state. A
    // window created with `visible = false` is the offscreen/CI pattern (it keeps presenting);
    // hiding through this call is the app's decision that the window is not on screen, so it stops
    // presenting and no config switch can override it.
    //
    // Hiding is not closing: the window keeps its scene, swapchain and group place, so showing it
    // again is one repaint. Showing latches a full repaint, because nothing painted while hidden
    // can be trusted to describe the screen.
    void set_visible(bool visible);

    // Whether the app has this window on screen: false after `set_visible(false)`, and false for a
    // host with no window at all. It reports the app's decision, not the platform's occlusion state
    // (which `stats()` and the lifecycle seam already carry).
    [[nodiscard]] bool visible() const;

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

    // The group drives this window's iteration (issue #180). `WindowDevice::pump_windows_once()`
    // walks its window list and calls this form with the tick it already took:
    // `RuntimeLoop::tick()` consumes the render request, so a second window that ticked the loop
    // itself would never paint. The pacer is likewise advanced once per tick by the group, not once
    // per window.
    friend class WindowDevice;
    bool pump_once(const runtime::RuntimeTick& tick, bool advance_pacer);
};

} // namespace tessera::app
