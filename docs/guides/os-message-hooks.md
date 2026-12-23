# OS message hooks: typed events and the raw filter

Issue #1849 gives an app two layers for operating-system notifications:

- **Typed events** are portable and normalised. Most apps need only this layer.
- **The raw filter** is a per-window escape hatch that sees the platform's own message before
  Tessera handles it. It is deliberately non-portable.

`native_handle()` is a third, narrower route for renderer integration; it is not an event hook.

## Typed events (portable, preferred)

The normalized event taxonomy is [`os-events-v1.md`](../specs/os-events-v1.md); the app-facing
observable is `tessera::appfw::SystemEventBridge`
([`include/tessera/appfw/system_event_bridge.hpp`](../../include/tessera/appfw/system_event_bridge.hpp)).
The app scope owns one bridge and hands it to `Application::set_system_event_bridge`; each tick the
application publishes the platform's drained, coalesced and section-3-ordered `hal::SystemEvent`s.
Subscribers use the same `Observable<T>` path as every other app service, so a notification
coalesces to one scheduler flush and nothing runs inside the platform callback.

`events()` is the complete tick. The typed cells are slices of the same tick:

| Cell | Class | `OsEventType`s |
| --- | --- | --- |
| `devices()` | device arrival/removal | `DisplayAdded`, `DisplayRemoved` |
| `power()` | power and sleep | `PowerSourceChanged`, `BatterySaverChanged`, `ThermalStateChanged`, `Suspend`, `Resume`, `ScreenOff`, `ScreenOn` |
| `session()` | session lock | `SessionLocked`, `SessionUnlocked` |
| `display()` | display configuration | `DpiChanged`, `ScaleChanged`, `OrientationChanged`, `DisplayChanged`, `DisplayModeChanged`, `RefreshRateChanged`, `VrrChanged`, `HdrChanged`, `ColorGamutChanged`, `SafeAreaChanged`, `WorkAreaChanged` |
| `input_devices()` | raw input devices | `InputDeviceChanged` |
| `environment()` | persisted environment variables (Windows) | `EnvironmentChanged` |

`system_event_class(OsEventType)` is the pure, total mapping. A cell is set only when the tick
contains its class, so a tick with no event of that class does not notify its observers. Each cell
holds up to `kMaxTypedSystemEventBatch` events of its class; a larger burst keeps the earliest and
the full `events()` batch still has every event.

Two gaps are honest rather than hidden. Camera devices are not in the OS-event taxonomy: the
capture service's `devices()` observable is their source (`include/tessera/appfw/capture_pipeline.hpp`).
USB arrival/removal has no normalised producer yet, so nothing publishes it today; when a backend
gains one it should map to the existing taxonomy rather than add a parallel event path.

Use typed events for anything that is state or policy: suspend/resume, a lock screen, a monitor or
input device appearing, a refresh-rate change. They compile on every platform, they cannot leak an
OS message into UI code, and they satisfy the determinism rule (a test scripts them with
`hal::ManualPlatform::inject_system_event` or `hal::SyntheticEventInjector` on any OS, including a
runner with no display).

## The raw filter (non-portable escape hatch)

When an app needs a platform facility the taxonomy does not model - a custom window message, a
compositor protocol event, a vendor driver message - it can install a per-window filter:

```cpp
#include "tessera/hal/window.hpp"

tessera::hal::Window* native = host.window(); // borrowed; null on a headless/offscreen host
if (native != nullptr && native->supports_raw_event_filter()) {
    native->set_raw_event_filter(&my_filter, &my_state);
}
```

`RawEventFilter` is `bool (*)(void* user, const RawOsEvent&)`. Returning `true` consumes the event:
Tessera never sees it. `RawOsEvent` is opaque but platform-tagged:

| `system` | `event` points at | `type` |
| --- | --- | --- |
| `WindowSystem::Win32` | `const MSG*` | `MSG::message` |
| `WindowSystem::Xlib` | `const XEvent*` | `XEvent::type` |
| `WindowSystem::Wayland` | never called (unsupported today) | - |

For Win32 the `MSG` inside `WndProc` carries `hwnd`, `message`, `wParam` and `lParam`; `time` and
`pt` are not available there and are zero. A Win32 filter therefore looks at the usual
`WM_*` constants and should call `DefWindowProc` itself (or return `false`) for anything it does not
own. On X11 the filter sees the whole `XEvent` before the process observer and before the window's
own handler, so it can inspect `xclient.message_type`, `xkey.keycode`, and so on.

Rules the filter must follow:

- It runs on the window's own thread, inside the platform pump. It must not block and must not call
  back into the window it is filtering.
- It sees every message, including ones Tessera would otherwise handle. Consume narrowly: check
  `system`, `type` and the payload. A broad `return true` silently breaks normal input, resize and
  close handling.
- A consumed message is not delivered as a typed event either. The X11 test in
  `tests/unit/window_x11_raw_filter_tests.cpp` asserts the coexistence property directly: a consumed
  `WM_DELETE_WINDOW` `ClientMessage` never becomes `WindowEventType::Close`, while the same message
  after clearing the filter still does. The Win32 equivalent lives in
  `tests/unit/window_win32_tests.cpp` and runs on the Windows CI lane.
- Clear the filter (`set_raw_event_filter(nullptr)`) before `user` dies, and before the window is
  destroyed.

Wayland reports `supports_raw_event_filter() == false`. libwayland's public API dispatches protocol
callbacks from `wl_display_dispatch_pending` with no per-event intercept, so a filter there would be
a partial, misleading hook. On Wayland use the typed cells, or take `native_handle()` and run a
connection the app owns; do not add a parallel hook inside the backend.

## `native_handle()` guidance

`hal::Window::native_handle()` returns `NativeWindowHandle { void* display; void* window; }` for
renderer/swapchain integration: Win32 `HWND`, X11 `Display*` + `Window`, Wayland `wl_display*` +
`wl_surface*`. It is borrowed, opaque and valid only until the window is destroyed.

- It is not an event route. Do not poll it, subclass the window behind Tessera's back, or install a
  second `WndProc`/event handler on it; use the typed cells or the raw filter so the window has one
  owner.
- Do not retain it across a window teardown or a device-lost recovery; re-read it from the current
  window.
- Only the platform/renderer layer may interpret the fields. UI, scene and behavior code keep
  reading `WindowMetrics`, which is the portable snapshot (ADR-020).
- `host.window()` itself is a borrow and may be null (headless or a platform with no window
  backend); check it before installing a filter or reading a handle.

## Testing an app's hook

- Typed events: inject with `hal::ManualPlatform::inject_system_event` (named scripted sequences are
  in `include/tessera/hal/synthetic_events.hpp`), pump one tick and flush the scheduler. No window,
  clock or OS call is involved.
- The raw filter: exercise it on X11 under Xvfb (`window_x11_raw_filter` in
  `tests/unit/CMakeLists.txt`) and on Windows in the `window_win32` lane. The filter's own state
  should be a plain counter so the callback stays allocation-free, exactly as the tests do.

Related: [ADR-142](../../decisions/ADR-142-process-platform-layer.md) (the process platform owns
the event ring), [`os-events-v1.md`](../specs/os-events-v1.md) (the taxonomy and delivery order), and
[`hal.md`](../design/hal.md) (the seams and their ownership).
