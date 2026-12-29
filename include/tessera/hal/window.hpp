// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/hal/caption.hpp"
#include "tessera/hal/chrome.hpp"
#include "tessera/hal/cursor.hpp"
#include "tessera/hal/display.hpp"
#include "tessera/hal/event_reason.hpp"
#include "tessera/hal/geometry.hpp"
#include "tessera/hal/memory_pressure.hpp"
#include "tessera/hal/pointer_capture.hpp"
#include "tessera/hal/refresh_rate.hpp"
#include "tessera/hal/text_input.hpp"
#include "tessera/hal/window_backdrop.hpp"
#include "tessera/hal/window_cutout_fold.hpp"
#include "tessera/hal/window_desc.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace tessera::ui {
class InputQueue;
struct InputEvent; // forward-declared: post_input_event takes only a const reference
} // namespace tessera::ui

namespace tessera::hal {

// Immutable-per-frame window/display snapshot. Styles, layout, and input see this type and never
// an OS handle, OS message, or swapchain.
struct WindowMetrics {
    std::uint32_t logical_width = 0;
    std::uint32_t logical_height = 0;
    std::uint32_t physical_width = 0;
    std::uint32_t physical_height = 0;
    float dpi_scale = 1.0f;
    WindowInsets insets;
    // Display cutouts; changes together with `insets` on `SafeAreaChanged`.
    CutoutInfo cutouts;
    // The on-screen keyboard (IME) and the system-gesture zones, as insets from each window edge;
    // zero when absent. `insets` stays the system bars. Changes on `ImeChanged`/`SafeAreaChanged`.
    WindowInsets ime_insets;
    WindowInsets gesture_insets;
    // The hinge, if any; changes on `FoldChanged`.
    FoldInfo fold;
    bool focused = true;
    bool occluded = false;
    bool minimized = false;
    // The material the OS actually draws behind a translucent window (glass-v1.md section 6). The
    // engine sees only this resolved value; no DWM, X11 or Wayland call crosses this boundary.
    BackdropMaterial backdrop = BackdropMaterial::NoMaterial;
    // True when the window is presented with a translucent client area; the swapchain's composite
    // alpha is the final gate on a backend that cannot present per-pixel alpha (false = opaque).
    bool transparent = false;
    // True when a requested backdrop/translucency fell back to opaque; reported once by the driver.
    bool backdrop_fallback = false;
    // The full-screen state the window manager resolved, not the last request (issue #232).
    bool fullscreen = false;
    // Custom title bar inputs: the resolved maximized state and the caption button under the
    // pointer (`CaptionRegionKind` + 1, 0 = none; non-client, so the scene gets no pointer event).
    bool maximized = false;
    std::uint8_t caption_hot = 0;
    // Interactive client regions of the custom title bar (logical px); empty = all client area.
    std::array<CaptionRegion, kMaxCaptionRegions> caption_regions{};
    std::uint8_t caption_region_count = 0;
    // The pointer shape the platform resolved (section 8.5, issue #191), not the last request.
    CursorShape cursor = CursorShape::Default;
    // The pointer capture the platform resolved (pointer_capture.hpp), not the last request.
    PointerCaptureMode pointer_capture = PointerCaptureMode::None;

