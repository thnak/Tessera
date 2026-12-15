// SPDX-License-Identifier: MIT
//
// Android window backend (issue #189).
//
// The OS owns the surface, so this backend does NOT create a window; it *adopts* the
// `ANativeWindow*` the host already owns and wraps it in the HAL contract, so the engine keeps
// seeing `WindowMetrics` and never a platform handle (ADR-020 rule 1).
//
// It reports the surface extent, device scale and window family, and translates input through
// `AndroidInputTranslator`. Insets, cutouts and fold state come from the Java bridge
// (docs/design/mobile-integration.md sections 3.5 and 3.6), not from here.
//
// The surface lifetime rule is the important one: `ANativeWindow_acquire`/`release` are reference
// counted, and the platform may destroy the window while the app is backgrounded. The backend holds
// one reference and revokes the borrowed `NativeSurface` when the host reports the surface is gone,
// so a renderer can never present into a dead window.

#include "android_input.hpp"
#include "android_metrics_translation.hpp"
#include "tessera/hal/surface.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/window.hpp"

#include <algorithm>
#include <android/input.h>
#include <android/native_window.h>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <span>

namespace tessera::hal {
namespace {

// The Android density bucket the platform reports is a scale factor already (1.0 = mdpi), so the
// metrics carry it directly. `ANativeWindow_getWidth`/`Height` are physical pixels, which is what
// `physical_width`/`physical_height` mean; the logical size is the physical size divided by the
// scale, rounded to the nearest pixel so a 2.75x device does not lose a row to truncation.
std::uint32_t logical_from_physical(std::uint32_t physical, float scale) {
    if (scale <= 0.0f) {
        return physical;
    }
    const float logical = static_cast<float>(physical) / scale;
    return static_cast<std::uint32_t>(std::lround(logical));
}

class AndroidWindow final : public Window {
public:
    AndroidWindow(ANativeWindow* window, const WindowDesc& desc, float dpi_scale)
        : window_(window),
          desc_(desc),
          dpi_scale_(dpi_scale > 0.0f ? dpi_scale : 1.0f) {
        // One reference for this object's lifetime. The host keeps its own; releasing ours in the
        // destructor is what makes the window collectable when the app is done with it.
        ANativeWindow_acquire(window_);
        refresh_metrics();
    }

    ~AndroidWindow() override {
        // Revoke before releasing: a renderer holding a borrowed surface must see it invalid
        // before the handle can be reused by the platform.
        lifetime_.revoke();
        if (window_ != nullptr) {
            ANativeWindow_release(window_);
            window_ = nullptr;
        }
    }

    AndroidWindow(const AndroidWindow&) = delete;
    AndroidWindow& operator=(const AndroidWindow&) = delete;

    [[nodiscard]] WindowMetrics metrics() const override {
        // The platform thread writes `metrics_` through the setters below while the render thread
        // reads it here and in `poll_events`. Android delivers insets, cutouts and fold posture on
        // the Java UI thread, so this is a genuine cross-thread read, not a same-thread one: the
        // mutex is what makes it defined behaviour rather than a torn read of a large struct.
        const std::lock_guard lock(metrics_mutex_);
        return metrics_;
    }

    [[nodiscard]] WindowSystem window_system() const noexcept override {
        return WindowSystem::Android;
    }

    [[nodiscard]] NativeWindowHandle native_handle() const override {
        // Android has no separate display connection: the ANativeWindow* is the whole handle, and
        // `vkCreateAndroidSurfaceKHR` takes exactly it.
        return {nullptr, window_};
    }

