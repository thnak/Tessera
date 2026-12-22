// SPDX-License-Identifier: MIT
//
// `WindowDevice`: the one GPU device, cache set and runtime loop an app's windows share (issue
// #228, ADR-050 answer 3); ownership table and reasoning in docs/design/multi-window.md.
//
// **Why this type exists.** Before it, each `WindowHost` built its own device, loop, pacer and
// per-device caches: two windows meant two devices, two glyph atlases and two pipeline sets, and
// `run()` blocked per window. **What lives here**: an object created against the *device* or the
// *swapchain format* is shared (renderer, text stack, pipelines); one created against a *surface*
// or *scene* stays in `WindowHost` (swapchain, `AppHost`, input pump, accessibility). **The one
// number this changes**: the renderer's frame ring holds `frames_in_flight * window_count` frames
// (`renderer_frames_in_flight()`). **Threading.** Everything here runs on the UI thread; nothing
// waits, sleeps, joins or detaches (ADR-021).

#pragma once

#include "tessera/app/activity_guard.hpp"
#include "tessera/appfw/service_context.hpp"
#include "tessera/appfw/timer_host.hpp"
#include "tessera/hal/event_source.hpp"
#include "tessera/hal/loop_client.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/rendering/gpu/batched2d_renderer.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/runtime/async.hpp"
#include "tessera/runtime/config.hpp"
#include "tessera/runtime/device_recovery.hpp"
#include "tessera/runtime/frame_pacer.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/runtime/steady_clock.hpp"
#include "tessera/runtime/timer_queue.hpp"
#include "tessera/ui/paint/batched2d_sink.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace tessera::diagnostics {
class Logger;
class MetricsRegistry;
class TraceRecorder;
class UiThreadWatchdog;
} // namespace tessera::diagnostics

namespace tessera::app {

namespace rhi = tessera::rendering::rhi;

// Forward-declared: `WindowOptions` lives in window.hpp, which includes this header. The two
// functions that take it are defined in the .cpp, so the incomplete type is enough here.
struct WindowOptions;
struct WindowDeviceOptions;
// The windows this device drives (issue #180). `WindowHost` is declared in window.hpp, which
// includes this header, so the list holds pointers to the incomplete type and only the .cpp that
// drives them needs the definition.
class WindowHost;

namespace detail {
class TextStack;
class VectorStack;
class ImageStack;
struct WindowAsyncEffects;
class PipelineCacheService;
} // namespace detail
} // namespace tessera::app

namespace tessera::appfw {
class AsyncEffectHost;
class NetImageHost;
} // namespace tessera::appfw

namespace tessera::hal {
class Platform;
} // namespace tessera::hal

namespace tessera::ui::paint {
class RemoteImageSource;
} // namespace tessera::ui::paint