    // --- display capabilities (docs/specs/os-events-v1.md section 2, ADR-023 rule 4) -----------
    // The display this window is on. `kNoDisplayId` when the backend cannot say (a headless or fake
    // window), in which case the per-display fields below are the documented fallbacks.
    DisplayId display = kNoDisplayId;
    // The display's current refresh rate in Hz (now, not the creation-time query); 60 when unknown.
    float refresh_hz = kAssumedDisplayRefreshHz;
    // The usable area of the display the window is on, in the display's logical coordinate space
    // (excludes taskbars/docks/panels). Falls back to the window's client area at the origin when
    // the platform has no work-area query.
    WindowRect work_area;
    // The window's aspect orientation, derived from its logical size when the platform has no
    // rotation source (which is every desktop backend).
    Orientation orientation = Orientation::Landscape;
    // The display's subpixel layout. `Unknown` when the platform has no query and when the
    // OS does not answer; there is no "assumed" bit because `Unknown` already says so, like
    // `ColorGamut::Unknown`. Win32 reports the desktop-wide ClearType configuration, not a
    // per-monitor measurement - see `hal::clear_type_geometry`.
    PixelGeometry pixel_geometry = PixelGeometry::Unknown;
    // ADR-023 rule 7: an "assumed" bit per capability the platform may not measure, packed into one
    // byte because the metrics are copied into every event.
    struct DisplayAssumptions {
        std::uint8_t refresh_hz : 1;  // the refresh is the 60 Hz fallback, not measured
        std::uint8_t vrr : 1;         // VRR support is unknown, not "off"
        std::uint8_t work_area : 1;   // the work area is the window's client area
        std::uint8_t orientation : 1; // the orientation is derived from the extent
    };
    // All bits set: a default-constructed snapshot has measured nothing.
    DisplayAssumptions assumed{1, 1, 1, 1};
    // The display's boolean state, packed like `assumed`.
    struct DisplayFlags {
        std::uint8_t vrr : 1;                // the display follows the content rate
        std::uint8_t multi_window : 1;       // multi-window split-screen state
        std::uint8_t picture_in_picture : 1; // PiP state
    };
    DisplayFlags flags{};
};

// Budget for the per-event metrics snapshot. `WindowMetrics` is embedded in `WindowEvent`, which
// the platform event ring and the pump path copy, and `OsEvent` copies it again, so its size is a
// hot-path cost: the same guardrail as `kNodeSizeBudget` (docs/guides/code-style.md). Past the
// budget needs a deliberate decision, not an accidental struct member.
inline constexpr std::size_t kWindowMetricsSizeBudget = 384;

static_assert(
    sizeof(WindowMetrics) <= kWindowMetricsSizeBudget,
    "WindowMetrics is copied per event and per pump; keep it within kWindowMetricsSizeBudget");

enum class WindowEventType : std::uint8_t {
    Resize,
    DpiChange,
    Focus,
    Blur,
    Occluded,
    Minimized,
    Restored,
    Close,
    // A system-wide user setting the app mirrors changed (Windows: animation effects toggled). The
    // event carries no value: the owner re-queries the setting it cares about, so no OS message or
    // parameter reaches UI code.
    SystemSettingsChanged,
    // The insets or the display cutouts changed (rotation, fold, bar visibility). The event's
    // metrics carry the new values; consecutive ones coalesce into the newest.
    SafeAreaChanged,
    // The on-screen keyboard moved or its inset changed; the metrics carry `ime_insets`.
    // Consecutive ones coalesce into the newest.
    ImeChanged,
    // The fold state or hinge rectangle changed; the metrics carry `fold`. Consecutive ones
    // coalesce into the newest.
    FoldChanged,
    // The hinge ANGLE changed without the posture or the hinge rectangle changing (issue #189).
    // Separate from `FoldChanged` because the angle is continuous where a posture change is
    // a discrete relayout.
    HingeAngleChanged,
    // --- display capabilities (docs/specs/os-events-v1.md section 2) --------------------------
    // The display's refresh rate changed (a mode change, a move to another monitor, a VRR
    // renegotiation). The metrics carry the new `refresh_hz`/`vrr`. Coalesces into the newest.
    RefreshRateChanged,
    // The window's display work area changed (a taskbar moved, a dock appeared or hid). The metrics
    // carry the new `work_area`. Coalesces into the newest.
    WorkAreaChanged,
    // A display was added to or removed from the desktop. The metrics describe the display the
    // window is on now, so a window that lost its monitor to a hotplug reports its new one.
    DisplayAdded,
    DisplayRemoved,
    // An existing display changed (its mode, position or scale) without being added or removed.
    // Coalesces into the newest.
    DisplayChanged,
    // The window moved to a display with another device scale, but its own `dpi_scale` did not
    // change (a same-scale monitor swap, a compositor scale change). The metrics carry the new
    // `display`/`scale`.
    ScaleChanged,
    // The OS color-scheme preference changed (issue #187; normalized taxonomy's
    // `ThemeChanged`). Like `SystemSettingsChanged` it carries no value: the owner re-reads
    // `Platform::appearance()` at the tick boundary.
    ThemeChanged,
    // The OS reports memory pressure with its level (Advisory when it cannot tell); state only.
    // Does not coalesce, requests no frame.
    MemoryPressure,
};

// The window-system family a platform window belongs to: the fact the renderer needs to build
// the matching presentation surface; `NoWindow` (not `None`, an X11 macro) means headless.
enum class WindowSystem : std::uint8_t {
    NoWindow,
    Win32,
    Xlib,
    Wayland,
    // Android: `native_handle().window` is an `ANativeWindow*` and `display` is unused. The surface
    // is created with `vkCreateAndroidSurfaceKHR` (see rhi::SurfacePlatform::Android).
    Android,
};

// The number of `WindowEventType` enumerators. The rules table is indexed by the enumerator value
// and compile-time checked against this count, so an enumerator added without a row fails the
// build.
inline constexpr std::size_t kWindowEventTypeCount = 21;

// What a window event is about, above its concrete `WindowEventType`: section 3's fixed delivery
// order is these categories in ascending order. Keeping the category separate from the concrete
// type means a new event type sorts correctly the moment its category is known, and the loop's
// ordering rule is one comparison instead of a table of types.
enum class WindowEventCategory : std::uint8_t {
    // Created/shown/hidden/closed/focused/blurred/minimized: lifecycle transitions.
    Lifecycle,
    // Resize/move/DPI/display/scale/refresh/work area: geometry and display capabilities.
    Display,
    // Insets, IME, fold: geometry that is not the display's.
    Geometry,
    // Reduced motion and other OS user settings.
    Settings,
};

// The category `type` belongs to. An out-of-range value is `Settings`, which sorts last, so a
// value this build does not understand can never jump ahead of a lifecycle transition.
[[nodiscard]] WindowEventCategory window_event_category(WindowEventType type) noexcept;

// The position of `type`'s category in the fixed delivery order (Lifecycle 0 ... Settings 3).
[[nodiscard]] int window_event_order_rank(WindowEventType type) noexcept;

// True when consecutive events of `type` coalesce into the newest (section 3: resize, move, DPI,
// scale, refresh, insets). Lifecycle transitions never coalesce and return false.
[[nodiscard]] bool window_event_coalesces(WindowEventType type) noexcept;
struct WindowEvent {
    WindowEventType type = WindowEventType::Resize;
    WindowMetrics metrics;
    // Why the event happened (docs/specs/os-events-v1.md section 2). A platform records it when it
    // knows; coalescing keeps the newest non-`Unspecified` reason instead of dropping it.
    EventReason reason = EventReason::Unspecified;
    // Monotonically increasing per window; a value at or below the newest delivered one is stale
    // and must be discarded (section 3). 0 means "not stamped", which is never stale.
    std::uint64_t sequence = 0;
    // The memory-pressure hint level (meaningful for `MemoryPressure`; Advisory otherwise).
    MemoryPressureLevel level = MemoryPressureLevel::Advisory;
};

// One native OS event, offered to an application's raw filter before Tessera handles it
// (issue #1849). This is deliberately opaque: `event` points at the platform's own object and is
// valid only during the callback. Non-portable by design; `system` says which cast is safe:
//   Win32    -> `const MSG*`        (type is `MSG::message`)
//   X11      -> `const XEvent*`     (type is `XEvent::type`)
// A backend with no raw event object (`supports_raw_event_filter()` false) never calls a filter.
struct RawOsEvent {
    WindowSystem system = WindowSystem::NoWindow;
    // The platform's event kind: Win32 `MSG::message`, X11 `XEvent::type`; 0 when unknown.
    std::uint32_t type = 0;
    // Win32 `const MSG*`, X11 `const XEvent*`; null when the backend has no object to hand over.
    const void* event = nullptr;
};

// The raw filter (issue #1849). `user` is whatever the installer passed. It runs on the window's
// thread before Tessera's own handling; returning true consumes the event, so Tessera never sees
// it. It must never block, and it must not call back into the window it is filtering.
using RawEventFilter = bool (*)(void* user, const RawOsEvent& event);

// Answers one WM_GETOBJECT (or the platform equivalent) for the window. The callback runs on
// the window's thread inside message dispatch and must never block or call UIA. Returning
// false means "no root ready yet", and the platform falls back to its default handling.
struct AccessibilityRoot {
    void* context = nullptr;
    bool (*answer)(void* context, std::intptr_t object_id, void*& raw_provider) = nullptr;
};

// Client-area size is logical pixels; the platform converts it to physical pixels with the
// per-monitor DPI scale. A zero width or height is invalid.
// Opaque identity of a native presentation surface the CALLER owns, for platforms where the OS
// hands the app a surface instead of letting it create a window (Android's `ANativeWindow*`).
// Defined in its own header so this one stays inside its size budget; see
// `tessera/hal/native_surface_token.hpp` for the ownership rule.

// Platform window seam. Implementations live under src/platform/<os>/ and own every OS handle;
// this header stays OS-free so UI and rendering code can depend on it.
class Window {
public:
    virtual ~Window() = default;