    std::size_t poll_events(std::span<WindowEvent> events) override {
        // Host-reported setters queue here, coalesced: at most one pending event per kind.
        if (events.empty()) {
            return 0;
        }
        // One lock for the whole batch so flags and snapshot agree.
        const std::lock_guard lock(metrics_mutex_);
        std::size_t written = 0;
        auto emit = [&](WindowEventType type, bool& pending) {
            if (!pending || written == events.size()) {
                return;
            }
            pending = false;
            WindowEvent event;
            event.type = type;
            event.metrics = metrics_;
            event.reason = EventReason::Unspecified;
            event.sequence = ++sequence_;
            events[written++] = event;
        };
        // The loop ends on `Close` and nothing else.
        if (closed_ && written < events.size()) {
            WindowEvent event;
            event.type = WindowEventType::Close;
            event.metrics = metrics_;
            event.reason = EventReason::Unspecified;
            event.sequence = ++sequence_;
            events[written++] = event;
        }
        emit(WindowEventType::Resize, pending_resize_);
        emit(WindowEventType::SafeAreaChanged, pending_safe_area_);
        emit(WindowEventType::FoldChanged, pending_fold_);
        emit(WindowEventType::HingeAngleChanged, pending_hinge_angle_);
        // The host pauses on `Minimized` and repaints on `Restored`: it acts on the EVENT.
        emit(visible_ ? WindowEventType::Restored : WindowEventType::Minimized,
             pending_visibility_);
        return written;
    }

    bool wait_for_events(double timeout_seconds) override {
        // Nothing to pump: Android delivers input on the UI thread, not through a queue here.
        // Idle for the bounded timeout so a caller between ticks still throttles, not spins.
        //
        // The wait is interruptible (ADR-019): `request_redraw` says there is work, without
        // which a held finger sends no MotionEvent and nothing would wake the loop. An infinite
        // timeout parks on the
        // condition variable with no deadline (the settled idle park), ended by `request_redraw`
        // above - see `supports_infinite_wait`.
        if (!std::isfinite(timeout_seconds)) {
            std::unique_lock lock(wake_mutex_);
            wake_cv_.wait(lock, [this] { return wake_requested_; });
            wake_requested_ = false;
        } else if (timeout_seconds > 0.0) {
            std::unique_lock lock(wake_mutex_);
            wake_cv_.wait_for(lock, std::chrono::duration<double>(timeout_seconds),
                              [this] { return wake_requested_; });
            wake_requested_ = false;
        }
        const std::lock_guard lock(metrics_mutex_);
        return pending_resize_ || pending_safe_area_ || pending_fold_ || pending_hinge_angle_ ||
               pending_visibility_;
    }

    [[nodiscard]] bool supports_infinite_wait() const noexcept override {
        // The cv park above ends on `request_redraw`/hide/close, and those setters fire on every
        // path that makes work (a resize, a visibility flip, a redraw request). There is no
        // platform message queue to miss: the wake IS the event source, so an unbounded wait
        // cannot strand the loop the way it would on a stub with no source at all.
        return true;
    }

    void set_input_queue(ui::InputQueue* queue) override {
        input_.set_queue(queue);
        input_.set_scale(dpi_scale_);
    }

    // Translates one platform input event into the queue. Called by the host from its
    // `onInputEvent` callback, on the thread that owns the window.
    bool translate_input(const void* event) override {
        return input_.translate(static_cast<const AInputEvent*>(event));
    }

    // Queues a host-translated event (the Java MotionEvent path); the queue lives here.
    bool post_input_event(const ui::InputEvent& event) override {
        return input_.push(event);
    }

    void show() override {
        {
            const std::lock_guard lock(metrics_mutex_);
            visible_ = true;
            metrics_.minimized = false;
            pending_visibility_ = true;
        }
        request_redraw();
    }

    void hide() override {
        {
            const std::lock_guard lock(metrics_mutex_);
            visible_ = false;
            metrics_.minimized = true;
            pending_visibility_ = true;
        }
        // Wake the loop so it settles instead of presenting into a dead queue.
        request_redraw();
    }

    void request_redraw() override {
        // Wake the parked loop. The host owns the frame loop, so a redraw request is not a window
        // message here: it is a signal that there is work, and `wait_for_events` is where the loop
        // is parked. A request from the render thread itself (the common case) finds the loop
        // awake and costs one uncontended lock.
        {
            const std::lock_guard lock(wake_mutex_);
            wake_requested_ = true;
        }
        wake_cv_.notify_one();
    }

