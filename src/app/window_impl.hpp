// SPDX-License-Identifier: MIT
//
// Private definition of WindowHost::Impl, shared by window.cpp (events, input, frame loop) and
// window_recovery.cpp (bounded device-loss recovery). Not a public header: ui/app code sees
// tessera/app/window.hpp.

#pragma once

#include "accessibility_host.hpp"
#include "frame_target.hpp"
#include "frame_time_probe.hpp"
#include "scaled_targets.hpp"
#include "tessera/app/frame_guard.hpp"
#include "tessera/app/idle_policy.hpp"
#include "tessera/app/lifecycle_events.hpp"
#include "tessera/app/lifecycle_sink.hpp"
#include "tessera/app/recovery_policy.hpp"
#include "tessera/app/system_motion.hpp"
#include "tessera/app/window.hpp"
#include "tessera/diagnostics/frame_budget.hpp"
#include "tessera/diagnostics/log.hpp"
#include "tessera/diagnostics/offscreen_pressure.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/swapchain.hpp"
#include "tessera/rendering/rhi/timestamp.hpp"
#include "tessera/runtime/device_recovery.hpp"
#include "tessera/runtime/frame_pacer.hpp"
#include "tessera/runtime/frame_time_source.hpp"
#include "tessera/runtime/heap_trim.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/runtime/steady_clock.hpp"
#include "tessera/ui/input_pump.hpp"
#include "tessera/ui/scale/render_target_extent.hpp"
#include "tessera/ui/text/caret_blink.hpp"
#include "tessera/ui/text/text_input_runtime.hpp"
#include "window_config.hpp"
#include "window_impl_constants.hpp"
#include "window_internal.hpp"
#include "window_notices.hpp"
#include "window_overlay.hpp"
#include "window_text_input_rect.hpp"
#include "window_text_input_surrounding.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <variant>

namespace tessera::app {

namespace rhi = tessera::rendering::rhi;

// The frame-slot/event-batch constants and teardown budgets live in their own private header
// (window_impl_constants.hpp), split out for the file-size budget.

struct WindowHost::Impl {
    // `group` is the shared device this window presents through (issue #228), borrowed, and must
    // outlive the host. A single-window caller never names it: the `WindowHost` constructor taking
    // only `WindowOptions` builds a private one-window group and hands it here.
    // `owner` is the public host this Impl belongs to, borrowed for the group's window list (issue
    // #180): the group holds `WindowHost*`, not `Impl*`, which is private to this directory.
    // The sheet variant from the public constructors (issue #1251): compiled freezes its `@media`
    // answers; prepared resolves against the created window and re-resolves on later crossings.
    Impl(ui::Node& root,
         std::variant<ui::style::CompiledStyleSheet, ui::style::PreparedStyleSheet> sheet,
         WindowOptions options, ui::UpdateScheduler* update_scheduler, WindowDevice& group,
         WindowHost& owner);
    ~Impl();

    // Outcome of one frame attempt; a lost device is state the run services, not a painted frame.
    // `Busy` is a slot whose GPU work has not completed yet: documented backpressure (ADR-021
    // forbids waiting on it), not a failure, so it must not consume the failure budget.
    enum class FrameResult : std::uint8_t { Presented, Skipped, Busy, DeviceLost };

    // What the run loop does after a frame attempt that painted nothing. Kept beside the recovery
    // policy because both answer "may this run keep going?" rather than "what is on screen?".
    enum class FrameRetry : std::uint8_t { Continue, Stop };

    // Charges one non-presented attempt to the right budget and decides whether the run continues.
    // A busy slot is backpressure: it is retried against `busy`, never the fault guard. Everything
    // else is a fault and is charged to `failures`.
    FrameRetry charge_frame_attempt(FrameResult outcome, FrameFailureGuard& failures,
                                    BusyRetryBudget& busy);