    [[nodiscard]] virtual WindowMetrics metrics() const = 0;

    // The window-system family this window was created by. It tells the renderer which presentation
    // surface to build from native_handle() without guessing from the environment, which matters on
    // a Linux box where both X11 and Wayland are available (issue #155). `NoWindow` is the answer
    // for backends with no native presentation surface (offscreen/null or a platform stub).
    [[nodiscard]] virtual WindowSystem window_system() const noexcept {
        return WindowSystem::NoWindow;
    }

    // Display topology, refresh and OS appearance moved to `hal::Platform` (ADR-142). A display
    // event still arrives here as a per-window `WindowEvent`; the owner re-reads
    // `Platform::displays()` and `Platform::appearance()` at the tick boundary.

    // Copies pending events oldest first into `events` and returns the count written. Events that
    // do not fit stay queued for the next poll. Never blocks and never calls user code.
    virtual std::size_t poll_events(std::span<WindowEvent> events) = 0;

    // OS pump/wait moved to `hal::Platform` (ADR-142). `poll_events` above remains the non-blocking
    // drain of this window's normalized event queue.

    // Routes translated pointer, wheel, key and text input into `queue` as ui::InputEvent, in
    // logical pixels with the web sign for wheel deltas (see ui/key_code.hpp for key codes). The
    // queue is not owned: it must outlive the window or be reset with nullptr first. Without a
    // queue input is dropped; the default does nothing.
    virtual void set_input_queue(ui::InputQueue* queue) {
        (void)queue;
    }

