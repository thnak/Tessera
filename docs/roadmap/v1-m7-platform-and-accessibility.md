# V1-M7 Platform breadth and accessibility ([milestone 7](https://github.com/thnak/Tessera/milestone/7)) — Big Step F

Part of the [V1 roadmap](README.md). Moved verbatim from `AGENTS.md` on 2026-12-15; the
scheduling rules (farming protocol, priority tracks) stay in [`AGENTS.md`](../../AGENTS.md).

- [x] #185: Install `make_window_root_provider` from `WindowHost` (UIA host provider exists) — Narrator/
      NVDA smoke checklist — `src/app/accessibility_host.{hpp,cpp}` + `src/app/window_accessibility.cpp`
      (the controller `WindowHost` owns: forwards `hal::Window::accessibility_host_handle()` to the
      platform seam, installs `make_window_root_provider(UiaHost&)`, uninstalls it on stop and before
      the window dies), `docs/specs/accessibility-v1.md` §12.3 + the manual checklist in §12.3.1,
      test `app_accessibility_host`.
- [x] #186: Wire `AtspiSession` into the Linux host; failures turn accessibility off with a diagnostic —
      `src/app/accessibility_host_atspi.cpp` (`AtspiBridge` + `AtspiSession`, the session's own worker
      thread pumps, a terminal phase becomes one `TESSERA_A11Y_UNSUPPORTED:` line),
      `docs/specs/accessibility-v1.md` §12.3/§12.3.2, tests `app_accessibility_host`
      (synthetic loopback peer: handshake, auth rejection, peer close).
- [x] #187: Reduced motion and dark mode queries on Linux — the HAL reports both normalized
      preferences and a change arrives as an event. `include/tessera/hal/appearance.hpp` is the
      normalized snapshot (`ColorSchemePreference`, `reduced_motion`, `assumed` bits per ADR-023
      rule 7, the documented light/motion-on fallback and the packed handoff),
      `include/tessera/hal/portal_appearance.hpp` + `src/hal/window/portal_appearance.cpp` are the
      pure freedesktop-portal decode (`org.freedesktop.appearance` `color-scheme`/`enable-animations`
      with the animations->reduced-motion inversion, the `Read`/`SettingChanged` decoders and the GTK
      `settings.ini` fallback), and `Window::appearance()` is the platform-neutral read. The Linux
      source is `src/platform/linux/appearance_portal.{hpp,cpp}` (one worker thread, one D-Bus
      connection through the in-tree client, `SettingChanged` subscription; the UI thread only does
      an atomic load, so nothing blocks the frame path) and the Windows source is
      `src/platform/windows/window_appearance_win.cpp` (`SPI_GETCLIENTAREAANIMATION` +
      `AppsUseLightTheme`), both delivered as the existing normalized
      `SystemSettingsChanged`/new `ThemeChanged` event; `AppHost::set_appearance` applies the motion
      flag and re-resolves the prepared stylesheet (`ui::style::with_appearance`,
      `AppHost::media_context`), and `WindowHost::apply_appearance` is the tick-boundary re-read.
      Evidence: `hal_appearance` (`tests/unit/hal_appearance_tests.cpp`), `app_host_appearance`
      (`tests/unit/app_host_appearance_tests.cpp`), `appearance_portal`
      (`tests/unit/harness/appearance_portal_tests.cpp`), `os_event` (`ThemeChanged` mapping),
      `a11y_dbus_*`/`a11y_atspi_*` unchanged in what they assert. Design in
      [`docs/design/hal.md`](../../docs/design/hal.md) §1.7 and
      [`docs/specs/os-events-v1.md`](../../docs/specs/os-events-v1.md) §5/§5.1; the D-Bus client moved to
      the bottom-level `tessera_dbus` target (`src/dbus`, `include/tessera/dbus`) so the HAL can use
      it without depending on `ui/accessibility`. Not exercised: a live portal on a real desktop and
      a Wayland-only session (the Wayland backend has no appearance source yet); the loopback/decoder
      tests are the deterministic evidence.
