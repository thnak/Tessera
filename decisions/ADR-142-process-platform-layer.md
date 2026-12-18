# ADR-142: A process-level platform layer owns the event loop, displays, system events and OS services; `hal::Window` keeps only surface and input

- Status: Accepted (owner, 2026-12-16, issue [#1853](https://github.com/thnak/Tessera/issues/1853)).
  Landing 1 (seam and stub: `platform.hpp`, `loop_client.hpp`, `system_event.hpp`, `platform_desc.hpp`,
  `event_source.hpp`, the headless `hal::ManualPlatform`), Landing 2 (the loop switch: Win32,
  X11, Wayland, Android and Web platforms, `WindowDevice` as `LoopClient`, `WindowHost::run` as a
  one-window group, removed per-window wait/wake and free `create_window`) and Landing 3 (displays
  and appearance: `Platform::displays`/`appearance`, the one portal/registry source and display
  topology subscriptions per process, removed `Window::displays`/`display_refresh_hz`/`appearance`,
  `window_impl` reading the platform) and Landing 4 (system events: the shared bounded
  `SystemEventQueue` and `Platform::inject_system_event` on every platform, the Win32 message-only
  window for display/appearance broadcasts, X11 RandR and Wayland `wl_output`/appearance watchers
  publishing `SystemEvent`, `LifecycleSink::on_system_events` drained at the tick boundary and the
  `appfw::SystemEventBridge` observable for services) have landed on main. Landings 5 and 6 remain;
  section 6 orders them.
- Date: 2026-12-16
- Area: platform
- Issues: #228, #1840, #1853
- Amends: ADR-020, ADR-050
- Evidence: Accepted (owner, 2026-12-16); landings 1-4 are on main in [platform_caps.hpp](../include/tessera/platform/platform_caps.hpp), [platform_loop_tests.cpp](../tests/unit/platform_loop_tests.cpp), [system_event_bridge_tests.cpp](../tests/unit/system_event_bridge_tests.cpp) and the platform sources; landings 5-6 remain.
- Related: [ADR-020](ADR-020-window-resize-and-lifecycle.md) (window resize and lifecycle; amended by
  section 8), [ADR-050](ADR-050/README.md) (application framework; answer 3 "one loop and one device",
  amended by section 8), [ADR-021](ADR-021-async-runtime.md) (never block the UI thread),
  [ADR-018](ADR-018-dirty-rendering-and-frame-pacing.md) (idle and pacing),
  [ADR-023](ADR-023-os-event-normalization-and-foldables.md) (display capabilities and normalized OS
  events), [ADR-024](ADR-024-native-first-boundaries.md) (native-first),
  [`hal.md`](../docs/design/hal.md) (sections 1.2 and 3), [`multi-window.md`](../docs/design/multi-window.md)
  (the same rule applied to the GPU device, #228), [`tray-apps.md`](../docs/design/tray-apps.md),
  [`os-events-v1.md`](../docs/specs/os-events-v1.md). Tracking: [#1840](https://github.com/thnak/Tessera/issues/1840).
  Waiting on this ADR: [#1852](https://github.com/thnak/Tessera/issues/1852), [#1847](https://github.com/thnak/Tessera/issues/1847), [#1849](https://github.com/thnak/Tessera/issues/1849).
- Terms: **platform** = the one per-process object that owns what belongs to the process and not to a
  window. **Loop** = the platform's wait-and-dispatch cycle. **Source** = anything the loop can wait
  on (a window's OS queue, a wake, a timer, an fd or handle). **Host-pumped** = the embedding
  application, not Tessera, owns the OS loop and calls into Tessera. **Parity gate** = section 5.
- History: Accepted (owner, 2026-12-16, issue [#1853](https://github.com/thnak/Tessera/issues/1853)). Landing 1 (seam and stub: `platform.hpp`, `loop_client.hpp`, `system_event.hpp`, `platform_desc.hpp`, `event_source.hpp`, the headless `hal::ManualPlatform`), Landing 2 (the loop switch: Win32, X11, Wayland, Android and Web platforms, `WindowDevice` as `LoopClient`, `WindowHost::run` as a one-window group, removed per-window wait/wake and free `create_window`), Landing 3 (displays and appearance: `Platform::displays`/`appearance`, the one portal/registry source and display topology subscriptions per process, removed `Window::displays`/`display_refresh_hz`/`appearance`, `window_impl` reading the platform) and Landing 4 (system events: shared bounded `SystemEventQueue`, `inject_system_event` on every platform, Win32 message-only window, X11 RandR/Wayland `wl_output` watchers, `LifecycleSink::on_system_events`, and the observable `appfw::SystemEventBridge`) have landed on main. Landings 5 and 6 remain; section 6 orders them.

## Context

`hal::Window` is the only entry point to the OS. Checked on `main` 859e1b40f:

| Concern | Where it lives today | File |
|---|---|---|
| Event pump and idle wait | `Window::poll_events`, `wait_for_events(timeout)`, `supports_infinite_wait()` | [`window.hpp`](../include/tessera/hal/window.hpp) (500 lines, at the hard limit) |
| Cross-thread wake | `Window::set_wake_source`/`wake_source`; `hal::WakeSource` (eventfd / Win32 event) | [`wake_source.hpp`](../include/tessera/hal/wake_source.hpp), `src/hal/window/wake_source_*.cpp` |
| Wait slicing | `wait_for_events_until(window, deadline)` | `window_wait.hpp` |
| Displays | `Window::displays(span<DisplayInfo>)`, `display_refresh_hz()` | `window.hpp`, `display.hpp`, `src/platform/*/x11_display.cpp`, `window_display_win.cpp`, `window_wayland_output.cpp` |
| Appearance | `Window::appearance()`; portal/GTK source on Linux, registry on Windows | `appearance.hpp`, `src/platform/linux/appearance_portal.cpp`, `window_appearance_win.cpp` |
| OS handles | `native_handle()`, `accessibility_host_handle()` | `window.hpp`, [`accessibility_host.cpp`](../src/app/accessibility_host.cpp) |
| Clipboard | free factory beside the window (`hal::Clipboard`, `src/hal/clipboard/`, `clipboard_win32.cpp`) | [`clipboard.hpp`](../include/tessera/hal/clipboard.hpp) |
| Tray, notifications | no HAL seam; a tray app is a window-less `WindowDevice` group | `src/appfw/notification_service.cpp`, [`tray-apps.md`](../docs/design/tray-apps.md) |

Per-window OS connections follow from that: each X11 window calls `XOpenDisplay`
(`src/platform/linux/window.cpp`), each Wayland window calls `wl_display_connect`
(`window_wayland_dispatch.cpp`), and each Win32 window registers its class and waits with
`MsgWaitForMultipleObjectsEx` over its own handle list (`window_wait_win.cpp`). The sizes show the
weight carried by the window class: Win32 `window.cpp` 605 lines, Linux X11 `window.cpp` 736,
`window_wayland.cpp` 500, `window_android.cpp` 492 (the first two are already past the 500-line hard limit).

The app loop is therefore "wait on a window", and there are **two** loops:

- `WindowHost::Impl::run` ([`window_run.cpp`](../src/app/window_run.cpp), 396 lines) parks on its own
  window through `Impl::idle` and `wait_for_events_until`.
- `WindowDevice::run_windows` ([`window_device.cpp`](../src/app/window_device.cpp), 421 lines) is the
  group loop of #228 and #181: it pumps every window, then parks on `next_wait_seconds()`. With a
  window it waits on none of them (it calls `hal::wait_until_seconds` or the group's
  `WakeSource::wait_until`), so a multi-window app does not park on the OS queue at all, and the
  window-less (tray) case needed its own fix to avoid spinning.

`WindowDevice` already fixed the same mistake for the GPU: each window used to own a device and a
blocking `run()` ([`multi-window.md`](../docs/design/multi-window.md) section 1). The event loop and the
OS services still have the old shape. The symptoms, each an open issue:

- [#1852](https://github.com/thnak/Tessera/issues/1852) external event loop: no loop exists apart from a window.
- [#1847](https://github.com/thnak/Tessera/issues/1847) embedding: the host owns the message pump, `hal::Window` assumes it does.
- [#1849](https://github.com/thnak/Tessera/issues/1849) OS events: device, power, session and display
  configuration belong to no window (udev/logind fds on Linux, a message-only window on Win32).
- Tray, headless and window-less apps, and "which window does a multi-window app wait on".

The target shape was already sketched, but never built, in [`hal.md`](../docs/design/hal.md) section 3
(`WindowSystem` with `create_window`, `displays`, `poll_events`). That name is taken by the
`hal::WindowSystem` enum (Win32/Xlib/Wayland/Android), so this ADR names the object `Platform`.

## Decision

Owner decisions of 2026-12-16 (issue #1853), recorded as given:

1. A **process-level platform layer** owns the event loop and event sources (one wait over all
   windows, the wake, timers and arbitrary fd/handle sources; `run()` and `pump()`/`run_once(timeout)`
   for a host loop; host-pumped mode for embedding), displays and appearance, system events (device
   arrival/removal, power and sleep, session lock, display configuration) and the window-less OS
   services (clipboard, tray, notifications).
2. After the refactor `hal::Window` keeps only **surface and input**: metrics, input translation, IME,
   cursor, chrome, native handle.
3. **Replace wholesale behind a parity gate**: merge when every golden is byte-identical, the idle
   tests still show zero presents and zero wakeups, and the benchmarks are not slower. No old and new
   path in parallel on `main`.

The sections below turn those into types and rules. Nothing in them adds a decision the owner did not
make; where the issue is silent, section 9 records the conservative reading.

### 1. The name and the public types

The object is `hal::Platform` (`include/tessera/hal/platform.hpp`). The platform backends of
`src/platform/<os>/` implement it; UI and rendering code see only the interface, as with `Window`.

```cpp
namespace tessera::hal {

enum class LoopMode : std::uint8_t {
    Owned,      // Tessera owns the OS loop: run() blocks until stop()
    HostPumped, // the host owns it and calls pump(); Tessera never blocks past the timeout
};

struct PlatformDesc {
    LoopMode mode = LoopMode::Owned;
    // Headless/test: no OS connection, deterministic clock and injectable events (section 4).
    bool headless = false;
};

// What the loop asks of the app each iteration. Implemented once, by WindowDevice (the group loop).
class LoopClient {
public:
    virtual ~LoopClient() = default;
    // Run one app iteration: input, timers, completions, frames. Returns true when the client wants
    // another iteration at once (a frame is due), false when it is settled.
    virtual bool tick() = 0;
    // Seconds until the client next needs a tick, runtime::kNoDeadline (infinity) when settled.
    [[nodiscard]] virtual double next_deadline_seconds() = 0;
};

class Platform {
public:
    virtual ~Platform() = default;

    // --- windows (surface and input only) ---
    [[nodiscard]] virtual std::unique_ptr<Window> create_window(const WindowDesc&) = 0;

    // --- the loop ---
    virtual void set_client(LoopClient*) = 0;           // borrowed; outlives the platform's loop
    virtual void run() = 0;                             // Owned mode; returns after stop()
    [[nodiscard]] virtual PumpResult pump(double timeout_seconds) = 0; // one iteration; 0 = poll only
    [[nodiscard]] virtual bool supports_infinite_wait() const noexcept = 0;
    virtual void stop() noexcept = 0;                   // any thread
    virtual void wake() noexcept = 0;                   // any thread, idempotent
    [[nodiscard]] virtual WakeHandle wake_handle() const noexcept = 0; // fd / HANDLE for a host loop
    virtual SourceId add_source(EventSourceDesc) = 0;   // fd or handle readable -> callback tick
    virtual void remove_source(SourceId) noexcept = 0;

    // --- displays and appearance (moved off Window) ---
    [[nodiscard]] virtual std::size_t displays(std::span<DisplayInfo>) const = 0;
    [[nodiscard]] virtual AppearancePreference appearance() const noexcept = 0;

    // --- system events (section 4) ---
    virtual std::size_t poll_system_events(std::span<SystemEvent>) = 0;

    // --- window-less OS services (section 5 of the design note) ---
    [[nodiscard]] virtual Clipboard& clipboard() noexcept = 0;
    [[nodiscard]] virtual TrayHost* tray() noexcept { return nullptr; }
    [[nodiscard]] virtual NotificationHost* notifications() noexcept { return nullptr; }
};

[[nodiscard]] std::unique_ptr<Platform> create_platform(const PlatformDesc&);

} // namespace tessera::hal
```

`PumpResult` is `{events_dispatched, next_deadline_seconds}`: the deadline is what #1852 hands to a
host so it can sleep correctly. `WakeHandle` is `{int fd; void* os_event;}`, the two values
`hal::WakeSource` already exposes (`file_descriptor()`, `os_event()`); `WakeSource` itself is kept and
becomes a private member of every platform. Signatures above fix the shape, not the spelling: the
slice that lands each header may adjust names in review, never ownership or thread rules.

Header budget: `platform.hpp` holds `Platform` only; `LoopClient`, `PlatformDesc`/`LoopMode`,
`SystemEvent`, `EventSourceDesc` and `TrayHost`/`NotificationHost` each get their own header (one
primary type per header, [code-style.md](../docs/guides/code-style.md)).

### 2. Ownership and thread model

- **One platform per process**, created by the app entry (`Application`, or the driver for a
  stand-alone window) on the **UI thread** and destroyed on it after every window. It owns the OS
  connection: the X11 `Display*`, the `wl_display`, the Win32 window class and the message-only
  window, the Android looper, the Web host. Windows borrow it.
- **Windows are created through `Platform::create_window`**; the free `hal::create_window` is
  deleted. A window is created, driven and destroyed on the platform's thread, the rule every backend
  already states.
- **The loop runs on the UI thread and is the only thing that ever waits.** `run()` is a loop of
  `pump(timeout)`; `pump` does one wait over every source, drains the OS into each window's
  normalized event queue (no user code runs from the wait, the rule of [`hal.md`](../docs/design/hal.md)
  section 1.2), calls `LoopClient::tick()` while it answers "again", and returns.
- **Idle is one unbounded OS wait.** When `next_deadline_seconds()` is infinite the platform blocks
  in a single `MsgWaitForMultipleObjectsEx(INFINITE)` / `poll(-1)` / (Android) the joined wake over the
  windows' sources, the wake, timers and registered fds. A platform that cannot express an unbounded
  wait (today Wayland, and stubs) keeps the `kMaxIdleWaitSeconds` clamp and reports it through
  `Platform::supports_infinite_wait()`, so the claim "unbounded on every platform that supports it"
  stays testable. The slicing of `wait_for_events_until` (50 ms slices, `window_wait.hpp`)
  is deleted: the platform waits to the exact deadline with its native timeout.
- **`wake()` is the only cross-thread call** besides `stop()`. It is the existing `WakeSource`
  contract: idempotent, a burst is one wake, the next tick drains the completion queue on the UI
  thread. The completion queue's wake, today installed per window by `WindowDevice::set_completion_wake`
  and `join_wake`, is installed once on the platform.
- **Timers** stay `runtime::TimerQueue` (the app's), reported to the platform only as the deadline in
  `next_deadline_seconds()`. The platform does not grow a second timer system; `add_source` exists for
  fds and handles an embedder or a service needs the loop to wait on.
- **Host-pumped mode** (`LoopMode::HostPumped`): `run()` is not available. The host calls
  `pump(timeout)`; Tessera never blocks past `timeout` and never past `next_deadline_seconds()` when
  that is smaller. On Win32 the host's own message pump dispatches into Tessera's window procedures,
  so `pump` only drains already-recorded events and runs ticks. The wake handle is signalled when
  Tessera needs a tick (input, timer, async completion, animation deadline). The public `run_once`
  and wake-handle API for apps, and the child-window creation, are #1852 and #1847; this ADR only
  guarantees that `pump` is the unit `run` is built from, so no second code path exists to embed.
- **No platform object in UI code.** UI, style, layout and animation code never include
  `platform.hpp`; `AppHost` gets `WindowMetrics`, `AppearancePreference` and display snapshots through
  the same value types as today, now sourced from the platform by `WindowHost`.

### 3. What moves, what stays, what is deleted

| Today | After |
|---|---|
| `Window::wait_for_events`, `supports_infinite_wait`, `set_wake_source`, `wake_source` | Deleted from `Window`; `Platform::pump/run/wake`, `supports_infinite_wait` |
| `hal::wait_for_events_until` and `window_wait.hpp` | Deleted |
| `WindowHost::Impl::idle`, the per-window park, and `Impl::run`'s own loop | Deleted; `WindowHost::run()` is the group loop of a private one-window group (`WindowDevice` already supports it); the per-window tick body of `run()` becomes `WindowHost::Impl::tick_once` called by `pump_windows_once` |
| `WindowDevice::run_windows` parking in `hal::wait_until_seconds` or `wake_->wait_until` | `WindowDevice` implements `LoopClient`; its `run_windows` becomes `platform.run()`; `join_wake` and the per-window wake loop are deleted |
| `Window::displays`, `display_refresh_hz` | `Platform::displays`; refresh at creation comes from `displays()` and `metrics().display` |
| `Window::appearance` | `Platform::appearance` (one portal/registry subscription per process, not per window) |
| `Window::poll_events` | **Stays**: a non-blocking drain of the window's own normalized event queue (Resize, Focus, Close, ...). The OS pump that fills it moves to the platform. |
| `Window::metrics`, `set_input_queue`, IME, cursor, chrome, caption, fullscreen, backdrop, `native_handle`, `accessibility_host_handle`, `request_redraw`, `close`, live-frame callback, physical insets/cutouts/fold setters | **Stay** (surface and input) |
| `WindowEventType::DisplayAdded/Removed/Changed/RefreshRateChanged/WorkAreaChanged/ScaleChanged/ThemeChanged/SystemSettingsChanged/MemoryPressure` | **Stay** as per-window events with the same values, ordering and coalescing; the platform queries behind them are what moved. The platform also emits the matching `SystemEvent` (section 4). |
| Per-window `XOpenDisplay`, `wl_display_connect`, `RegisterClassExW` | One of each, in the platform; windows hold a borrowed pointer |
| `hal::create_window`, `hal::create_wake_source` as free factories used by windows and the device | `create_wake_source` is called only by the platform; `create_window` deleted |
| Free clipboard factory | `Platform::clipboard()` |
| `create_manual_wake_source` (tests) | Kept as the stub platform's wake |

Nothing under `include/tessera/rendering` or the RHI changes. The renderer's surface creation keeps
reading `Window::native_handle()` and `window_system()`, so the Vulkan and D3D12 surface paths and
every swapchain test are untouched.

### 4. System events

A normalized `SystemEvent` (`include/tessera/hal/system_event.hpp`) is the process-level counterpart
of `WindowEvent`: it belongs to no window. It reuses the existing taxonomy of
[`os_event.hpp`](../include/tessera/hal/os_event.hpp) rather than inventing one: the `OsEventType`
values for display (`DisplayAdded/Removed/Changed`), power and session (`PowerSourceChanged`,
`BatterySaverChanged`, `ThermalStateChanged`, `Suspend`, `Resume`, `ScreenOff/On`,
`SessionLocked/Unlocked`, `ShutdownRequested`), `InputDeviceChanged` and `MemoryPressure`, each with the
ordering rank, coalescing and "requests a frame" rows already in `os-events-v1.md`. A device
arrival/removal event (USB, camera) is the one addition and gets its own `OsEventType` row in the
slice that adds it (the table is compile-time checked against `kOsEventTypeCount`).

- **Delivery.** The platform queues events in a bounded ring, stamps `OsEventSequence`, and the app
  drains them with `poll_system_events` at the tick boundary beside the window events; they reach
  services as observables through the existing OS-event path (#1849 defines that surface).
- **Injection.** Every platform, and the headless stub in particular, has
  `inject_system_event(SystemEvent)` for tests (the `synthetic_events.hpp` rule: "deterministic
  synthetic inputs for tests", ADR-020 item 8). A test injects Suspend or SessionLocked with no OS.
- **Sources.** In this refactor the real sources are the ones the code already has: display
  configuration (`WM_DISPLAYCHANGE`, RandR, `wl_output`, now one subscription per process) and
  appearance (the portal on Linux, the registry value on Windows). The Win32 message-only window
  that receives `WM_POWERBROADCAST`, `WM_DEVICECHANGE` and `WM_WTSSESSION_CHANGE` is created by the
  Win32 platform in the landing of section 6 (slice 4), but mapping power, device and session
  messages to events, and the udev/logind/D-Bus sources on Linux, are #1849. The seam is ready; the
  new sources are not this ADR's scope.
- The typed observables and the raw per-platform filter of #1849 attach here: the raw filter is
  registered per window (it sees that window's native messages), the typed events are the platform's.

### 5. Parity gate

The refactor is a **wholesale replacement**: a landing that removes an old path adds its replacement
in the same PR, and `main` never carries both for the same job. A landing merges only when all of
the following hold on every lane that runs them (Windows locally, Linux/lavapipe and the full matrix
in CI):

1. **Goldens byte-identical.** Every file under `tests/golden/` (the lavapipe GPU goldens in
   `tests/golden/gpu/`, the gallery goldens) compares equal with no tolerance change and no
   regenerated image in the PR. A PR that touches a golden file fails the gate.
2. **Idle unchanged: zero presents, zero wakeups.** The existing idle tests pass unmodified in meaning:
   `app_idle_tests`, `runtime_timer_park_tests`, `hal_wake_source_tests`, `window_wait_tests`,
   `scroll_timeline_wake_tests` and the tray-app group-loop test (`tests/gpu/app_window_tray_tests.cpp`
   is the window-less case). Tests whose subject moved (`window_wait_tests` calls
   `Window::wait_for_events`) are ported to `Platform::pump` keeping every assertion: same
   timeouts, same wake-latency bounds (the measured median wake of 0.02 to 0.05 ms in
   [`hal.md`](../docs/design/hal.md) section 1.2), same counts of presents and idle waits. Deleting an
   idle assertion is not a port.
3. **Benchmarks not slower.** The frame-time and idle numbers of `--bench`
   ([`bench_report.cpp`](../src/app/bench_report.cpp)) on the standard scenes, and the idle CPU and
   wake counts sampled with [`tools/bench/sample_process.py`](../tools/bench/sample_process.py), are
   compared against a baseline taken from `origin/main` at the start of the slice on the same
   machine. A slower median or p99 frame time, more wakes per second at idle, or a larger idle RSS
   fails the gate; a tie is a pass. The numbers go in the PR body.
4. **Everything else green:** format, lint, `-Werror` on gcc, clang and MSVC, docs checks, and the
   public-API check if a public header changed (`include/tessera/hal/` is public).
5. **No parallel path:** a repository search for each removed symbol in section 3 returns nothing in
   the landing that removes it, and no flag, macro or CMake option selects between old and new.

If the gate cannot be met, the landing is reworked or reverted; it is not merged with a waiver, and the
gate is not edited by the PR that needs it.

### 6. Migration plan: ordered landings

Each landing is one PR from `origin/main` with its own acceptance; the parity gate applies to all.
Local commits inside a landing follow model, algorithm, integration, tests, docs.

| # | Landing | Acceptance (in addition to the gate) |
|---|---|---|
| 0 | This ADR | docs checks; ADR-020 and ADR-050 carry the amendment note |
| 1 | **Seam and stub.** `platform.hpp`, `loop_client.hpp`, `system_event.hpp`, `LoopMode`; the headless `ManualPlatform` (deterministic wake, injectable system events, `pump` under `ManualClock`); `FakeHal` ([`tests/unit/harness/fake_hal.hpp`](../tests/unit/harness/fake_hal.hpp)) gets its wait and event pump from it. No product code calls it yet, so no job has two paths. | New `platform_loop_tests`: pump returns at the deadline and on wake, infinite deadline blocks (no wake before wake), `stop` from another thread ends `run`, host-pumped `pump(0)` never blocks, system event injection ordering and coalescing; the existing harness tests pass unchanged |
| 2 | **Loop switch (the wholesale replacement).** Win32, X11, Wayland, Android and Web implement the loop and one OS connection; `WindowDevice` is the `LoopClient`; `WindowHost::run` becomes a one-window group; `WindowHost::Impl::idle`, `window_wait.hpp`, `Window::wait_for_events`, `supports_infinite_wait`, `set_wake_source`, `wake_source`, the per-window wake join and the free `hal::create_window` are deleted; the accessibility host, `appfw` services and the Wasm driver take the platform; the Web driver keeps the browser's loop, exposed as a `HostPumped` platform driven by `requestAnimationFrame` | Gate items 1 to 3 in full; N windows plus a window-less service run in one `run()`; the single-window and multi-window idle tests share one park; Wayland and stubs still clamp, the rest park unbounded; one `XOpenDisplay`/`wl_display_connect` per process (asserted by a fake) |
| 3 | **Displays and appearance.** `Platform::displays`, `appearance`, the display topology and refresh sources, one portal/registry subscription per process; `Window::displays`, `display_refresh_hz`, `appearance` deleted; `window_impl.hpp` reads them from the platform | `window_wayland_displays_tests`, `os_event_display_tests`, `app_host_appearance_tests` pass with their assertions; a hotplug storm still costs one query per tick |
| 4 | **System events.** `poll_system_events` and `inject_system_event` on every platform; the Win32 message-only window; display configuration and appearance publish `SystemEvent`; the observable bridge | A test injects each event class with no OS and sees it at the tick boundary, in the section 3 order, coalesced; Win32 receives `WM_DISPLAYCHANGE` through the message-only window |
| 5 | **OS services.** `Platform::clipboard()` replaces the free factory; `TrayHost`/`NotificationHost` slots declared; the `appfw` shell backends take their service from the platform | Clipboard contract suite passes on every lane unchanged; `tray()` and `notifications()` return null on a platform with no implementation and a test asserts the unsupported path is reported once |
| 6 | **Sweep and docs.** Rewrite [`hal.md`](../docs/design/hal.md) sections 1.2 and 3 and the platform matrix, [`multi-window.md`](../docs/design/multi-window.md), [`tray-apps.md`](../docs/design/tray-apps.md), [`os-events-v1.md`](../docs/specs/os-events-v1.md); delete dead helpers found by the symbol search; split any touched file over the 500-line hard limit | docs checks; the symbol search of gate item 5 is empty repository-wide |

Landing 2 is large on purpose: replacing the loop on one platform only would leave two loops on
`main`. It is built as ordered local commits (stub, Win32, X11, Wayland, Android, Web, product
switch, deletion) and pushed once, verified on Windows locally and by the CI matrix. Landings 3 to 5
are separable because each moves a different surface and each deletes what it replaces.

**Done when** (from the issue): one loop drives N windows and window-less services; idle wait is one
unbounded OS wait on every platform that supports it; `pump()` mode is proven by the ASIO sample of
#1852 (that PR lands on landing 2); system events are injectable in tests; #1847, #1849 and #1852
build on this layer and add no seam of their own.

### 7. Freeze list

From the acceptance of this ADR until landing 6 merges, these change only as part of a landing above:

- `include/tessera/hal/window.hpp`, `wake_source.hpp`, `window_wait.hpp`, `display.hpp`,
  `appearance.hpp` and everything in `src/platform/*/window*.cpp` that touches the event pump, the
  wait, the wake, `displays` or `appearance`.
- `src/app/window_run.cpp`, `window_device.cpp`, `window_lifecycle.cpp`, `window_impl.hpp`,
  `include/tessera/app/window_device.hpp` and `idle_policy.hpp`.
- The window-wait and wake paths of the accessibility host and the Wasm driver
  ([`web_driver.cpp`](../src/app/web_driver.cpp), `src/platform/web/`).

Frozen means: bug fixes with a regression test are allowed and are listed in the landing's PR body
so the rebase is visible; new features, new window capabilities (new `Window` virtuals are not
frozen: they are surface and input) and refactors of these files are not. The B1 RHI, batched 2D
renderer and scene graph stay stable as the project status already requires. The frame graph
([#1854](https://github.com/thnak/Tessera/issues/1854)) and the layout formatting-context layer
([#1851](https://github.com/thnak/Tessera/issues/1851)) start only after landing 6, per
[AGENTS.md](../AGENTS.md#implementation-priority).

### 8. Amendments to earlier ADRs

- **ADR-020** places the event wait and display events on the window ("no blocking message loop"
  per window, per-monitor DPI/refresh/display events reaching the window). The window-level event
  taxonomy, ordering and coalescing are unchanged; **ownership** of the OS pump, the wait, the wake
  and the display/appearance queries moves to `Platform`. A status note in ADR-020 points here.
- **ADR-050** answer 3 ("one loop and one device per `Application` replace today's per-window device,
  loop and blocking `run()`") is completed by this ADR: #228 delivered the device half and a group
  loop that did not own the OS wait; `Platform` delivers the loop half. A status note in ADR-050
  points here. The tray-app case (`Hidden` with zero windows, #181) is now the ordinary case of the
  same loop with zero windows, no special park.

## Consequences

- **One loop, one wait.** The group loop, the single-window loop and the window-less loop become one,
  and a settled app on every platform that can parks in one unbounded OS wait instead of a per-window
  wait that the group loop did not join. Deleted: `window_wait.hpp`, per-window wake joins, the
  `Impl::idle` park, the per-window loop, three `create_*` seams.
- **Fewer OS connections.** One X11 connection and one Wayland connection per process instead of one
  per window; one portal/registry appearance subscription instead of one per window.
- **The three waiting issues get their seam.** #1852 exposes `pump`/`run_once` and the wake handle of an
  object that exists; #1847 creates a child window under a `HostPumped` platform and never adds a
  loop; #1849 attaches typed events and the raw filter to `SystemEvent` and a per-window hook.
- **Cost.** Landing 2 touches the window driver, three window backends and the accessibility host in
  one PR, and the per-window tick body of `WindowHost::run` has to be restructured as a group tick
  (device loss, recovery, caret, live resize frames, forced frames). Risks below.
- **Public API.** `include/tessera/hal/` is public: removing `Window` virtuals and the free
  `create_window` is a breaking change, made while Tessera is pre-alpha, with a `public-api --update`
  in the landing and a note in the changelog.

### Risks

| Risk | Mitigation |
|---|---|
| The single-window loop has behavior the group loop never needed (paused windows, `FrameFailureGuard`, device-loss attempts, caret flip, live-resize frame inside the Win32 modal loop, forced `--frames`) | Move it as `tick_once` with the existing tests as the oracle; golden bytes and `stats` counters (`paused_iterations`, `idle_waits`) must match; the live-resize callback stays a per-window hook the platform's window procedure calls, not a loop |
| Win32 modal size/move loop and `WM_TIMER` live frame depend on the window's own message handling | The window procedure stays in the window class; only the wait and the message pump move; a test drives a resize through the fake and the Win32 lane runs `window_win32_tests` |
| Wayland has no unbounded wait today | Keep the clamp and the reported `supports_infinite_wait() == false`; one connection makes joining the wake into the Wayland poll easier, but converting it is not required for parity and is a follow-up |
| Android has no OS-source loop (an advisory wait with a condition variable) and the Web host is browser-driven | Both implement `Platform` over what they have: Android keeps its condition-variable wait and joined wake; Web is `HostPumped` with the browser as the host, so `pump` is the `requestAnimationFrame` callback body. No behavior change is allowed, and the lanes that run them (`android` guide lane, Wasm budget) are part of the gate |
| Files already past the 500-line hard limit (Win32 `window.cpp` 605, X11 `window.cpp` 736) are touched | The landing that touches the wait/pump splits the moved code into the new platform files and must not grow them |
| A system-event table row added later desynchronizes `OsEventType` | The compile-time count check already in `os_event.cpp` fails the build |
| Benchmark noise reads as a regression or hides one | Baseline and candidate on the same machine, interleaved, median of repeated runs, numbers in the PR |

## Alternatives considered

1. **Keep `hal::Window` as the entry point and add `create_window(parent)`/pump flags to it.** Rejected
   by the owner: it keeps "the app loop waits on a window" and leaves window-less, host-pumped and
   system-event cases without an owner.
2. **Add the platform beside the old path and migrate window by window.** Rejected by the owner
   (decision 3): two paths on `main` is exactly the state the gate forbids, and it doubles the idle and
   wake surface to test.
3. **Name it `WindowSystem` (the `hal.md` sketch).** Rejected: `hal::WindowSystem` already names the
   Win32/Xlib/Wayland/Android family enum.
4. **Make the platform generic over a thread (one platform per window thread).** Rejected: ADR-021
   and ADR-050 settle one UI thread, and Win32 message queues are per thread.
5. **A new timer system in the platform.** Rejected: `runtime::TimerQueue` and the pacer already give a
   deadline; the platform only waits for it.
6. **Move `WindowEvent` display and settings events to the platform now.** Rejected as unneeded for the
   goal and a parity risk (event order and coalescing are specified and tested per window); the
   platform emits `SystemEvent` beside them.

## Open questions resolved conservatively

The issue is silent on these; the conservative reading is taken and the owner can change it by amending
this ADR.

1. **Name.** `hal::Platform` ("or similar, name in the ADR"). Chosen because `WindowSystem` is taken.
2. **`Window::poll_events` stays on `Window`.** The issue keeps "surface and input" on the window; a
   resize or focus event is a surface event. Only the OS pump and wait that fill the queue move.
3. **Per-window display and settings `WindowEvent` types are not removed.** The platform adds
   `SystemEvent` beside them. Removing them would change event order and goldens for no goal of the issue.
4. **Tray and notifications.** There is no HAL tray or notification seam today (a tray app is a
   window-less group; notifications are an `appfw` service over a backend). This ADR declares the
   `Platform::tray()`/`notifications()` slots and moves clipboard ownership, but implements no new tray
   or notification feature; they return null where no implementation exists.
5. **New real system-event sources are #1849's.** This ADR delivers the typed seam, injection, and the
   existing display and appearance sources; the Win32 message-only window exists but maps power, device
   and session messages only in #1849. A device arrival/removal `OsEventType` row is added with them.
6. **Public `run_once`/wake-handle app API and the ASIO sample are #1852's**; `Platform::pump` and
   `wake_handle` are the seam they use, and the ASIO sample lands on landing 2.
7. **Web.** The Wasm driver keeps the browser loop as a `HostPumped` platform; no `run()` there.
8. **Wayland idle** keeps its clamp; making it unbounded is not part of parity.
9. **Landing granularity.** The loop replacement is one landing across all platforms (a split would leave
   two loops on `main`); displays/appearance, system events and services are separate landings.
10. **Baseline numbers.** The issue says "benchmarks not slower" without naming them; section 5 picks the
    `--bench` frame-time report and the idle sampler of `tools/bench`, taken against `origin/main` on the
    same machine at the start of landing 2.

## Follow-up

- Landings 1 to 6 of section 6, in order, each with its parity-gate evidence in the PR body.
- #1852: the public `run_once`/wake-handle API and the ASIO and game-loop samples (on landing 2).
- #1847: child window, shared device and host-fed input on a `HostPumped` platform.
- #1849: typed observables, power/device/session sources and the raw per-window filter on `SystemEvent`.
- After landing 6: the frame graph (#1854), then the layout formatting-context layer (#1851).
- Wayland: join the wake into the connection's poll and report `supports_infinite_wait` (follow-up, not parity).