    // Run on the window thread once per size change while the OS owns a modal loop (Win32 drag of
    // an edge or the caption): render one frame at the current size. Never re-entered; pass an
    // empty function to remove it before the captures die. The default does nothing.
    virtual void set_live_frame_callback(std::function<void()> callback) {
        (void)callback;
    }

    // Offers one platform input event (opaque; Android: `AInputEvent*`, ADR-020 rule 1) to the
    // translator; true when it queued at least one `ui::InputEvent`. False by default.
    virtual bool translate_input(const void* event) {
        (void)event;
        return false;
    }

    // Queues one already-normalized event, for a platform whose input the HOST translates because
    // the platform reports it as an object (Android's Java `MotionEvent`). False with no queue.
    virtual bool post_input_event(const ui::InputEvent& event) {
        (void)event;
        return false;
    }

    // The platform's window-metrics signals, for a platform that reports them through a callback
    // the host does not own (Android's `WindowInsets`/`DisplayCutout`/`FoldingFeature` over JNI).
    // Values are PHYSICAL pixels; the backend converts them to logical ones. Cutouts keep at most
    // `kMaxCutouts`. `set_physical_fold` also carries the hinge angle, which is independent of the
    // posture and may arrive alone.
    virtual void set_physical_insets(const PhysicalInsets& system_bars, const PhysicalInsets& ime,
                                     const PhysicalInsets& gestures) {
        (void)system_bars;
        (void)ime;
        (void)gestures;
    }
    virtual void set_physical_cutouts(std::span<const PhysicalRect> rects) {
        (void)rects;
    }
    virtual void set_physical_fold(const PhysicalFold& fold) {
        (void)fold;
    }
    // The platform's hinge sensor reported an angle in degrees (0 closed, 180 flat), or
    // `kUnknownHingeAngle` when the sensor went away. A separate seam from `set_physical_fold`
    // because it is a separate source at a separate rate: the sensor fires while the user is
    // mid-fold, when the posture has not changed yet.
    virtual void set_physical_hinge_angle(float degrees) {
        (void)degrees;
    }
    // The presentation surface changed extent (a fold switching to the cover display, a rotation),
    // in physical pixels. A backend that re-reads its own surface ignores this; Android cannot,
    // because the ANativeWindow it adopted keeps reporting the old extent.
    virtual void set_surface_extent(std::uint32_t width_px, std::uint32_t height_px) {
        (void)width_px;
        (void)height_px;
    }
    // Installs the UIA root handshake (see AccessibilityRoot) on the window's thread; a null
    // `answer` uninstalls it, and the context must outlive the window or be uninstalled first.
    // Platforms without a UIA host ignore the hook.
    virtual void set_accessibility_root(AccessibilityRoot root) {
        (void)root;
    }