    void idle(double seconds);
    // Polls the lists this loop submitted under a hard budget (never a device-wide wait). A lost
    // device never completes its fences, so its generation is closed out without polling.
    void release_in_flight(double budget_seconds);
    void recreate_swapchain();
    void resize_swapchain(const hal::WindowMetrics& metrics);
    // True once when the last present left the surface at a stale size (the swapchain went out of
    // date, or was suboptimal for a window that has a different size). The caller latches a full
    // repaint after it settles the frame, or the lost frame would never be redrawn.
    void settle_stale_present() {
        if (std::exchange(present_stale_, false)) {
            host->request_full_repaint();
        }
    }
    FrameResult render_and_present(bool full_repaint);
    // Copies the swapchain's frame-pacing counters into stats(); a query, never a wait.
    void sample_frame_sync();
    // Wires the offscreen reporter to the app's logger and metrics (or the window's own logger).
    void init_offscreen_diagnostics();
    // Samples the pool after a frame was recorded: stats, metrics, the one-per-run warning.
    void observe_offscreen();
    // From the settled-scene branch: frees the pool's idle targets once unused for
    // `WindowOptions::offscreen_idle_seconds` and no frame is in flight. Single-window groups only:
    // another window's frames may still read the shared pool.
    void trim_idle_offscreen(double now_seconds);
    // Same branch: returns freed heap pages to the OS when the policy says it pays (heap_trim.hpp).
    void trim_idle_heap(double now_seconds);
    runtime::HeapTrimPolicy heap_trim_policy;
    void apply_metrics(const hal::WindowMetrics& metrics);
    WindowFrameStats run(std::uint32_t max_frames);
    // One frame from inside the OS's modal resize loop (hal::Window::set_live_frame_callback):
    // drains the queued Resize, lays out and presents. No idle, pacing or recovery: the loop that
    // owns those is parked inside the OS call that invoked this.
    void live_resize_frame();
    void live_resize_frame_body();
    bool live_retry_ = false;        // a dropped live frame (busy, throttled) retries next tick
    LiveRecreateBudget live_budget_; // swapchain recreations during a drag

    // --- the shared caches (issue #228) ------------------------------------------------------
    // These are views into `group`, never owned here. They are accessors rather than members so the
    // frame path cannot accidentally hold a stale pointer across a device generation: every read
    // goes through the group, which is the object that replaces them.
    [[nodiscard]] rendering::gpu::Batched2DRenderer* renderer() noexcept {
        return group != nullptr ? group->renderer() : nullptr;
    }
    [[nodiscard]] detail::TextStack* text() noexcept {
        return group != nullptr ? group->text() : nullptr;
    }
    [[nodiscard]] ui::paint::Batched2DSink* sink() noexcept {
        return group != nullptr ? group->sink() : nullptr;
    }
    [[nodiscard]] detail::VectorStack* vector() noexcept {
        return group != nullptr ? group->vector() : nullptr;
    }
    [[nodiscard]] rhi::Pipeline* present_pipeline() noexcept {
        return group != nullptr ? group->present_pipeline() : nullptr;
    }
    [[nodiscard]] rhi::Pipeline* lcd_pipeline() noexcept {
        return group != nullptr ? group->lcd_pipeline() : nullptr;
    }

    // --- lifecycle, pause and the single-iteration seam (window_lifecycle.cpp) ---------------
    // True while the platform reports the window as occluded/minimized, or while the app has hidden
    // it (issue #181): no frame may be acquired, painted or presented, and the frame
    // pipeline/animation runtime must not tick.
    [[nodiscard]] bool paused() const noexcept {
        return paused_ || hidden_by_app_;
    }
    // Folds one normalized platform event into the driver state. True means the window asked to
    // close (the caller ends the run).
    bool handle_window_event(const hal::WindowEvent& event);
    // Drains queued input through the pump and marks the render dirty when the scene went dirty.
    void pump_input();
    std::pair<WindowHost::FrameHook, void*> frame_hook{}; // set_frame_hook (#1225)
    void call_frame_hook(); // window.cpp: after input dispatch in every driver path
    std::pair<WindowHost::FrameTickHook, void*> frame_tick_hook{}; // #1376
    detail::WindowNotices notices;                                 // `useWindowEvent` (#1527)

