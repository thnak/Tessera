# HAL and platform layer

Status: the timer, window surface/input, process platform loop/wake and OS connection, display
topology/refresh, appearance, system events and clipboard seams are implemented in `src/hal/` and
`src/platform/` (`tessera_hal_timer`, `tessera_hal_window`, `tessera_hal_platform`,
`tessera_hal_clipboard`); section 10 records the remaining slices. Decision records:
[ADR-020](../../decisions/ADR-020-window-resize-and-lifecycle.md) (window resize and lifecycle; OS
compliance lives in the HAL), [ADR-023](../../decisions/ADR-023-os-event-normalization-and-foldables.md)
(OS event normalization and foldables) and
[ADR-142](../../decisions/ADR-142-process-platform-layer.md) (process-level platform layer).
Mobile-specific surface/input/IME/accessibility/declarations are in
[`mobile-integration.md`](mobile-integration.md).

The HAL (hardware/OS abstraction layer) is the only place that knows about operating-system APIs. It normalizes window,
display, input, lifecycle, power, timer, filesystem, graphics-surface, and audio signals into
Tessera types. The UI layer never receives a `HWND`, `xcb_window_t`, `wl_surface*`, `ANativeWindow*`,
or `NSWindow*`.

## 1. Responsibilities

| Area | HAL interface | Platform sources |
|---|---|---|
| Window | create/show/hide/close, title, size constraints, full-screen (Win32/X11 implemented; Wayland window + surface #155), custom-caption regions, focus | Win32, X11, Wayland, Cocoa, Android |
| Display | monitors, modes, refresh/VRR, scale/DPI, HDR/color, safe/work area | DXGI/DisplayConfig, RandR, wl_output, Android DisplayManager, NSScreen |
| Input | pointer, keyboard, touch, pen, wheel, IME, focus/capture | WM_POINTER/WM_KEY, XInput2/XKB, wl_seat, Android MotionEvent, NSEvent |
| Lifecycle | activate/deactivate, show/hide, minimize/restore, suspend/resume, lock/unlock, shutdown | WM_*, X11/Wayland, Android Activity/scene, Cocoa |
| Power | AC/battery, battery saver, thermal, screen on/off | power GUIDs, logind/UPower, Android PowerManager, NSProcessInfo |
| Timer | monotonic clock, bounded idle wait, frame deadlines | `src/hal/timer/` (portable), process platform wait in §1.2 |
| Filesystem | paths, watch, atomic write, asset roots | Win32, inotify/FSEvents, Android assets |
| Graphics | surface creation/destruction, resize handshake | Vulkan surface extensions per platform |
| Audio | optional notification/UI sounds | miniaudio (optional; see [`dependencies.md`](../specs/dependencies.md)) |

The detailed OS event mapping is normative in [`os-events-v1.md`](../specs/os-events-v1.md).
Resize/DPI/lifecycle rules are in [`window-resize.md`](window-resize.md).

### 1.1 Timer seam (implemented)

`src/hal/timer/steady_time.*` is the first implemented HAL module (`tessera_hal_timer`, B2):

- `steady_now_seconds()` returns monotonic seconds from a fixed epoch whose origin is arbitrary
  (typically boot), backed by `std::chrono::steady_clock`; values may be compared and subtracted
  but are not wall-clock time.
- `seconds_until(now, deadline)` is the pure boundary helper: `max(0, deadline - now)`; a NaN
  comparison yields `0`.
- `wait_until_seconds(deadline)` performs one bounded sleep and never spins. It returns immediately
  when the deadline is already past or the remaining duration is non-finite.

The UI thread may idle in `wait_until_seconds` between ticks because the wait is bounded by the
next deadline and holds no locks; [ADR-021](../../decisions/ADR-021-async-runtime.md) treats this
as idling rather than blocking. Early wakeups from input and `request_frame()` are provided by the
process platform wake (§1.2), not by this portable primitive; async completions join it through the
same platform wake - see the wake paragraph in §1.2.
`runtime::SystemClock` (`src/runtime/system_clock.*`) is the only runtime adapter and delegates
here; `src/hal/` never depends on `src/runtime/`.

### 1.2 Process platform loop and wake (implemented, ADR-142)

`hal::Platform` (`include/tessera/hal/platform.hpp`) is the one per-process object created by
`create_platform(PlatformDesc)`. `PlatformDesc` selects `LoopMode::Owned` (Tessera runs `run()`) or
`LoopMode::HostPumped` (the host calls `pump()`), and `headless` selects `hal::ManualPlatform` (a
manual clock, injected events and no OS connection). The app's `WindowDevice` owns the process
platform and implements `LoopClient` (`tick()`, `next_deadline_seconds()`);
`WindowHost::run()` is a one-window group over `WindowDevice::run_host()`.

- `pump(timeout_seconds)` waits at most `min(timeout, client->next_deadline_seconds())` (`0` polls
  without blocking), drains the OS into the windows' normalized queues, runs registered
  `EventSourceDesc` callbacks (`add_source`/`remove_source` for fds and handles), calls
  `LoopClient::tick()` while it answers "again", and returns
  `PumpResult{events_dispatched, next_deadline_seconds}`.
- `run()` loops `pump(infinity)` until `stop()`; `stop()` and `wake()` are the only cross-thread
  calls. `supports_infinite_wait()` is true on Win32, X11, Android and `ManualPlatform`; Wayland,
  Web (`HostPumped`) and the stub clamp the settled wait to `kMaxIdleWaitSeconds` (250 ms).
- `wake_handle()` exposes `{fd, os_event}` for a host-owned loop. The completion queue's wake is
  installed once on the platform (`CompletionQueue::set_wake`), not per window; the next tick
  drains the completion queue on the UI thread.
- `create_window`, `displays()`, `appearance()`, `poll_system_events`,
  `inject_system_event()` and `clipboard()` complete the interface; `tray()`/`notifications()`
  stay null where unimplemented (section 1.3).
- One OS connection per process: Win32 owns one window class and one hidden system window;
  X11 one `Display*` and one RandR subscription; Wayland one `wl_display` and registry; Android the
  host-looped native window; Web is `HostPumped` under `requestAnimationFrame`. Windows borrow
  that connection and never wait on their own; `Window::poll_events` remains the non-blocking
  drain of each window's normalized event queue.

**Wake latency.** `hal::WakeSource` (`include/tessera/hal/wake_source.hpp`) is the process wake
primitive: Linux joins an `eventfd` into the platform poll, Windows adds a manual-reset event
(`wake_source_win32.cpp`; `drain()` observes without consuming) to `MsgWaitForMultipleObjectsEx`,
and `ManualPlatform` uses `create_manual_wake_source()`. A burst of completions is one wake; the
wake ends the park and the next tick drains completions. A platform with no wake primitive returns
null from `create_wake_source` and keeps the bounded fallback. Measured wake-to-return latency on
X11 under Xvfb (`window_x11`, 20 trials, bursts of three wakes) is a median of 0.05 ms (max
0.07 ms); on Windows (`window_wait`) the median is 0.02 ms and the worst trial 0.04-17 ms across
runs, well under one pacer interval. The window-less tray group (`app_window_tray`) parks on the
platform wake.

### 1.3 Clipboard and OS service slots (implemented)

`include/tessera/hal/clipboard.hpp` (`tessera_hal_clipboard`) is the only clipboard surface UI code
sees; editable text never calls an OS API directly:

- `Clipboard::read_text()` / `write_text(std::string_view)` are UTF-8-only and return
  `std::expected` values. Both directions are bounded by `kMaxClipboardBytes` (64 KiB): a larger
  write fails with `TooLarge`, a larger native read fails with `TooLarge` rather than truncating.
  An empty clipboard reads as an empty string. Failure values are `Unsupported`, `Busy`,
  `TooLarge` and `Failed`; failures never throw and never block indefinitely.
- Each `hal::Platform` owns the process clipboard and lends it through `Platform::clipboard()`
  (ADR-142 landing 5); `create_memory_clipboard()` remains for tests and `MemoryClipboard` /
  `UnsupportedClipboard` are the value backends. There is no free native factory. Win32 implements
  `CF_UNICODETEXT` with bounded UTF-16 <-> UTF-8 conversion and a bounded `OpenClipboard` retry
  (at most 4 attempts with 1 ms between them, then `Busy`). Android has a cached
  `ClipboardManager` bridge (`nativeClipboardAttach`/`nativeClipboardChanged`); Linux/X11, Wayland
  and Web construct `UnsupportedClipboard`.
- `TrayHost` and `NotificationHost` (`include/tessera/hal/tray_host.hpp`,
  `notification_host.hpp`) are the process service slots; no OS implementation exists yet, so
  `Platform::tray()`/`notifications()` return null and report `TESSERA_PLATFORM_UNSUPPORTED` once
  per platform instance.
- The edit controller consumes only this seam (`EditController::set_clipboard` wires the Ctrl+C/X/V
  chords; the copy/cut/paste commands take a `Clipboard&`), so tests and headless hosts inject the
  in-memory backend.

### 1.4 Display topology and refresh (implemented, Windows/X11/Wayland)

`Platform::displays(span<DisplayInfo>)` fills the process's current topology (at most
`kMaxDisplays`); each `DisplayInfo` carries bounds, scale, `refresh_hz` and `refresh_hz_assumed`, HDR
and color gamut. The value rules (`kUnknownRefreshHz`, `sanitize_display_refresh_hz`,
`resolve_display_refresh_hz`, `refresh_hz_from_display_mode`) live in
[`refresh_rate.hpp`](../../include/tessera/hal/refresh_rate.hpp). Win32 `query_win32_displays` reads
GDI/DisplayConfig; X11 `query_x11_displays` and `x11_randr_monitors.*` use RandR 1.5; Wayland fills
from the shared `WaylandOutputs` registry. Android, Web and the stub report no topology and the
assumed appearance.