    virtual void show() = 0;
    virtual void hide() = 0;

    // Enters or leaves full-screen. The platform owns the mechanism and the bounds to restore. OS
    // shortcuts (F11, the window menu, a compositor gesture) reach the platform and come back as a
    // change of `WindowMetrics::fullscreen`; Escape is left to the app (media-components-v1.md
    // section 8). Creating thread only. It never blocks, throws or fails: a refusing platform
    // leaves the window as it was, `metrics().fullscreen` keeps telling the truth, and the caller
    // reports one TESSERA_WINDOW_UNSUPPORTED diagnostic. The default is a no-op.
    virtual void set_fullscreen(bool fullscreen) {
        (void)fullscreen;
    }

    // False when full-screen cannot be requested at all; true does not promise success.
    [[nodiscard]] virtual bool supports_fullscreen() const noexcept {
        return false;
    }

    // Publishes the custom title bar's interactive regions (logical pixels, copied; section 8.1).
    // Empty returns the system-chrome answer (every point is client area). They also appear in
    // WindowMetrics::caption_regions. Framework-only (WindowChrome); the default stores nothing.
    virtual void set_caption_regions(std::span<const CaptionRegion> regions) {
        (void)regions;
    }

    // The window title (`useDocumentTitle`), UTF-8, on the owner thread; the default is a no-op.
    virtual void set_title(std::string_view title) {
        (void)title;
    }

    // Applies the resolved chrome once in P1, before show() (window-chrome-v1.md section 5).
    virtual ChromeResult apply_chrome(const ChromeRequest& request) {
        (void)request;
        return ChromeResult::Skipped;
    }
    // Performs a window control's action for an accessibility invoke of the framework title bar.
    virtual void perform_caption_action(CaptionRegionKind kind) {
        (void)kind;
    }
    [[nodiscard]] virtual bool supports_custom_title_bar() const noexcept {
        return platform_supports_custom_title_bar();
    }