- [x] #243: Translucent window and OS backdrop (Mica, Acrylic, compositor blur) with fallback —
      `include/tessera/hal/window_backdrop.hpp` (resolver table), `src/platform/windows/window_backdrop.cpp`
      (`DWMWA_SYSTEMBACKDROP_TYPE`, DWM frame extension), `src/platform/linux/x11_backdrop.cpp`
      (ARGB visual + `_KDE_NET_WM_BLUR_BEHIND_REGION`), `include/tessera/rendering/rhi/swapchain.hpp`
      (RHI 1.2 composite alpha), `tests/unit/harness/backdrop_tests.cpp`,
      `docs/specs/window-chrome-v1.md` §11.1 manual checklist. Wayland `ext-background-effect-v1`
      stays gated on #155.
- [x] #222: `CutoutInfo` in `WindowMetrics` with a fake for tests (the Android fill is post-V1). Evidence: `tests/unit/harness/cutout_tests.cpp`, `include/tessera/hal/cutout.hpp`.
- [x] #232: Window full-screen toggle on Windows and Linux —
      `include/tessera/hal/{window,fullscreen,caption}.hpp` (`set_fullscreen`/`supports_fullscreen`,
      the platform-neutral `FullscreenState` bookkeeping, and the `CaptionRegion` contract),
      `src/platform/windows/window_fullscreen_win.*` (borderless window over the current monitor,
      `WINDOWPLACEMENT` saved/restored) and `src/platform/windows/window_caption_win.*`
      (`WM_NCCALCSIZE`/`WM_NCHITTEST`/`WM_NCLBUTTONDOWN`), `src/platform/linux/window_fullscreen_x11.*`
      (EWMH `_NET_WM_STATE_FULLSCREEN`, mode read back from `_NET_WM_STATE`), app entry point
      `include/tessera/app/window.hpp` (`WindowHost::set_fullscreen`/`fullscreen`/
      `fullscreen_supported`), `docs/specs/window-chrome-v1.md` §8.1/§8.4, tests `window_fullscreen`,
      `window_fullscreen_fake`, `window_win32`. Wayland stays gated on #155.
- [x] #191: Platform cursor shape on Windows and Linux — the CSS `cursor` keyword set is a shared
      grammar (`include/tessera/ui/style/properties/cursor_value.hpp`, `src/ui/style/properties/cursor_value.cpp`) used by
      the declaration validator, `@supports` and the computed-style sync; `Node::cursor` carries the
      resolved kind, `src/app/window_cursor.*` maps it onto `hal::CursorShape` and requests it only on
      a change, and `include/tessera/hal/cursor.hpp` + `WindowMetrics::cursor` are the HAL surface.
      The platform halves are `src/platform/windows/window_cursor_win.*` (stock `IDC_*` cursors,
      `WM_SETCURSOR`) and `src/platform/linux/window_cursor_x11.*` (`XCreateFontCursor` cached per
      window, `XDefineCursor`); `url()` lists are `UnsupportedValue` and fall back to `auto`, and an
      unsupported platform reports one `TESSERA_WINDOW_CURSOR_UNSUPPORTED`. Contract in
      `docs/specs/window-chrome-v1.md` §8.5; tests `window_cursor`, `window_cursor_fake`,
      `window_win32`, `window_x11`, `interaction_style`.
- [x] #455: Media capture: `media-capture-v1` spec (camera, microphone, recording) with a fake device — `docs/specs/media-capture-v1.md`, `include/tessera/appfw/media_capture_service.hpp` + `src/appfw/media_capture_service.cpp`/`media_capture_service_state.cpp`, `include/tessera/appfw/capture_backend.hpp` + `capture_fake.hpp`/`src/appfw/capture_fake.cpp` (`FakeCaptureDevice`, device kinds/selection, recording options), tests `appfw_media_capture` + `appfw_capture`; real OS back ends and `CameraPreview` node are follow-up.