    // Recomputes `paused_` from the lifecycle flags and the latest metrics; a pause -> resume edge
    // latches a full repaint so nothing on screen can be stale.
    void update_pause_state();
    // Shows or hides the platform window and re-derives the pause from what the platform resolved
    // (issue #181). A hidden window paints nothing; showing latches a full repaint.
    void set_visible(bool visible);
    [[nodiscard]] bool visible() const;
    // Honours JSX `autoFocus` (issue #226) once, after the first begin_frame() has laid the tree
    // out; a later tree keeps whatever focus the user or the app set.
    void apply_initial_auto_focus();
    // One bounded iteration shared by pump_once(): events -> input -> pause -> tick -> one frame.
    // `advance_pacer` is false when a group walk drives this window: the pacer gates ticks, not
    // windows, so the walk advances it once after every window has had its turn (issue #180).
    bool pump_once(bool advance_pacer);
    // The same iteration against a tick the caller already took. A group walk ticks the shared
    // `RuntimeLoop` ONCE and hands the result to every window: the loop's render request is
    // consumed by `tick()`, so a second window that ticked it itself would see `should_render ==
    // false` and never paint (issue #180).
    bool pump_once(const runtime::RuntimeTick& tick, bool advance_pacer);

    // --- adaptive present cap (docs/design/performance.md section 6, step 3) ------------------
    // Applies the controller's decided present cap to the pacer through the pacer's existing
    // rate-change path (FramePacer::update), which is the same mechanism a scripted refresh change
    // uses: the new interval takes effect at the next frame boundary, with no blocking wait and no
    // swapchain recreation. Called after each frame observation; a cap that did not move is a no-op
    // so the running deadline is not resynced for nothing.
    void apply_present_cap(double now_seconds);

    // --- OS appearance (issue #187, docs/specs/os-events-v1.md sections 2 and 5) ---------------
    // Re-reads the window's normalized appearance snapshot at a settings/theme event's tick
    // boundary and applies it: the reduced-motion flag reaches the animation runtime and the
    // installed scheduler, and a color-scheme change re-resolves the stylesheet so the
    // `prefers-color-scheme` / `prefers-reduced-motion` media queries follow. A settings broadcast
    // that did not move either value costs one comparison and requests no frame.
    void apply_appearance();

    // --- display capabilities (docs/specs/os-events-v1.md section 2, ADR-023 rule 4) ----------
    // Applies a `RefreshRateChanged` (or a topology change carrying a new rate): the pacer's
    // divisor base follows the display's current refresh through its normal rate-change path, so a
    // mode switch or a move onto another monitor lands at the next frame boundary with no stall and
    // no swapchain recreation. An assumption-only 60 Hz never overrides an explicit option.
    void apply_refresh_rate();
    // The display topology re-read at a topology event's tick boundary, and whether one is pending.
    // A `DisplayAdded`/`DisplayRemoved`/`DisplayChanged` says the list is stale; the loop re-reads
    // `Window::displays()` once per tick rather than per event, so a hotplug storm costs one query.
    bool display_topology_changed = false;
    std::array<hal::DisplayInfo, hal::kMaxDisplays> displays_{};
    std::array<hal::DisplayInfo, hal::kMaxDisplays> last_displays_{};
    std::uint8_t display_count_ = 0;
    // Re-reads the display list when `display_topology_changed` is set. Returns true when it moved.
    bool sync_display_topology();

    // --- adaptive render scale (docs/design/performance.md section 6.1) ----------------------
    // The per-slot offscreen targets the controller's renderScale below full quality renders into,
    // and the swapchain generation's resample capability. Both live in detail::ScaledTargets; see
    // its header for the one-target-per-slot hazard. The same pool holds the MSAA presentation
    // target (sample_count 4) when the AA policy resolved 4x (S8).
    [[nodiscard]] bool ensure_scaled_target(std::size_t frame_slot, rhi::Extent2D extent,
                                            std::uint32_t sample_count = 1);