namespace tessera::app {

// What a shared `WindowDevice` is created with (issue #228, docs/design/multi-window.md). It is the
// subset of `WindowOptions` that describes the *device* rather than a window: the validation layer,
// the presentation family, and the font the shared text stack loads. Everything else - title, size,
// vsync, the runtime config, the scene - is per window and stays in `WindowOptions`.
//
// A single-window app never names this type: the `WindowHost` constructor that takes only
// `WindowOptions` builds a private one-window group from the matching fields, which is exactly the
// pre-refactor behaviour.
struct WindowDeviceOptions {
    // Creates the backend device with the Khronos validation layer (and synchronization validation)
    // enabled. Off in production; GPU tests turn it on to prove a frame run is validation-clean.
    bool validation = false;
    // The presentation family the device builds surfaces for. `Auto` keeps the environment-based
    // resolution, which is what a caller with no window yet wants.
    rhi::SurfacePlatform surface = rhi::SurfacePlatform::Auto;
    // The shared text stack's font. Empty means the window's own `font_path`: a one-window group
    // passes it per window; a multi-window group names it once so every window shares the face.
    std::string font_path;
    // More faces of the same family (a bold file): picked per run by CSS `font-weight` from the
    // weight each file declares. Same "empty means the window's own" rule as `font_path`.
    std::vector<std::string> extra_font_paths;
    // The RHI backend. `Vulkan` is production; `Null` records commands instead of presenting and
    // needs no surface (a null-backend group still creates a real platform window for lifecycle,
    // input and metrics coverage).
    rhi::Backend backend = rhi::Backend::Vulkan;
    // Network images (#1300, docs/design/network-images.md section 7): the device installs a lazy
    // `appfw::NetImageHost` as the UI thread's `RemoteImageSource` when none is installed; true
    // builds transport/cache only for the first image, false leaves the source to the app.
    bool network_images = true;
    // Borrowed diagnostics collaborators for activity, async effects and the watchdog; all may be
    // null. A caller-provided group keeps its own pointers and stall threshold.
    diagnostics::Logger* logger = nullptr;
    diagnostics::MetricsRegistry* metrics = nullptr;
    diagnostics::TraceRecorder* trace = nullptr;
    // UI-thread watchdog stall threshold in seconds; non-finite/non-positive uses the 0.5 s
    // default.
    double ui_stall_threshold_seconds = 0.5;
    // Names the app's directory under the platform cache base (`platform_cache_root`). The
    // single-window `WindowHost` passes its title.
    std::string app_name;
    // Overrides the cache directory. Empty means `platform_cache_root(app_name)`, and memory only
    // when the platform has no cache base.
    std::string image_cache_directory;
};

// How many windows one `WindowDevice` may serve. It bounds the renderer's frame ring
// (`kFramesInFlight * max_windows`) and the recovery fan-out, so it is a real capacity rather than
// a hint. Four covers the desktop cases V1 names (a main window plus a detached panel, a dialog and
// a preview) without sizing the ring for a number nobody uses.
inline constexpr std::size_t kMaxWindowsPerDevice = 4;

// Two frames in flight per window: the render path never waits on the GPU, it skips a slot that is
// still busy and retries on the next tick (docs/design/window-resize.md section 0).
inline constexpr std::size_t kFramesInFlightPerWindow = 2;

// The shared device, its per-device caches and the app's one runtime loop.
//
// Construction creates the device and the loop; the caches are created lazily by
// `ensure_presentation(format)`, because a pipeline is created against a swapchain format and no
// window exists yet at construction time. The first window to present establishes the format; every
// later window in the group must present through the same format, which is what makes one pipeline
// set correct for all of them.
class WindowDevice final : public tessera::hal::LoopClient {
public:
    // `validation` turns the Khronos validation layer on for this device (a GPU test reads the
    // backend's validation_message_count() to assert a run was clean). `surface` chooses the
    // presentation family; `Auto` keeps the environment-based resolution.
    explicit WindowDevice(const WindowDeviceOptions& options = {});
    ~WindowDevice();

    WindowDevice(const WindowDevice&) = delete;
    WindowDevice& operator=(const WindowDevice&) = delete;
    WindowDevice(WindowDevice&&) = delete;
    WindowDevice& operator=(WindowDevice&&) = delete;

    // False when the machine has no usable device. A host created against an unavailable group
    // reports `available() == false` and presents nothing, exactly as a single-window host did.
    [[nodiscard]] bool available() const noexcept {
        return device_ != nullptr;
    }
    // The group's UI-thread watchdog (diagnostics and test seam); never null.
    [[nodiscard]] diagnostics::UiThreadWatchdog* ui_thread_watchdog() noexcept;

    // The process platform this group owns (ADR-142): the one OS connection its windows share.
    [[nodiscard]] hal::Platform* platform() noexcept {
        return platform_.get();
    }

    [[nodiscard]] rhi::Device& device() {
        return *device_;
    }
    [[nodiscard]] rhi::Device* device_or_null() noexcept {
        return device_.get();
    }
    [[nodiscard]] runtime::RuntimeLoop& loop() noexcept {
        return *loop_;
    }
    [[nodiscard]] runtime::FramePacer& pacer() noexcept {
        return pacer_;
    }
    [[nodiscard]] runtime::DeviceRecoveryController* recovery() noexcept {
        return recovery_.get();
    }