It is not a per-frame query: the window driver resolves `WindowOptions::refresh_hz` once at
creation from `Platform::displays()` plus `WindowMetrics::display` (an explicit option wins) and
re-reads topology once per tick after a display event (section 1.6). Display and appearance
changes also publish process-level `SystemEvent`s (section 4 and `os-events-v1.md`).

### 1.5 Cursor shape (implemented, Windows and Linux/X11)
`hal::Window::set_cursor(hal::CursorShape)` is the pointer-shape seam (window-chrome-v1.md section
8.5, issue #191); `supports_cursor()` says whether the platform can do it at all, and
`WindowMetrics::cursor` reports the shape the platform resolved, not the last request. `CursorShape`
is the app-visible intent (`Default` is the platform arrow, `Hidden` is CSS `cursor: none`) and the
platform decides its OS call: X11 creates a `cursorfont` glyph with `XCreateFontCursor`, caches it per
window and installs it with `XDefineCursor`; Win32 loads the stock `IDC_*` cursors and installs the
current shape from `WM_SETCURSOR` (the OS re-asserts the cursor after every non-client transition). The
call never blocks, throws or fails: an unsupported shape or platform leaves the pointer as it was, and
the app reports one `TESSERA_WINDOW_CURSOR_UNSUPPORTED`. The value names are pure
([`cursor.hpp`](../../include/tessera/hal/cursor.hpp) plus `src/hal/window/cursor.cpp`), so the
metrics dump and the app's mapping are testable without a display; the platform halves are
`src/platform/windows/window_cursor_win.*` and `src/platform/linux/window_cursor_x11.*`. Tests:
`window_cursor`, `window_cursor_fake`, `window_win32`, `window_x11`.

### 1.6 Display capabilities and normalized events (implemented, Windows and Linux/X11)

The first ADR-023 slice is `include/tessera/hal/os_event.hpp` (`OsEventType`, `OsEvent`,
`OsEventSequence`), `include/tessera/hal/display.hpp` (`WindowId`/`DisplayId`, `DisplayInfo`,
`Orientation`, `ColorGamut`, and the documented fallback helpers) and
`include/tessera/hal/event_reason.hpp`. The normative rules are in
[`os-events-v1.md`](../specs/os-events-v1.md) sections 2-3; this section records the shape.

`WindowMetrics` carries the capability half as plain values, with an "assumed" bit next to every one
the platform may not be able to measure: `display`, `refresh_hz`/`assumed.refresh_hz`,
`vrr`/`assumed.vrr`, `work_area`/`assumed.work_area`, `orientation`/`assumed.orientation`, plus
`multi_window` and `picture_in_picture`. The four bits share one byte (`DisplayAssumptions`) instead
of four separate `bool`s, because the metrics are copied into every event: the padding would
otherwise cost three bytes per copy. `kAssumedDisplayRefreshHz` (60) and `kAssumedDisplayScale` (1.0)
are the documented fallbacks (ADR-023 rule 7) and the flags are what stop a fallback being read as a
measurement. There is **no** separate `DisplayCapabilities` type: the metrics are the per-event
snapshot, copied with every event, so they stay cheap and allocation-free. The per-monitor topology
is the separate `DisplayInfo` list `Platform::displays()` fills (at most `kMaxDisplays`), re-read
once per tick after a `DisplayAdded`/`DisplayRemoved`/`DisplayChanged` event - never polled per frame.

`kWindowMetricsSizeBudget` (384 bytes) is a `static_assert` on `sizeof(WindowMetrics)`: the struct is
copied by the platform event ring, the pump path and `OsEvent`, so it is a hot-path cost in the same
way `kNodeSizeBudget` guards `Node`. It has headroom for a few more capability fields; growing past it
needs a deliberate decision rather than an accidental struct member.

`WindowEvent` gained `EventReason` and a monotonic `sequence`; `WindowEventType` gained
`RefreshRateChanged`, `WorkAreaChanged`, `DisplayAdded`, `DisplayRemoved`, `DisplayChanged` and
`ScaleChanged`. The window path is a projection of the `OsEvent` taxonomy: `os_event_type_for` maps
every enumerator (table-driven, so an unmapped one is a compile error), and the delivery order of
section 3 is derived from the mapped `OsEventType` rather than duplicated.

Platform halves, all of which only record:

- Windows (`src/platform/windows/window_display_win.*`, `window_display_messages_win.*`,
  `window_dpi_win.*`): `GetMonitorInfoW` + `EnumDisplaySettingsExW` + `GetDpiForMonitor` fill the
  metrics (work area, refresh, per-monitor scale, orientation) and `Platform::displays()`; the
  monitor device interface (`RegisterDeviceNotificationW`) plus `WM_DISPLAYCHANGE`/`WM_DPICHANGED`/
  `WM_SETTINGCHANGE` become the normalized events, and the process `Win32SystemWindow` hidden top-level
  window receives process-wide display/appearance broadcasts.
- Linux/X11 (`src/platform/linux/x11_display.*`, `x11_randr_monitors.*`, `platform_x11.cpp`):
  `_NET_WORKAREA` for the work area, RandR for the monitor list and the active CRTC's refresh;
  `Platform` selects `RRScreenChangeNotify`/`RRNotify` once on its one connection (with
  `XRRUpdateConfiguration` before any RandR read) and forwards process events to `SystemEvent`s.
- Wayland (`src/platform/linux/window_wayland_output.*`, `platform_wayland.cpp`): the shared
  `WaylandOutputs` table answers `displays()` and turns output add/change/remove batches into
  `SystemEvent`s; surface enter/leave stays per window.

The app driver (`src/app/window_lifecycle.cpp`) takes one metrics snapshot at the tick boundary,
follows a refresh change through the pacer's existing rate-change path (no stall, no swapchain
recreation), re-reads the topology once per tick, and drains `poll_system_events()` into
`LifecycleSink::on_system_events` (forwarded to `appfw::SystemEventBridge`). `SystemEvent`
(`include/tessera/hal/system_event.hpp`) is the process-level counterpart of `WindowEvent`: a
bounded 64-entry queue, one monotonic sequence, section-3 coalescing/order, and `inject_system_event`
for OS-free tests. The synthetic injector
(`include/tessera/hal/synthetic_events.hpp`) provides the deterministic scripts: resize/DPI storm,
display hotplug, scale change and refresh change.