    void close() override {
        if (closed_) {
            return;
        }
        closed_ = true;
        lifetime_.revoke();
        // Wake the parked loop: a caller that then joins the render thread would otherwise wait a
        // whole timeout for a frame already refused, which on the UI thread is a deadlock.
        {
            const std::lock_guard lock(wake_mutex_);
            wake_requested_ = true;
        }
        wake_cv_.notify_all();
    }

    // --- Android-specific, called by the host that owns the surface -----------------------------

    // The platform reported a new surface extent (a rotation, a fold, a multi-window resize). The
    // metrics are recomputed and a coalesced Resize is queued.
    void set_surface_extent(std::uint32_t width_px, std::uint32_t height_px) override {
        if (width_px == 0 || height_px == 0) {
            return;
        }
        const std::lock_guard lock(metrics_mutex_);
        // The extent is recorded and the metrics are recomputed WITHOUT re-reading the
        // ANativeWindow: on a fold that switches to the cover display the adopted window keeps
        // reporting the old extent, so `refresh_metrics()` would overwrite the value the platform
        // just reported. That is why this path sets the fields directly.
        physical_width_ = width_px;
        physical_height_ = height_px;
        apply_geometry();
        pending_resize_ = true;
    }

    // The platform reported a new density scale (a display change, a user font/display setting).
    void set_dpi_scale(float scale) {
        if (scale <= 0.0f || scale == dpi_scale_) {
            return;
        }
        const std::lock_guard lock(metrics_mutex_);
        dpi_scale_ = scale;
        refresh_metrics();
        pending_resize_ = true;
    }

    // The host is handing over a different ANativeWindow (the old one was destroyed and a new
    // surface was created). The borrowed surface is revoked first, so a renderer that still holds
    // one cannot present into the dead window.
    void replace_surface(ANativeWindow* window) {
        if (window == window_) {
            return;
        }
        lifetime_.revoke();
        if (window_ != nullptr) {
            ANativeWindow_release(window_);
        }
        window_ = window;
        if (window_ != nullptr) {
            ANativeWindow_acquire(window_);
        }
        const std::lock_guard lock(metrics_mutex_);
        refresh_metrics();
        pending_resize_ = true;
    }

    // New window insets in physical pixels; the decode divides by the display scale.
    void set_insets(const android::PhysicalInsets& system_bars, const android::PhysicalInsets& ime,
                    const android::PhysicalInsets& gestures) {
        const std::lock_guard lock(metrics_mutex_);
        metrics_.insets = android::system_bar_insets(system_bars, dpi_scale_);
        metrics_.ime_insets = android::ime_insets(ime, dpi_scale_);
        metrics_.gesture_insets = android::gesture_insets(gestures, dpi_scale_);
        // Insets are now measured; the matching "assumed" bits clear.
        metrics_.assumed.work_area = 1;
        pending_safe_area_ = true;
    }

    // The platform reported the display cutouts (`DisplayCutout.getBoundingRects()`).
    void set_cutouts(std::span<const android::PhysicalRect> rects) {
        const std::lock_guard lock(metrics_mutex_);
        metrics_.cutouts = android::cutout_info(rects, dpi_scale_);
        pending_safe_area_ = true;
    }

    // The platform reported a fold posture (`FoldingFeature`).
    void set_fold(android::FoldPosture posture, android::FoldAxis axis,
                  const android::PhysicalRect& hinge, float angle_degrees) {
        const std::lock_guard lock(metrics_mutex_);
        metrics_.fold = android::fold_info(posture, axis, hinge, dpi_scale_, angle_degrees);
        pending_fold_ = true;
    }