    // The target this frame paints into. One decision covers every reason a frame does not paint
    // straight into the acquired swapchain image: an adaptive render-scale downgrade (rendered
    // smaller and resampled), a glass frame (the backdrop copy needs a readable target), the S8 4x
    // presentation (resolved and sampled), and the ADR-083 frame target (painted, then copied).
    // `target` stays null for the direct path; the caller fills it with the acquired image. Nullopt
    // means the frame cannot be painted this attempt (a 4x allocation failed): the caller reports
    // a skipped frame before acquiring an image instead of starting a mismatched pass.
    struct PaintTarget {
        rhi::RenderTarget* target = nullptr;
        rhi::RenderTargetDesc desc;
        bool offscreen = false;
        bool msaa = false;
        bool scaled = false;
        bool composite = false; // painted into frame_target, then copied into the image (ADR-083)
    };
    [[nodiscard]] std::optional<PaintTarget>
    prepare_paint_target(std::size_t frame_slot, const rhi::Extent2D& presented,
                         const ui::scale::AdaptiveTargetExtent& adaptive, bool partial_candidate);

    // --- GPU frame-time signal (docs/design/performance.md section 6.1) ----------------------
    // The device probe's answer, the pending interval of a completed submission and the selection
    // rule all live in detail::FrameTimeProbe; see its header.
    detail::FrameTimeProbe frame_time;
    // Selects the frame-time source, records it in stats, and feeds the host. `cpu_frame_time_ms`
    // is the frame's CPU cost through present, which stays the fallback.
    runtime::FrameTimeSample observe_frame_time(double cpu_frame_time_ms);

    // --- diagnostics overlay (issue #1024, window_overlay.cpp) --------------------------------
    // `diagnosticsOverlay`: the meter reads the same frame cost the adaptive controller gets, and
    // `draw_diagnostics_overlay` paints the panel after the scene, before the renderer ends.
    FrameRateMeter overlay_meter;
    // Frame-budget metrics (Phase 1, audit section 2): publishes `frame.time_us` /
    // `frame.budget_us` / `frame.budget_overruns` on the app's metrics registry, one `record` per
    // presented frame from `observe_frame_time`, beside the overlay meter that reads the same
    // cost. Null until the app supplied a registry (`WindowOptions::metrics`); a window with none
    // registers nothing and pays one null test per presented frame. Borrowed registry: the app
    // owns it and it must outlive this host.
    std::optional<diagnostics::FrameBudgetRecorder> frame_budget;
    std::size_t overlay_scissors = 0;
    void draw_diagnostics_overlay(bool full_repaint);

    // --- host-owned caret blink (window_lifecycle.cpp) --------------------------------------
    // The clock the caret ticks against: the borrowed WindowOptions::clock when set (tests inject a
    // ManualClock), else the HAL monotonic clock. Rendering dt/pacing never use this.
    [[nodiscard]] double caret_now_seconds() const {
        const runtime::Clock* source = options.clock;
        return source != nullptr ? source->now_seconds() : runtime::SteadyClock{}.now_seconds();
    }
    void tick_caret(); // once per iteration, after the pause guard, before the frame decision
    // Pushes the blink result into `caret_target` (a no-op without one). Called from every path
    // that can change the blink state, including the inactive one: a field that just lost focus
    // must stop painting a caret, and the decoration is the only thing paint reads.
    void sync_caret_target();
    void refresh_caret_target();             // re-points `caret_target` at the app's field (#1273)
    void call_frame_tick_hook(double now_s); // the per-frame behavior deadline hook (#1376)
    // Focus/editability/selection policy input; false stops ticking and requests nothing.
    void set_caret_active(bool active);

    // --- device-loss recovery (window_recovery.cpp) -----------------------------------------
    // Creates the swapchain, 2D pipeline, renderer, text stack and sink on `device` at the window's
    // current metrics; false (never a throw) when the backend refuses the request.
    bool create_presentation();
    // Releases every presentation object of the current device generation. It never waits
    // device-wide: the backend's own teardown owns that wait and its generation guards make this
    // safe after a loss.
    void release_presentation();
    // release_presentation() then create_presentation(): nothing of the old generation is reused.
    bool recreate_presentation();
    // Replaces the backend device object, because a loss's in-place recover() is one-shot. The
    // platform window (and its surface handle) stays valid; the host recreates against it.
    bool replace_device();
    // Services one blocked/failed/recovered runtime tick. False means the run must stop.
    bool service_device_loss(const runtime::RuntimeTick& tick, RecoveryPolicy& policy,
                             FrameFailureGuard& failures);
    bool service_recovery(RecoveryPolicy& policy, FrameFailureGuard& failures);