    // The group's activity registry (app/activity_guard.hpp, appfw-vs-gpui section 9 item 4):
    // the one table every window in the group parks against. A capture/compute/export path
    // acquires an `ActivityGuard` for its span ("do not suspend while this runs"); while any
    // guard is held, `next_wait_seconds()` and the per-window park in `window_run.cpp` shorten
    // to the activity poll (`kActivityPollSeconds`) instead of the full idle clamp, so the
    // suspend is deferred and the held work is re-checked promptly. Borrowed reference: the
    // registry is the group's own member and dies with it, detaching live guards on the way.
    [[nodiscard]] ActivityRegistry& activity_registry() noexcept {
        return activity_registry_;
    }
    [[nodiscard]] const ActivityRegistry& activity_registry() const noexcept {
        return activity_registry_;
    }

    // The built-in services of the group (ADR-104 follow-up 3, issues #1611 and #1524):
    // `TimerHost` (`tessera.timers`) and `AsyncEffectHost` (`tessera.async_effects`), on this
    // group's clock, timer queue and completion queue. Frozen, so a root component can
    // `mount(services())` directly, or an app passes it as the parent of its own scope.
    // `WindowHost::services()` puts a surface-paused TimerHost in front; this host has no gate.
    [[nodiscard]] const appfw::ServiceContext& services() const noexcept {
        return services_;
    }
    [[nodiscard]] appfw::TimerHost& timer_host() noexcept {
        return timer_host_;
    }
    // Issue #1524: the group's async effect host; a failure goes to the diagnostics logger
    // (category Async) and the `async.effect.failures` counter unless a sink is installed.
    [[nodiscard]] appfw::AsyncEffectHost& async_effect_host() noexcept;
    // Drains the group's own async completion queue when a host attached another queue to the
    // loop (`WindowHost::attach_completions`); a no-op when the loop already drains it.
    void pump_async_completions();
    // ADR-145 (#1860): the pipeline pre-warm pump after `presented` frames. The group's own loops
    // call it; a single window driven by `WindowHost::pump_once()` calls it too, or its pre-warm
    // never starts.
    void service_pipeline_cache(std::size_t presented);

    // Installs the cross-thread wake a parked run joins (issue #842). Passing the group's
    // `CompletionQueue` installs a wake fired once per empty -> non-empty edge, so a worker's post
    // ends the park instead of waiting out the clamp. The queue is borrowed and must outlive this
    // device; nullptr clears. Every window in the group joins the same wake, including windows
    // registered after this call. Must be called from the thread that runs the windows.
    void set_completion_wake(runtime::CompletionQueue* completions);

    // The renderer's frame ring depth for this group: `kFramesInFlightPerWindow * max_windows`.
    [[nodiscard]] static constexpr std::uint32_t renderer_frames_in_flight() noexcept {
        return static_cast<std::uint32_t>(kFramesInFlightPerWindow * kMaxWindowsPerDevice);
    }

    // Creates the per-device caches for `format` if they do not exist yet, and returns false when
    // the backend refuses any of them. Idempotent for the same format; a different format is a
    // contract violation (two windows in one group must present through one format) and returns
    // false rather than silently rebuilding the pipelines under the first window.
    [[nodiscard]] bool ensure_presentation(rhi::TextureFormat format, const WindowOptions& options);

    // Releases every per-device cache. Called before the device is replaced on a loss, and at
    // teardown. The swapchains belong to the windows and are released by them.
    void release_presentation();

    // Replaces the device object after a loss whose in-place `recover()` is spent. The caches are
    // released first; every window then recreates its own presentation against the new device.
    [[nodiscard]] bool replace_device(const WindowDeviceOptions& options);

    // --- the shared caches, valid between ensure_presentation and release_presentation ---------