Tests: `os_event` (the pure rules and the mapping) and `os_event_display` (the scripts through the
fake window). Both are OS-free and run on the Windows and Linux gating lanes; the real platform reads
are covered by `window_win32`/`window_x11`.

### 1.7 OS appearance: color scheme and reduced motion (implemented, Windows and Linux/X11)

Issue #187 completes the settings half of ADR-023 on Linux and adds the color-scheme half on both
platforms. The surface is `include/tessera/hal/appearance.hpp`:

- `ColorSchemePreference` (`Unspecified`, `Light`, `Dark`, `NoPreference`) and
  `AppearancePreference` (one color-scheme value plus a `reduced_motion` flag) are the normalized
  snapshot. `Unspecified` is the "the platform did not answer" value, distinct from the portal's
  `NoPreference` answer, and `AppearancePreference::assumed` carries one bit per field so a
  fallback can never be read as a measurement (ADR-023 rule 7). `resolve_color_scheme` applies the
  documented light fallback and reports whether it resolved or assumed.
- `Platform::appearance()` is the platform-neutral read. It returns the LAST measured snapshot, not
  a query: a platform with a settings source keeps the value current and raises a `SystemEvent` on
  a change, so the owner re-reads the accessor at that tick's boundary instead of polling. It is
  cheap and non-blocking (an atomic load in the Linux implementation), safe on the frame path.