    // --- full-screen (window-chrome-v1.md section 13, issue #232) ----------------------------
    // Requests the mode from the platform and reports the unsupported path once. The platform
    // restores its own pre-full-screen bounds, so nothing here caches a rectangle.
    void set_fullscreen(bool fullscreen);
    [[nodiscard]] bool fullscreen() const;
    [[nodiscard]] bool fullscreen_supported() const;
    // Reports the unsupported platform once, so a button that stays clicked cannot spam the log.
    bool fullscreen_unsupported_reported = false;

    // --- window chrome (window-chrome-v1.md sections 5 and 8.1; chrome_wire.cpp) --------------
    // P1: decide the title bar, defer show() until the record is applied and the bar mounted.
    void configure_chrome_desc(hal::WindowDesc& desc);
    void mount_chrome(const hal::WindowMetrics& metrics);
    void publish_chrome_regions(const hal::WindowMetrics& metrics) const;
    TitleBarMode effective_title_bar = TitleBarMode::System;
    bool chrome_show_deferred = false;

    // --- display-aware anti-aliasing (docs/design/display-aware-rendering.md section 6) ---------
    // Resolves the policy from `metrics` and the renderer inputs and applies it to the text
    // renderer; creation and a metrics change call it. A hinting change releases every atlas page,
    // so it must run between frames, like set_render_scale(). The sample count is NOT changed here:
    // a change that would move it takes effect at the next create_presentation.
    void apply_aa_policy(const hal::WindowMetrics& metrics);
    // Lands a finished off-thread glyph scale step (issue #993); see window_aa.cpp.
    void tick_text_scale();
    // Composes the frame's CSS -> target transform (device scale x adaptive factor) and applies it
    // to the batched renderer after begin() reset it to 1:1; a no-op when both factors are 1.0.
    [[nodiscard]] ui::scale::ContentScale
    apply_frame_transform(rendering::gpu::Batched2DRenderer& batched,
                          const ui::scale::AdaptiveTargetExtent& adaptive) const;
    // The renderer inputs, mapped once when the presentation (and its renderer config) is created.
    WindowAaOptions aa_options;
    // The resolved policy and the device scale it was resolved from. Plain data: a display fact is
    // read only by apply_aa_policy(), never on the frame path.
    ui::scale::AaPolicy aa_policy = ui::scale::golden_aa_policy();
    float device_scale = 1.0f;

    // --- pointer shape (window-chrome-v1.md section 8.5, issue #191) -------------------------
    // Maps the deepest hovered node's CSS cursor onto `CursorShape` and requests it only when it
    // differs from `last_cursor`; it runs right after input is pumped, so a static hover makes no
    // platform call. Never blocks, never throws.
    void sync_cursor();
    // The shape last requested (`Default` = platform arrow).
    hal::CursorShape last_cursor = hal::CursorShape::Default;
    // One-shot unsupported-platform report, like `fullscreen_unsupported_reported`.
    bool cursor_unsupported_reported = false;

    // --- IME anchor (issue #1053, follow-up of #55) --------------------------------------------
    // Publishes the focused text field's caret rect through `hal::Window::set_text_input_rect`,
    // only on caret, text or bounds change (window_text_input_rect.hpp); runs like sync_cursor.
    void sync_text_input_rect();
    detail::TextInputRectState text_input_rect_state;
    // Surrounding text and purpose for the input method (#1130), on change only.
    detail::TextInputSurroundingState text_input_surrounding_state;

    // --- accessibility host wiring (issue #185/#186, accessibility-v1.md section 12.3) -------
    // Owns the one accessibility controller: the UIA root provider on Windows, the AT-SPI
    // session on Linux, the dirty-driven snapshot publication and the tick-boundary action drain.
    // The implementation lives in window_accessibility.cpp so this driver's translation unit only
    // constructs, ticks and tears it down.
    void start_accessibility();
    // Called at the frame seam (`frame` is the host frame's tick) and on the settled-window path
    // (`frame` null). Style/layout work is a semantics change, so it marks the controller dirty
    // before the dirty-only tick.
    void tick_accessibility(const ui::frame::FrameTick* frame = nullptr);
    // Dispatches one `TextChange` carrying `text` into `target` (the accessibility `SetValue`
    // path).
    void dispatch_text_value(ui::Node& target, std::string_view text);
    void apply_accessibility_action(const AccessibilityAction& action);