    [[nodiscard]] rendering::gpu::Batched2DRenderer* renderer() noexcept {
        return renderer_.get();
    }
    [[nodiscard]] detail::TextStack* text() noexcept {
        return text_.get();
    }
    [[nodiscard]] ui::paint::Batched2DSink* sink() noexcept {
        return sink_.get();
    }
    // The shared SVG stack, or null when the app named no vector assets (or the build has no SVG
    // backend). The sink's vector draws are no-ops then.
    [[nodiscard]] detail::VectorStack* vector() noexcept {
        return vector_.get();
    }
    // The shared raster-image stack, or null when the app named no `assets.images` (or the device
    // could not create the cache). The sink's image draws are no-ops then (#1299).
    [[nodiscard]] detail::ImageStack* image() noexcept {
        return image_.get();
    }
    [[nodiscard]] rhi::Pipeline* pipeline() noexcept {
        return pipeline_.get();
    }
    [[nodiscard]] rhi::Pipeline* present_pipeline() noexcept {
        return present_pipeline_.get();
    }
    [[nodiscard]] rhi::Pipeline* lcd_pipeline() noexcept {
        return lcd_pipeline_.get();
    }
    // Gives the renderer its NV12 program (RHI 1.37, #1302). Created on the first call, so a window
    // without video pays nothing; repeat it after a device loss. False when the device cannot
    // sample NV12 or has no presentation yet.
    [[nodiscard]] bool ensure_nv12_pipeline();
    // The optional view-transition SDF composite pipeline (issue #1810, RHI 1.27 second sampled
    // set); null when the device cannot create it, in which case circle-reveal degrades to a
    // cross-fade at the host. ADR-145: this is one of the pipelines pre-warmed after the first
    // frame, so it is also null until then.
    [[nodiscard]] rhi::Pipeline* view_transition_pipeline() noexcept;
    [[nodiscard]] rhi::Pipeline* shared_element_pipeline() noexcept; // the same rules (ADR-139)
    [[nodiscard]] rhi::Texture* white() noexcept {
        return white_.get();
    }
    [[nodiscard]] rhi::TextureFormat format() const noexcept {
        return format_;
    }
    [[nodiscard]] bool has_presentation() const noexcept {
        return renderer_ != nullptr;
    }

    // The sample count the shared presentation stack was built with (1 or 4). Every window in the
    // group presents through the same pipelines, so they must all agree on it.
    [[nodiscard]] std::uint32_t presentation_sample_count() const noexcept {
        return presentation_sample_count_;
    }
    void set_presentation_sample_count(std::uint32_t count) noexcept {
        presentation_sample_count_ = count;
    }

    // How many windows are currently attached. A host attaches in its constructor and detaches in
    // its destructor; the count is what a teardown uses to decide whether the caches are still
    // needed.
    [[nodiscard]] std::size_t window_count() const noexcept {
        return window_count_;
    }
    void attach_window() noexcept {
        ++window_count_;
    }
    void detach_window() noexcept {
        if (window_count_ > 0) {
            --window_count_;
        }
    }

    // --- the window list (issue #180) ---------------------------------------------------------
    // The windows this device drives, in attach order. A host registers itself in its constructor
    // and unregisters in its destructor, so the list is exactly the live set.
    //
    // The list is what makes one loop drive N windows: `pump_once()` walks it and gives each window
    // one bounded iteration, so a caller that owns several windows does not have to interleave them
    // by hand (and cannot forget one). It is a fixed array, so registration never allocates.
    //
    // A window that is not `available()` (no platform window, no presentation) is skipped by the
    // walk rather than reported as a failure: a group may hold a window that failed to build while
    // its siblings present.
    bool register_window(WindowHost& window) noexcept;
    bool unregister_window(WindowHost& window) noexcept;
    [[nodiscard]] std::span<WindowHost* const> windows() const noexcept {
        return std::span<WindowHost* const>(windows_.get(), window_list_size_);
    }
    [[nodiscard]] std::size_t window_list_size() const noexcept {
        return window_list_size_;
    }

    // One bounded iteration of every registered window: each one pumps its events and input,
    // honours its own pause, and paints at most one frame. Returns how many windows presented.
    //
    // This is the multi-window form of `WindowHost::pump_once()`: the caller decides when the next
    // iteration happens, and the loop never parks, retries or services a lost device (that stays
    // `WindowHost::run()`'s job). A window whose iteration presented nothing does not stop its
    // siblings - which is the whole point of driving them from one place.
    //
    // With **no** window registered it still ticks the shared loop and returns 0. That is the tray
    // app's steady state (issue #181): the app is running, its services and timers are alive, and
    // nothing is painted because there is nothing to paint.
    std::size_t pump_windows_once();