    // Requests the native pointer shape (section 8.5, issue #191), only when it changed. Never
    // blocks or fails; `metrics().cursor` reports what the platform resolved. X11 uses
    // `XDefineCursor`; Win32 records it for the next `WM_SETCURSOR`.
    virtual void set_cursor(CursorShape shape) {
        (void)shape;
    }

    // Caret rect of the focused text input (logical pixels), to anchor the IME candidate window
    // (#55); call when it changes. X11 maps its bottom-left to XNSpotLocation. Default ignores.
    virtual void set_text_input_rect(const TextInputRect& rect) {
        (void)rect;
    }

    // A text field gained (true) or lost (false) focus (issue #1894). Platforms whose input method
    // is bound to a focused document (Win32 TSF) attach and detach it here; others have no use for
    // it because they take the surrounding-text publish as the focus signal. Default: ignored.
    virtual void set_text_input_active(bool active) {
        (void)active;
    }

    // Text around the caret and the field's kind for input methods (issue #1095). Default: ignored.
    virtual void set_text_input_surrounding(const TextInputSurrounding&) {}
    virtual void set_text_input_purpose(TextInputPurpose) {}

    // False when the pointer shape cannot be requested at all on this platform, so a caller can
    // report the unsupported path once instead of calling set_cursor() and re-reading the metrics.
    [[nodiscard]] virtual bool supports_cursor() const noexcept {
        return false;
    }

    // Requests pointer capture (pointer_capture.hpp, #1096). False leaves the pointer as it was
    // (unsupported); true means `metrics().pointer_capture` reports the resolved mode. Never
    // blocks.
    virtual bool set_pointer_capture(PointerCaptureMode mode) {
        (void)mode;
        return false;
    }
    [[nodiscard]] virtual bool supports_pointer_capture() const noexcept {
        return false;
    }

    // Advertises the window as a target for files dragged from other applications
    // (drag-and-drop-v1.md section 9): they arrive as `FileDragMove`/`Leave`/`FileDrop` in the
    // input queue. Off by default; the window driver turns it on while the scene has a file drop
    // target. Creating thread only; the default does nothing.
    virtual void set_file_drop_enabled(bool enabled) {
        (void)enabled;
    }
    [[nodiscard]] virtual bool supports_file_drop() const noexcept {
        return false;
    }

    // Asks the runtime for a frame; coalesced, so repeated calls before a frame are harmless.
    virtual void request_redraw() = 0;

    // Requests graceful shutdown. Implementations emit WindowEventType::Close; calling twice is
    // harmless.
    virtual void close() = 0;

    // Installs (or clears, with a null `filter`) the raw OS event filter (issue #1849). The filter
    // sees the native event before Tessera's own handling and may consume it; it runs on the
    // window's thread. Only meaningful when `supports_raw_event_filter()` is true; on a backend
    // without a raw seam the call is inert (the default) and typed events are the portable route.
    virtual void set_raw_event_filter(RawEventFilter filter, void* user = nullptr) {
        (void)filter;
        (void)user;
    }
    // True when `set_raw_event_filter` can intercept native events on this backend. Win32 and X11
    // return true; Wayland's libwayland dispatch has no public per-event intercept, so it reports
    // false (docs/guides/os-message-hooks.md explains the alternatives).
    [[nodiscard]] virtual bool supports_raw_event_filter() const noexcept {
        return false;
    }

    // Renderer/swapchain glue only. Win32 sets window (HWND); X11 sets display (Display*) and
    // window (Window id); Wayland sets display (wl_display*) and window (wl_surface*). See
    // WindowSystem.
    [[nodiscard]] virtual NativeWindowHandle native_handle() const {
        return {};
    }

    // The window's native host element for the accessibility root. Only the platform/UIA layer may
    // interpret the opaque token; it is valid until the window is destroyed, and a null handle
    // means this backend cannot host a UI Automation root (offscreen/null window).
    [[nodiscard]] virtual AccessibilityHostHandle accessibility_host_handle() const {
        return {};
    }
};

} // namespace tessera::hal