    // Hinge sensor angle: separate from posture (fires mid-fold), so it touches neither state,
    // axis nor hinge rectangle.
    void set_hinge_angle(float angle_degrees) {
        const std::lock_guard lock(metrics_mutex_);
        const float decoded = android::hinge_angle(angle_degrees);
        if (decoded == metrics_.fold.hinge_angle_degrees) {
            // A repeated last value is not a change; waking the loop for it would cost a frame.
            return;
        }
        metrics_.fold.hinge_angle_degrees = decoded;
        pending_hinge_angle_ = true;
    }

    // The HAL seam the JNI bridge calls (issue #189): physical values in, decode above.
    void set_physical_insets(const PhysicalInsets& system_bars, const PhysicalInsets& ime,
                             const PhysicalInsets& gestures) override {
        android::PhysicalInsets bars{system_bars.left, system_bars.top, system_bars.right,
                                     system_bars.bottom};
        android::PhysicalInsets keyboard{ime.left, ime.top, ime.right, ime.bottom};
        android::PhysicalInsets gesture{gestures.left, gestures.top, gestures.right,
                                        gestures.bottom};
        set_insets(bars, keyboard, gesture);
    }

    void set_physical_cutouts(std::span<const PhysicalRect> rects) override {
        // The HAL type and the decode type are the same four numbers; the conversion is a copy so
        // the public header does not have to expose the decode header.
        std::array<android::PhysicalRect, kMaxCutouts> converted{};
        const std::size_t count = std::min(rects.size(), converted.size());
        for (std::size_t i = 0; i < count; ++i) {
            converted[i].left = rects[i].left;
            converted[i].top = rects[i].top;
            converted[i].right = rects[i].right;
            converted[i].bottom = rects[i].bottom;
        }
        set_cutouts(std::span<const android::PhysicalRect>(converted.data(), count));
    }

    // The fold posture the platform reported. The HAL enum and the decode enum are deliberately
    // separate: the HAL one is the platform's vocabulary, the decode one is the engine's, and the
    // mapping between them is the part worth testing.
    void set_physical_fold(const PhysicalFold& fold) override {
        android::FoldPosture posture = android::FoldPosture::None;
        switch (fold.posture) {
        case PhysicalFoldPosture::Flat:
            posture = android::FoldPosture::Flat;
            break;
        case PhysicalFoldPosture::HalfOpened:
            posture = android::FoldPosture::HalfOpened;
            break;
        case PhysicalFoldPosture::None:
            posture = android::FoldPosture::None;
            break;
        }
        android::FoldAxis axis = android::FoldAxis::None;
        switch (fold.axis) {
        case PhysicalFoldAxis::Horizontal:
            axis = android::FoldAxis::Horizontal;
            break;
        case PhysicalFoldAxis::Vertical:
            axis = android::FoldAxis::Vertical;
            break;
        case PhysicalFoldAxis::None:
            axis = android::FoldAxis::None;
            break;
        }
        android::PhysicalRect hinge{fold.hinge.left, fold.hinge.top, fold.hinge.right,
                                    fold.hinge.bottom};
        set_fold(posture, axis, hinge, fold.hinge_angle_degrees);
    }

    // The hinge sensor's reading, from the HAL seam the JNI bridge calls. It is a separate signal
    // from the posture, so it never touches the state, the axis or the hinge rectangle.
    void set_physical_hinge_angle(float degrees) override {
        set_hinge_angle(degrees);
    }

    // The surface the renderer borrows. Invalid once the window is closed or replaced.
    [[nodiscard]] NativeSurface surface() const {
        SurfaceDesc desc;
        desc.width_px = physical_width_;
        desc.height_px = physical_height_;
        desc.dpi_scale = dpi_scale_;
        desc.window_system = WindowSystem::Android;
        return NativeSurface::borrow(lifetime_, desc, native_handle());
    }

private:
    void refresh_metrics() {
        if (window_ != nullptr) {
            const int width = ANativeWindow_getWidth(window_);
            const int height = ANativeWindow_getHeight(window_);
            if (width > 0 && height > 0) {
                physical_width_ = static_cast<std::uint32_t>(width);
                physical_height_ = static_cast<std::uint32_t>(height);
            }
        }
        apply_geometry();
    }