    // --- the group loop (issue #181) -----------------------------------------------------------
    // Seconds the caller may park before the next iteration is due: the nearer of the pacer's
    // present deadline and the next timer. When neither schedules anything it is unbounded
    // (`kNoDeadline`) if the platform supports an infinite wait, else `kMaxIdleWaitSeconds`.
    // Never negative, so a caller cannot sleep past a deadline.
    //
    // This is what makes a window-less app possible. Before it, the only loop was
    // `WindowHost::run()`, which parks on *its own* window's event wait - so an app with no window
    // had no loop at all and a tray app could only spin. The query is the whole fix: with no window
    // to wait on, the group still knows when it next has work.
    //
    // Not `const`: `FramePacer::ready()` is the query that resolves the deadline, and it is the
    // same call `run()` makes. It neither presents nor advances the pacer.
    [[nodiscard]] double next_wait_seconds();

    // --- host-driven group loop (issue #1852) --------------------------------------------------
    // One iteration for an app-owned loop: pump the platform for at most `timeout_seconds`, never
    // past `next_wait_seconds()`, then one `pump_windows_once()`. The group form of
    // `WindowHost::run_once()`; refused while a blocking run owns the platform.
    bool run_once(double timeout_seconds = 0.0);
    bool pump(); // run_once(0.0): the wake handle fired, do your work
    // The platform's fd/OS handle for the app loop's wait set; copy it (valid while the group
    // lives). Headless/manual platforms have none (`{-1, nullptr}`); join their wake instead.
    [[nodiscard]] hal::WakeHandle wake_handle() const;

    // `LoopClient` seam (ADR-142): the platform drives this device as the one app client.
    bool tick() override;
    [[nodiscard]] double next_deadline_seconds() override;

    // One iteration of the group loop: pump every window, then park for `next_wait_seconds()`.
    //
    // `max_frames > 0` bounds the run by presented frames (the CI path). With `max_frames == 0` it
    // runs until `request_stop()`, which is what a tray app wants: it starts with no window, parks,
    // and paints once activation registers one.
    //
    // A bounded run on a group with no window returns immediately with `presented == 0` rather than
    // parking forever: a caller that asked for frames learns there is nothing to paint.
    struct RunStats {
        std::size_t iterations = 0;
        std::size_t presented = 0;
        std::size_t idle_waits = 0;
        // True when `request_stop()` ended the run (as opposed to the frame budget).
        bool stopped = false;
    };
    RunStats run_windows(std::uint32_t max_frames = 0);

    // Group loop for a `WindowHost::run()`: drives the registered windows through the platform
    // until the target host's run finishes (closed, stalled, frame budget met).
    RunStats run_host(WindowHost& target, std::uint32_t max_frames = 0);

    // Ends a `run_windows()` call at its next iteration boundary. Safe to call from a lifecycle
    // sink, a timer callback or a tray activation, which is the only way a window-less run can end:
    // there is no window whose close would stop it.
    //
    // The request is *consumed* by the run that observes it, so a second run is not stopped by the
    // first one's request - the same re-entrancy rule `run()` follows.
    void request_stop() noexcept {
        stop_requested_ = true;
    }
    [[nodiscard]] bool stop_requested() const noexcept {
        return stop_requested_;
    }