- The change is the existing normalized path, not a bespoke callback: `WindowEventType::ThemeChanged`
  (new, mapping to the taxonomy's `ThemeChanged`) for a color-scheme change and the already-shipped
  `WindowEventType::SystemSettingsChanged` for the motion toggle. Both carry no value, exactly like
  the Win32 reduced-motion slice did, so no platform puts a preference inside a window event.
- ADR-020 holds: no D-Bus type, portal name or registry path appears in this header or in
  `Platform::appearance()`. The portal decode is `include/tessera/hal/portal_appearance.hpp`, which
  names the freedesktop interface only in comments; the values it decodes are the enums above.

Platform halves, both of which only record:

- **Windows** (`src/platform/windows/window_appearance_win.cpp`): `SPI_GETCLIENTAREAANIMATION` for
  reduced motion (the same query the pre-existing `app::system_prefers_reduced_motion` used) and
  `HKCU\...\Themes\Personalize\AppsUseLightTheme` for the color scheme. `WM_SETTINGCHANGE` with the
  `ImmersiveColorSet` area and `SPI_SETCLIENTAREAANIMATION` classify to `ThemeChanged` /
  `SystemSettingsChanged` (`window_display_messages_win.cpp`).
- **Linux/X11** (`src/platform/linux/appearance_portal.{hpp,cpp}`): the freedesktop settings portal.
  One worker thread owns one D-Bus connection (the in-tree client in `src/dbus`, shared with the
  AT-SPI2 bridge), calls `org.freedesktop.portal.Settings.Read` for
  `org.freedesktop.appearance`/{`color-scheme`, `enable-animations`}, subscribes to
  `SettingChanged`, and publishes each new snapshot into one atomic word. `poll_events` turns the
  watcher's compare-and-clear into the normalized event. The **fallbacks** are: the portal, then
  GTK's `settings.ini` (`$XDG_CONFIG_HOME/gtk-3.0/settings.ini`, `gtk-enable-animations` and
  `gtk-application-prefer-dark-theme`), then the documented light/motion-on default with both
  assumptions set. A session with no bus, no portal or a refused call therefore keeps the default
  and emits no event, which is what the CI box and a bare X session get.
  `enable-animations` is **inverted**: the portal reports whether animations are allowed, the HAL
  reports whether motion should be reduced.