    ui::Node& root;
    // The sheet as handed over (issue #1251): frozen when compiled, re-resolvable when prepared.
    std::variant<ui::style::CompiledStyleSheet, ui::style::PreparedStyleSheet> sheet;
    WindowOptions options;
    ui::UpdateScheduler* scheduler = nullptr;
    bool available = false;

    // The shared device, caches and loop (issue #228). Borrowed: the group outlives every host that
    // presents through it. `device`/`loop`/`pacer`/`recovery` below are views into it, kept as
    // members so the frame path reads them without a second indirection.
    WindowDevice* group = nullptr;
    // The queue `attach_completions` installed. Its wake points at the group's wake source, so a
    // detach has to clear that too, or a later post fires into a freed source.
    runtime::CompletionQueue* attached_completions = nullptr;
    // The public host this Impl belongs to (issue #180). Borrowed and never null: the group's
    // window list holds it, so a walk drives the host rather than this private type.
    WindowHost* owner = nullptr;
    // A private one-window group, owned only when this host was constructed without one. Declared
    // before the views so it is destroyed after them.
    std::unique_ptr<WindowDevice> owned_group;

    std::unique_ptr<hal::Window> window;
    // Views into `group`. Never owned here: a window must not destroy the device its siblings use.
    rhi::Device* device = nullptr;
    runtime::RuntimeLoop* loop = nullptr;
    runtime::FramePacer* pacer = nullptr;
    runtime::DeviceRecoveryController* recovery = nullptr;
    // The swapchain is per window: it is bound to this window's surface.
    std::unique_ptr<rhi::Swapchain> swapchain;
    // Adaptive render-scale targets (performance.md 6.1): allocated only while the controller is
    // below full quality, at the decided extent; the slot gate (kFramesInFlight) proves one free.
    detail::ScaledTargets scaled_targets;
    detail::FrameTarget frame_target; // runtime.frameTarget (ADR-083): see frame_target.hpp
    // True when the platform window presents a translucent client area (glass-v1.md section 6), so
    // every frame clears to transparent black instead of the app window background.
    bool translucent_presentation = false;
    // True once the glass-v1.md section 6 fallback was reported (once per run, not per swapchain).
    bool alpha_fallback_reported = false;
    // The sample count this window's presentation stack was created with: 1 (default) or 4. It is
    // the group's value, read here because the offscreen frame target is per window.
    std::uint32_t presentation_sample_count_ = 1;
    // The cap the pacer is currently applying (0 = uncapped). Starts at the configured `maxFps`,
    // which is what the pacer was constructed with, so the first observation only calls update()
    // when the controller actually moved the cap.
    double applied_present_cap_hz = 0.0;
    std::unique_ptr<AppHost> host;
    // The process clipboard the host's default text context menu (issue #1327) reads and writes
    // through. Declared right after `host` so it outlives the menu that borrows it: destruction
    // runs in reverse order, so `host` dies first and drops the menu before the clipboard goes.
    std::unique_ptr<hal::Clipboard> clipboard;
    // Last OS reduced-motion value pushed to `host`; a SystemSettingsChanged event re-queries it.
    MotionPreference motion;
    // The window's one accessibility controller (issue #185/#186). Declared AFTER `window` and
    // `host` on purpose: members are destroyed in reverse declaration order, so this is destroyed
    // first - it uninstalls the UIA root and joins the bridge/session while the platform window
    // (and its native handle) is still valid, and before the AppHost whose style provider its
    // snapshot source borrows. `~Impl` also stops it explicitly on the same ordering.
    std::unique_ptr<AccessibilityHost> accessibility;