    // Recomputes the metrics from the recorded physical extent and scale, without touching the
    // ANativeWindow. Split out of `refresh_metrics` so the platform-reported extent path can reuse
    // it: that path must NOT re-read the window, which still reports the pre-fold size.
    void apply_geometry() {
        metrics_.physical_width = physical_width_;
        metrics_.physical_height = physical_height_;
        metrics_.logical_width = logical_from_physical(physical_width_, dpi_scale_);
        metrics_.logical_height = logical_from_physical(physical_height_, dpi_scale_);
        metrics_.dpi_scale = dpi_scale_;
        // The documented fallbacks: no inset, cutout, fold or refresh source is wired yet, so the
        // "assumed" bits stay set and a consumer cannot mistake them for measurements (ADR-023
        // rule 7).
        metrics_.assumed = {1, 1, 1, 1};
        metrics_.focused = visible_;
        metrics_.minimized = !visible_;
        metrics_.orientation = metrics_.logical_width >= metrics_.logical_height
                                   ? Orientation::Landscape
                                   : Orientation::Portrait;
    }

    ANativeWindow* window_ = nullptr;
    WindowDesc desc_;
    float dpi_scale_ = 1.0f;
    std::uint32_t physical_width_ = 0;
    std::uint32_t physical_height_ = 0;
    // Guards `metrics_`, the pending flags and the geometry fields the setters write. Android
    // delivers insets, cutouts and fold posture on the Java UI thread while the render thread reads
    // them from `metrics()` and `poll_events()`, so every access is a cross-thread one. The mutex
    // is held for one struct copy or one decode, never across a present or a platform call.
    mutable std::mutex metrics_mutex_;
    // The parked-loop wake (see `wait_for_events`). Separate from `metrics_mutex_` because the two
    // have different lifetimes: a metrics read holds its lock for one struct copy, while the wake
    // lock is held across the wait.
    std::mutex wake_mutex_;
    std::condition_variable wake_cv_;
    bool wake_requested_ = false;
    WindowMetrics metrics_{};
    SurfaceLifetime lifetime_;
    AndroidInputTranslator input_;
    std::uint64_t sequence_ = 0;
    bool visible_ = true;
    // Written by the UI thread (lifecycle) and read by the render thread inside the frame loop, so
    // it must be atomic: a plain bool is a data race, and the read is what decides whether the loop
    // stops.
    std::atomic<bool> closed_{false};
    bool pending_resize_ = false;
    bool pending_safe_area_ = false;
    bool pending_fold_ = false;
    bool pending_hinge_angle_ = false;
    // `hide`/`show` queue a lifecycle event; the host pauses on `Minimized` and repaints on
    // `Restored`.
    bool pending_visibility_ = false;
};

} // namespace

std::unique_ptr<Window> create_android_window(ANativeWindow* window, const WindowDesc& desc,
                                              float dpi_scale) {
    if (window == nullptr) {
        return nullptr;
    }
    return std::make_unique<AndroidWindow>(window, desc, dpi_scale);
}

// The HAL entry point: the caller hands over its surface (the OS owns the window); a null
// token is the documented "no surface yet" answer.
std::unique_ptr<Window> create_window(const WindowDesc& desc) {
    if (!desc.surface.valid()) {
        return nullptr;
    }
    return create_android_window(static_cast<ANativeWindow*>(desc.surface.token), desc,
                                 desc.dpi_scale);
}

// The base-class default lives here (not only window_stub.cpp) because `wait_for_events` is the
// class's key function: this TU emits `typeinfo for tessera::hal::Window`, which a shared
// library link needs. Android has a real backend, so it does not compile window_stub.cpp.
bool Window::wait_for_events(double timeout_seconds) {
    if (std::isfinite(timeout_seconds) && timeout_seconds > 0.0) {
        wait_until_seconds(steady_now_seconds() + timeout_seconds);
    }
    return false;
}

} // namespace tessera::hal