The app half is `AppHost::set_appearance` (`src/app/host_appearance.cpp`). The motion flag goes
through the existing `set_reduced_motion` path (animations, springs, the scheduler, scroll
clamping), and a change to **either** preference re-resolves the SAME media-independent prepared
sheet against the new `MediaContext` (ADR-048's resolve step), rebuilds the style generation and
drops the paint cache — the same path a theme switch takes. Keying the rebuild on the resolved media
context moving at all, rather than on the color scheme alone, is what makes the acceptance hold for a
sheet whose only media rule is `@media (prefers-reduced-motion: reduce)`: a motion-only change used to
move `reducedMotion` while leaving that rule's applicability at its startup value. A change that only
flips an assumption bit resolves to the same context and therefore costs no rebuild.
`ui::style::with_appearance` is the one place the HAL snapshot becomes CSS (`prefers-color-scheme`,
`prefers-reduced-motion`), and `AppHost::media_context` exposes the result.
`WindowHost::apply_appearance` is the tick-boundary re-read the events drive, and a settings
broadcast that moved nothing costs one comparison and no frame.

Tests: `hal_appearance` (the normalized model, the packed handoff, the portal value mapping
including the inversion, the `Read`/`SettingChanged` decoders built with the real `MessageWriter`
including a big-endian body, and the GTK parser), `app_host_appearance` (the acceptance: `AppHost`
resolves the media queries from the startup appearance, `set_appearance` moves `reducedMotion` and
the media evaluation — including the motion-only case above, asserted through the cascade's resolved
background — and the fake window's `ThemeChanged`/`SystemSettingsChanged` seam), and
`appearance_portal` (the absent-bus fallback and the real GTK path under `XDG_CONFIG_HOME`). All
three are deterministic with no bus, socket, clock or desktop, so they run identically on the
Windows and Linux gating lanes. Not exercised: a live portal on a real desktop.

The portal is session-wide, not an X11 facility: `platform_x11.cpp` and `platform_wayland.cpp` each
own one process `detail::AppearanceState` watcher (`appearance_state.hpp`) and publish
`ThemeChanged`/`ReducedMotionChanged` as `SystemEvent`s at their pump boundary. Windows uses the
registry-backed preference query in `window_appearance_win.cpp` and its hidden system window.

## 2. Core types

```cpp
struct WindowMetrics {
    uint32_t logical_width = 0;
    uint32_t logical_height = 0;
    uint32_t physical_width = 0;
    uint32_t physical_height = 0;
    float dpi_scale = 1.0f;
    float refresh_hz = 60.0f;
    Rect safe_area;
    Rect work_area;
    Orientation orientation = Orientation::Landscape;
    bool focused = true;
    bool occluded = false;
    bool minimized = false;
    bool fullscreen = false;
    bool multi_window = false;
    bool picture_in_picture = false;
    DisplayId display = 0;
    FoldInfo fold;
};

struct DisplayInfo {
    DisplayId id;
    std::string name;
    Rect bounds;                 // compositor/logical coordinates
    Extent2D physical;
    float scale = 1.0f;
    float refresh_hz = 60.0f;
    bool hdr = false;
    ColorGamut gamut = ColorGamut::Srgb;
    bool primary = false;
    bool vrr = false;
};

struct PowerState {
    PowerSource source = PowerSource::Unknown;
    float battery_percent = -1.0f;
    bool battery_saver = false;
    ThermalState thermal = ThermalState::Unknown;
    bool screen_on = true;
    bool session_locked = false;
};
```

`WindowMetrics` is the only geometry/display contract the UI sees (the same struct is also shown in
[`window-resize.md`](window-resize.md) section 1 with different field types for logical size). `FoldInfo` is defined in
[`os-events-v1.md`](../specs/os-events-v1.md).

## 3. Interfaces (implemented, ADR-142)

The process-level shape is `hal::Platform` (`include/tessera/hal/platform.hpp`), implemented by
Win32, X11, Wayland, Android, Web, the stub and the deterministic `ManualPlatform`. The SDL-style
sketch below was superseded by this layer; the authoritative signatures are the headers, repeated
here in condensed form:

```cpp
class Platform {
public:
    virtual std::unique_ptr<Window> create_window(const WindowDesc&) = 0;
    virtual void set_client(LoopClient*) = 0;      // borrowed; outlives the loop
    virtual void run() = 0;                        // Owned mode; returns after stop()
    virtual PumpResult pump(double timeout_seconds) = 0; // one iteration; 0 polls only
    virtual bool supports_infinite_wait() const noexcept = 0;
    virtual void stop() noexcept = 0;              // any thread
    virtual void wake() noexcept = 0;              // any thread, idempotent
    virtual WakeHandle wake_handle() const noexcept = 0;
    virtual SourceId add_source(const EventSourceDesc&) = 0;
    virtual void remove_source(SourceId) noexcept = 0;
    virtual std::size_t displays(std::span<DisplayInfo>) const = 0;
    virtual AppearancePreference appearance() const noexcept = 0;
    virtual std::size_t poll_system_events(std::span<SystemEvent>) = 0;
    virtual bool inject_system_event(SystemEvent) = 0;
    virtual Clipboard& clipboard() noexcept = 0;
    virtual TrayHost* tray() noexcept;              // null; reports once
    virtual NotificationHost* notifications() noexcept; // null; reports once
};
```

`LoopClient` (`loop_client.hpp`), `PlatformDesc`/`LoopMode` (`platform_desc.hpp`),
`EventSourceDesc`/`WakeHandle` (`event_source.hpp`), `SystemEvent` (`system_event.hpp`),
`TrayHost`/`NotificationHost` (`tray_host.hpp`/`notification_host.hpp`), `Clipboard`
(`clipboard.hpp`) and `Window` (`window.hpp`) each have their own header. `Window` keeps only
surface and input: metrics, input/IME, cursor, chrome, native handle, `poll_events`, redraw, close
and live-resize callbacks. `rhi::Swapchain` owns GPU surface creation through `Device::create_swapchain`
with the opaque native handles `Window` reports; `Platform` owns the OS connection and window class.
Keep the interface small; add a method only when a real feature needs it (ADR-003's thin rule
applies to the HAL too).

## 4. Event delivery

```text
platform callback -> record raw event (no user code)
  -> normalize -> coalesce -> queue
  -> UI thread drains at tick/frame boundary (tick = one fixed-step update, [`game-loop.md`](game-loop.md))
  -> update metrics/state -> mark dirty -> wake loop if visible
```

- No layout, render, file I/O, or blocking wait inside a platform callback.
- Coalesce resize/move/DPI/refresh/pointer-move; never drop lifecycle/fold/power transitions.
- Delivery order is stable: lifecycle -> display/DPI -> fold -> input -> style/layout/paint.
- Unknown events are ignored with a diagnostic, never a crash.
- Deterministic mode injects synthetic events and does not call platform APIs.

## 5. Platform matrix

| Capability | Windows | X11 | Wayland | Android | Web (Wasm) | macOS |
|---|---|---|---|---|---|---|
| Process platform/loop | `Win32Platform`, `MsgWaitForMultipleObjectsEx` | `X11Platform`, `poll` on one `Display*` | `WaylandPlatform`, poll clamp | `AndroidPlatform`, wake CV | `WebPlatform`, `HostPumped` rAF | stubbed/planned |
| Unbounded idle | yes | yes | clamp 250 ms | yes (wake CV) | no (host-driven) | — |
| Window create/show | Win32 | Xlib/xcb | xdg-shell (implemented, #155) | Activity/native window | browser/window host | Cocoa |
| Resize/DPI | `WM_SIZE`, `WM_DPICHANGED` | `ConfigureNotify`, RandR | `xdg_toplevel.configure` + `ack` (scale 1.0 until fractional-scale lands) | `onConfigurationChanged`, `WindowMetrics` | browser resize | `NSWindowDelegate` |
| Display topology | DisplayConfig/GDI (`Platform::displays`) | RandR 1.5 (`Platform::displays`) | shared `WaylandOutputs` | empty/assumed | empty/assumed | `NSScreen` |
| Appearance | registry (`Platform::appearance`) | portal/GTK watcher | portal/GTK watcher | assumed | assumed | planned |
| System events | hidden top-level window: display/appearance | RandR + appearance `SystemEvent`s | output + appearance `SystemEvent`s | injection queue | injection queue | — |
| Clipboard (UTF-8 text) | Win32 `CF_UNICODETEXT` | unsupported stub | unsupported stub | cached ClipboardManager bridge | unsupported stub | deferred |
| Tray / notifications | `tray()`/`notifications()` null (reported once) | null | null | null | null | — |
| Power/thermal/fold | #1849 / no hinge API | logind/UPower planned | logind planned | `PowerManager`/Jetpack WM | host | `NSProcessInfo` |
| IME | TSF text store (`WM_IME_*` fallback) | XIM/IC | `zwp_text_input_v3` | `InputConnection` | browser IME | `NSTextInputClient` |

Wayland rows are implemented: one `wl_display` per process, window create/show/hide/close, the
configure/ack handshake, compositor-owned resize, activated/suspended lifecycle, a
`VK_KHR_wayland_surface` present surface, and the shared `WaylandOutputs`/appearance watchers, and `wl_seat` pointer + keyboard normalize into the input queue
(`window_wayland_seat.cpp`). The keyboard compiles the compositor's keymap with xkbcommon
(`window_wayland_xkb.cpp`): layout-level logical keys (a scancode with no `ui::KeyCode` on the
layout, such as a Cyrillic letter, falls back to its QWERTY position so shortcuts survive), `Text`
events with dead keys and Compose (`$XCOMPOSEFILE`, `~/.XCompose`, the locale table), none for
Ctrl/Alt/Super chords, modifiers and group from `wl_keyboard.modifiers`, and a runtime keymap swap.
Key repeat is client-side from `repeat_info` (`window_wayland_key_repeat.cpp`, a pure schedule on
the steady clock; the window's pump queues due repeats and the wait wakes for the next one; modifiers
and locks never repeat, focus loss cancels). libxkbcommon is optional at build time like libwayland
(no keymap reading without it: evdev scancodes, no `Text`). The fake-compositor tests cover all of
this; what needs a real compositor is the keymap a real seat sends, the user's real Compose table and
the real `repeat_info` values, which stay a manual check (#1075). `wl_touch` contacts normalize
through the X11 XI2 `TouchTracker` (stable ids, `PointerKind::Touch`, `wl_touch.cancel` and a
dropped capability cancel live contacts), and the pointer shape is `wp_cursor_shape_v1`
(`window_wayland_cursor.cpp`; the shape is re-sent with each `wl_pointer.enter` serial,
`Hidden` is a null-surface `wl_pointer.set_cursor`; no `wl_shm`, so a compositor without the
global reports `supports_cursor() == false`). Both are covered by the fake compositor
(`window_wayland_touch_cursor_tests.cpp`).

IME is `zwp_text_input_v3` (`window_wayland_text_input.cpp`, #1088), built only when
`wayland-protocols` ships the XML. The input is enabled on the compositor's `enter` (the HAL has
no "text field focused" call) and disabled on `leave`; `set_text_input_rect` becomes
`set_cursor_rectangle`, replayed on every enable because enable resets the compositor-side state.
Each `done` batch maps through the same pre-edit state machine as XIM
(`x11_ime_composition.hpp`): `CompositionStart`/`Update`/`End` with a byte caret, committed text
as `EditText` (split on character boundaries when longer than one payload) before the
`CompositionEnd`, and a focus loss closes an uncommitted pre-edit without committing it. A stale
`done` serial is still applied (dropping it would lose typed text). `Window::set_text_input_surrounding`
publishes the field's text (cut to the protocol's 4000 bytes around the caret) with byte cursor and
anchor, and `set_text_input_purpose` the content type (password adds the sensitive-data hint); both
are replayed on enable, and the change cause is `input_method` only for the update that follows an
IME commit or delete. `delete_surrounding_text` becomes `InputEventType::DeleteSurrounding`
(bytes before/after the caret) ahead of the batch's commit. The app does not yet publish the
field's text or consume the delete event (#1095 follow-up). The fake compositor covers all of this;
real IBus/fcitx5 behaviour is a manual check.

Pointer constraints and relative motion (#1089), `wp_presentation`, fractional scale, `xdg-decoration` and popups are follow-up items. The Wayland backend is optional at build time (`pkg-config` `wayland-client` +
`wayland-protocols` + `wayland-scanner`) and selected per session: `WAYLAND_DISPLAY` picks Wayland,
`DISPLAY` alone keeps X11 exactly as before.

No capability may be assumed. Missing data uses a documented fallback (60 Hz, scale 1.0, no
VRR, no HDR) and records the assumption in metrics.

## 6. Surface and swapchain handshake

```text
OS resize/DPI -> WindowMetrics
  -> renderer decides resize mode
  -> create new surface/swapchain (or offscreen target)
  -> keep old resources until in-flight frames retire
  -> swap render target
  -> request one frame
```

- Zero-size/minimized: do not create a target; mark pending.
- Live resize: coalesce; follow `resizeMode` (`live`, `deferred`, `adaptive`).
- Wayland: never draw before `ack_configure`; the compositor owns the size.
- Windows: use the `WM_DPICHANGED` suggested rect; do not fight the modal resize loop.
- X11: `_NET_WM_SYNC_REQUEST` is a hint; never block waiting for it.
- Old swapchains/targets retire only after their frames-in-flight complete.

See [`window-resize.md`](window-resize.md) for the state machine and
[`async.md`](async.md) for the no-blocking rules.

## 7. Threading

- HAL event polling and UI mutation happen on the UI thread.
- Platform callbacks may run on OS threads; they only enqueue normalized events.
- Surface creation/destruction may block in the OS/GPU driver; do it off the hot path and
  outside layout/paint.
- Never call `vkDeviceWaitIdle`/`vkWaitForFences` indefinitely on the UI thread.
- Worker tasks never touch the scene graph or window handles.

## 8. Errors and diagnostics

- A missing platform feature degrades; it does not crash the app.
- Surface/device loss is reported as a recoverable event; the runtime recreates resources.
- Every fallback (60 Hz/1.0 scale/no VRR) is recorded in metrics.
- Validation-layer errors are diagnostics in debug builds.
- Platform-specific errors are translated to Tessera error codes; raw OS codes are attached
  for debugging and redacted from user-facing messages.

## 9. Tests

- Synthetic event scripts per platform: resize, DPI, display hotplug, refresh/VRR, fold,
  suspend/resume, lock/unlock, IME, power/thermal.
- A fake platform for unit tests: deterministic `ManualPlatform`/`Window` doubles.
- Timer seam: pure boundary math, prompt return for past deadlines, and a non-decreasing clock,
  without real sleeps for scheduling assertions.
- Golden mode (deterministic reference-image tests, [`golden-tests-v1.md`](../specs/golden-tests-v1.md)) never calls platform APIs.
- Platform smoke tests run in CI on Windows and Linux (the only platforms with a build in AGENTS.md Definition of done).
- Multi-monitor/DPI and fold sequences are explicit test fixtures.

## 10. Current status

- `src/hal/timer/` is implemented (`tessera_hal_timer`): monotonic clock + bounded idle wait.
- `src/hal/clipboard/` is implemented (`tessera_hal_clipboard`): UTF-8 text seam bounded at 64 KiB
  with `MemoryClipboard`/`UnsupportedClipboard` backends, the Win32 `CF_UNICODETEXT` backend and
  the Android cached bridge; `Platform::clipboard()` owns the process instance.
- `src/hal/window/` provides `tessera_hal_window` (window surface/input and metrics) and
  `src/hal/platform/` provides `tessera_hal_platform` (`hal::Platform`, `ManualPlatform`, factory).
  The Win32 window lives in `src/platform/windows/window.cpp`; X11 in
  `src/platform/linux/window.cpp`; Wayland in `window_wayland.cpp` + `window_wayland_shell.cpp`
  (generated xdg-shell client code). On Linux `make_linux_platform` chooses per session:
  `TESSERA_WINDOW_BACKEND=x11|wayland` pins; otherwise `WAYLAND_DISPLAY` with the Wayland backend
  compiled in selects Wayland, X11 follows, then the stub. Window creation, normalized
  resize/DPI/focus/close events, owner-thread destruction and the platform loop are covered by
  `window_win32`/`window_wait` on Windows, `window_x11` on Linux (skipped without `DISPLAY`),
  `window_wayland` and `platform_loop` on every lane.
- Wayland: `WaylandPlatform` owns one `wl_display` per process; the backend binds `wl_compositor`,
  `xdg_wm_base`, `wl_seat` (pointer, keyboard, touch) and the shared `wl_output` registry, supports
  xkbcommon keymaps + Compose, `zwp_text_input_v3` IME, cursor shape (`wp_cursor_shape_v1`) and
  `VK_KHR_wayland_surface` present through the same bounded swapchain path. Tests: the
  `window_wayland*` suites against the in-process fake compositor and `vulkan_swapchain_wayland`
  under headless weston. Fractional scale, decorations and popups remain follow-ups.
- Full-screen and the custom-caption seam (issue #232) are implemented on Win32 and X11.
  `include/tessera/hal/fullscreen.hpp` is the platform-neutral `FullscreenState` bookkeeping (a
  repeated request is a no-op, the pre-enter outer bounds are recorded once and consumed on exit, a
  mode the user changed outside the app is folded in), and every backend returns the resolved mode
  in `WindowMetrics::fullscreen` rather than the last request. The platform halves are
  `src/platform/windows/window_fullscreen_win.*` (borderless window over the current monitor,
  `WINDOWPLACEMENT` saved and reapplied) and `src/platform/linux/window_fullscreen_x11.*` (EWMH
  `_NET_WM_STATE_FULLSCREEN` via ClientMessage, mode read back from `_NET_WM_STATE`, unsupported when
  `_NET_SUPPORTED` does not advertise it). `include/tessera/hal/caption.hpp` carries the
  `CaptionRegionKind`/`CaptionRegion` contract the framework publishes through
  `Window::set_caption_regions` and the platform resolves to its OS hit-test answer
  (`src/platform/windows/window_caption_win.*`; X11 stores and reports the list but has no
  client-side decoration yet), with `WindowMetrics::caption_regions` reporting the same list and an
  empty list as the system-chrome default. Tests: `window_fullscreen`, `window_fullscreen_fake`,
  `window_win32`; contract in
  [`window-chrome-v1.md`](../specs/window-chrome-v1.md) section 8.4 and section 8.1.
- Pointer shapes (issue #191) are implemented on Win32 and X11; see section 1.5. `CursorShape` and
  `WindowMetrics::cursor` are the HAL surface, the platform halves are
  `src/platform/windows/window_cursor_win.*` (stock `IDC_*` cursors, `WM_SETCURSOR`) and
  `src/platform/linux/window_cursor_x11.*` (`XCreateFontCursor` cached per window, `XDefineCursor`),
  and the app's change-only request plus its one-shot diagnostic live in `src/app/window_cursor.*`.
  Tests: `window_cursor`, `window_cursor_fake`, `window_win32`, `window_x11`.
- Platform `VkSurfaceKHR`/swapchain paths live in `src/rendering/backend/vulkan/src/` and are
  created through `Device::create_swapchain` with the opaque `native_window` (HWND), or
  `native_display` + `native_window` (`Display*` + `Window` on X11, `wl_display*` + `wl_surface*` on
  Wayland) handles supplied by the HAL. `DeviceDesc::surface` (`rhi::SurfacePlatform`) is the
  additive RHI 1.4 field that tells the device which family the window belongs to: `Auto` resolves
  from the session environment exactly like `create_platform()`/`Platform::create_window()` (Wayland first, then X11), while an
  explicit value pins it; the window driver passes the HAL window's own family, so a Linux build
  with both backends never builds the wrong surface. Win32, Xlib and Wayland are implemented; other
  configurations report `NotSupported`. The Xlib smoke test runs under Xvfb with lavapipe and the
  Wayland one under headless weston with lavapipe.
- B1 is offscreen; the B3 window/swapchain path is Windows + Linux/X11 + Linux/Wayland. Remaining
  B3 slices are swapchain-image render targets, per-image frames-in-flight synchronization, live
  resize/device-loss policy, runtime/pacer integration, and the Wayland follow-ups listed above
  (input, IME, fractional scale/display data) (macOS via
  [ADR-010](../../decisions/ADR-010-macos-via-moltenvk-deferred.md); Android per
  [`mobile-integration.md`](mobile-integration.md)).
- X11 limitations in this slice: input is the **core protocol plus an X input method** (pointer,
  wheel and key events through `set_input_queue`, translated by `src/platform/linux/x11_input*.cpp`
  with the mapping rules in `x11_input_translation.cpp`; see [`input.md`](input.md)). Text comes
  from the window's XIC (`Xutf8LookupString`): dead keys, compose sequences and text committed by
  an input method (ibus, fcitx) arrive as `Text` events, and a dead key is still a key event that
  types nothing. Every event goes through `XFilterEvent` first; with no input-method server the
  built-in `@im=none` method still composes. A window left at the `C` locale gets `C.UTF-8` for
  `LC_CTYPE` only. `MappingNotify` refreshes Xlib's keymap, so a layout switch applies to a
  running app. XInput2 (smooth scroll, touch, pen) and client-side pre-edit
  (`XIMPreeditCallbacks`) are translated in `x11_xi2*.cpp`; `Window::set_text_input_rect` anchors the
  candidate window via `XNSpotLocation` (`x11_ime_spot.*`; the window driver publishes the focused field's caret rect after every input pump, `src/app/window_text_input_rect.*`). Only the built-in
  method is tested, not a real ibus or fcitx server. Tests: `window_x11_input` sends
  synthetic events with `XSendEvent`; `window_x11_real_input` drives the window through the XTEST
  extension (what `xdotool` uses) so the X server itself generates the pointer, wheel, key and
  focus events (verified under Xvfb on Linux; it skips without `DISPLAY` or libXtst). There is
  no occlusion/minimize signal; RandR 1.5 supplies display topology, refresh and hotplug (§1.4,
  §1.6), while DPI falls back to the global `Xft.dpi` heuristic (96). Wayland is a separate backend
  (issue #155). See [`window-resize.md`](window-resize.md) §0.
- Pointer capture (issue #1096): `include/tessera/hal/pointer_capture.hpp` defines `PointerCaptureMode`
  (None, Confine, Lock); `Window::set_pointer_capture()` returns false when unsupported (the default) and
  `WindowMetrics::pointer_capture` reports the resolved mode. Only the fake window implements it so far
  (`window_pointer_capture_fake`). Still open: relative-motion delivery (`InputEvent` has no delta), Win32
  (ClipCursor + raw input), X11 (XGrabPointer + XI2 raw motion), Wayland (`zwp_pointer_constraints_v1`,
  `zwp_relative_pointer_v1`, #1089).
- Mobile/foldable support follows [`os-events-v1.md`](../specs/os-events-v1.md).