    ui::InputPump pump;
    bool auto_focus_applied = false;
    WindowFrameStats stats;
    // Present timestamps of the current run(); storage is reserved at construction.
    PresentRecorder present_times;
    // The offscreen pool's observable fallback (window_offscreen.cpp). The window's own stderr
    // logger backs it when the app supplied none.
    diagnostics::FileLogSink stderr_sink{stderr};
    diagnostics::Logger own_logger;
    diagnostics::OffscreenPressureReporter offscreen_pressure;
    double offscreen_last_use_seconds = 0.0;
    // Which lifecycle states pause, mapped once from WindowOptions::runtime (window_config.hpp).
    // Focus/blur is not in this policy, so it can never contribute.
    WindowPausePolicy pause_policy;
    // The window's one caret blink (500/500 ms defaults), host-owned so every driver path - run(),
    // pump_once(), pause - sees the same state. Starts inactive: no field owns focus until the app
    // calls set_caret_active(true), so a fresh window requests nothing for the caret.
    ui::text::CaretBlink caret;
    // The text runtime whose decoration carries the caret, when the app installed one through
    // `WindowOptions::caret_blink_target`. Borrowed: the app owns it and must clear the option
    // before the runtime dies. Null leaves the blink purely internal, which is what every desktop
    // caller keeps.
    ui::text::TextInputRuntime* caret_target = nullptr;
    std::array<std::unique_ptr<rhi::CommandList>, detail::kFramesInFlight> in_flight;
    std::size_t slot = 0;

    // Pause state: `lifecycle_paused_` comes from the platform's Minimized/Occluded events (cleared
    // by Restored), `metrics_paused_` from the latest hal::WindowMetrics (occluded || minimized),
    // and `paused_` is their union. Focus/blur never contributes (a visible background window
    // keeps painting). A true->false edge is the resume that requests a full repaint.
    bool lifecycle_paused_ = false;
    bool metrics_paused_ = false;
    // The client area has no pixels (a window sized to nothing that is not minimized): pauses
    // regardless of the pause policy, because a zero extent is never a frame.
    bool zero_area_ = false;
    bool paused_ = false;
    bool present_stale_ = false;
    // Set by `set_visible(false)` and cleared by `set_visible(true)` (issue #181). It is
    // deliberately separate from `paused_`: `paused_` is the platform's occlusion/minimize report,
    // which a `pauseWhenOccluded=false` config can override, while this is the app's own decision
    // that the window is not on screen at all - the tray app's steady state. A window created with
    // `WindowOptions::visible = false` is *not* hidden by the app: that is the offscreen/CI
    // pattern, which paints into a window the user never sees, and it must keep presenting.
    bool hidden_by_app_ = false;
    // Last frame time shared by run() and pump_once(), so a resume gets a normal dt instead of the
    // whole pause duration (and paused iterations refresh it).
    double last_tick_seconds_ = 0.0;

    // The lifecycle seam (ADR-050 section 1 rule 1). Layer 0 forwards the transitions it already
    // folds into the pause state above; the layer above owns what an app state is. Borrowed, may be
    // null (a hand-written main with no app framework, ADR-050 section 1 rule 5), and never
    // constructed here: this driver does not know the type.
    LifecycleSink* lifecycle_sink = nullptr;
    // Forwards one event, in poll order, to the sink (which must not throw into the event fold).
    void forward_lifecycle(const hal::WindowEvent& event) const;
    // The snapshot's half of the pause machine (`apply_metrics` calls it): folds occlusion and
    // minimization into `metrics_paused_`, updates the union, forwards the transitions the layer
    // above needs, and marks the accessibility tree. The presentation half - swapchain resize,
    // relayout, window metrics - stays in window.cpp, which owns those objects.
    void apply_metrics_lifecycle(const hal::WindowMetrics& metrics);
    // Forwards the lifecycle transitions a metrics snapshot implies (occluded/minimized/focused
    // moving), so a platform that reports the lifecycle through the snapshot reaches the layer
    // above exactly like one that sends events: `apply_metrics` calls it once per snapshot, and
    // only the flags that actually changed produce a forwarded event.
    void forward_metrics_lifecycle(const hal::WindowMetrics& metrics);
    // Records the baselines from the window the platform created, so its first snapshot is not
    // reported as a transition (window_lifecycle_seam.cpp).
    void seed_lifecycle_baseline(const hal::WindowMetrics& metrics);
    // What the last snapshot told the seam, so a snapshot that moved nothing forwards nothing.
    // Seeded by `seed_lifecycle_baseline` from the window's creation metrics.
    LifecycleBaseline lifecycle_baseline{};
};

} // namespace tessera::app