    // The network-image host this device installed, or null (`network_images` off, another source
    // already installed, or no device). It is built lazily; see `appfw::NetImageHost::started()`.
    [[nodiscard]] appfw::NetImageHost* network_images() noexcept {
        return network_images_.get();
    }

private:
    // The group's process platform (ADR-142): owns the OS connection, loop and wake. Declared
    // first so services that take it (TimerHost) can borrow it during construction.
    std::unique_ptr<hal::Platform> platform_;
    std::unique_ptr<rhi::Device> device_;
    // The loop's timer wake source (ADR-050 section 5 item 2): a host schedules a one-shot for the
    // end of a scrollbar hold instead of ticking a frame per tick. Declared before the loop, which
    // borrows it, so it is destroyed after it.
    runtime::TimerQueue timers_;
    std::unique_ptr<runtime::RuntimeLoop> loop_;
    runtime::FramePacer pacer_;
    std::unique_ptr<runtime::DeviceRecoveryController> recovery_;
    runtime::SteadyClock clock_;
    std::unique_ptr<diagnostics::UiThreadWatchdog> ui_watchdog_;
    // The group's activity table (app/activity_guard.hpp), declared before the loop whose park it
    // shortens. Guards still held when the group dies detach through the shared core, so they
    // never outlive this unsafely.
    ActivityRegistry activity_registry_;
    // Issue #1611: borrows `clock_` and `timers_`, so it is declared after both; `services_`
    // holds a pointer to it, so it is declared after it. The platform precedes them (ADR-142).
    appfw::TimerHost timer_host_;
    std::unique_ptr<detail::WindowAsyncEffects> async_;
    appfw::ServiceContext services_{4};
    enum class RunMode : std::uint8_t { None, Group, Host };
    RunMode run_mode_ = RunMode::None;
    WindowHost* run_target_ = nullptr;
    std::uint32_t run_max_frames_ = 0;
    RunStats run_stats_{};
    bool run_wait_armed_ = false;
    bool run_first_tick_ = false;

    // The shared caches. Declaration order is dependency order: the sink borrows the renderer and
    // the text renderer, and the renderer borrows the pipeline and the white texture, so they are
    // destroyed in the reverse order `release_presentation` spells out.
    std::unique_ptr<rhi::Pipeline> pipeline_;
    std::unique_ptr<rhi::Pipeline> present_pipeline_;
    std::unique_ptr<rhi::Pipeline> lcd_pipeline_;
    std::unique_ptr<rhi::Pipeline> nv12_pipeline_;
    std::unique_ptr<rhi::Pipeline> glass_blur_pipeline_;
    std::unique_ptr<rhi::Pipeline> glass_composite_pipeline_;
    std::unique_ptr<detail::PipelineCacheService> pipeline_cache_; // ADR-145 (#1860)
    std::unique_ptr<rhi::Texture> white_;
    std::unique_ptr<rendering::gpu::Batched2DRenderer> renderer_;
    std::unique_ptr<detail::TextStack> text_;
    // Borrowed by the sink, so declared before it: destroyed after it.
    std::unique_ptr<detail::VectorStack> vector_;
    std::unique_ptr<detail::ImageStack> image_;
    std::unique_ptr<ui::paint::Batched2DSink> sink_;

    // `TextureFormat` has no `Undefined` enumerator, so "no format yet" is a separate flag rather
    // than a sentinel value.
    rhi::TextureFormat format_ = rhi::TextureFormat::R8G8B8A8Unorm;
    bool has_format_ = false;
    std::uint32_t presentation_sample_count_ = 1;
    std::size_t window_count_ = 0;
    // The live window list (issue #180). Sized by `kMaxWindowsPerDevice`, the same bound the
    // renderer's frame ring uses, so a registration can never exceed what the ring can serve.
    std::unique_ptr<WindowHost*[]> windows_ = std::make_unique<WindowHost*[]>(kMaxWindowsPerDevice);
    std::size_t window_list_size_ = 0;
    // Set by `request_stop()` and consumed by the run that observes it (issue #181).
    bool stop_requested_ = false;

    // Network images (#1300): the lazy host (declared last, so it is destroyed first, before the
    // loop, timers and clock it borrows), the queue it posts to when the app attached none, and the
    // source it displaced as `current()`. window_net_images.cpp.
    void install_network_images(const WindowDeviceOptions& options);
    void uninstall_network_images() noexcept;
    runtime::CompletionQueue& network_image_queue();
    std::unique_ptr<runtime::CompletionQueue> image_completions_;
    std::unique_ptr<appfw::NetImageHost> network_images_;
};

} // namespace tessera::app
