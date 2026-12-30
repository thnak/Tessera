# V1-M5 Application framework ([milestone 5](https://github.com/thnak/Tessera/milestone/5))

Part of the [V1 roadmap](README.md). Moved verbatim from `AGENTS.md` on 2026-12-15; the
scheduling rules (farming protocol, priority tracks) stay in [`AGENTS.md`](../../AGENTS.md).

ADR-050 is Accepted (roadmap AF1-AF8); start with AF1.

The component library (library stages 0 and 1, `tessera-ui`) was split out of this milestone into
[V1-M5b Component library](https://github.com/thnak/Tessera/milestone/10); new library issues go
there, application-framework issues stay here.

- [x] #173: AF1: `ServiceContext` + `Service` state machine, ordered async start/stop, deadlines — new
      `tessera_appfw_core`, tests under `ManualClock`/`ManualExecutor`.
- [x] #174: AF2: `TaskScope` + `RuntimeLoop` timer wake source — timers in order; idle parks. Evidence:
      `include/tessera/appfw/task_scope.hpp` (`spawn`/`cancel`/`drained`/deadline-bounded `close()`,
      bounded children) and `include/tessera/runtime/timer_queue.hpp` +
      `RuntimeLoop::next_timer_wait_seconds()` in layer 0 with no `appfw` name in it; ctest
      `appfw_task_scope`, `runtime_timer`; `docs/design/background-work.md`.
- [x] #175: AF3: `Application` lifecycle; `WindowHost` forwards focus/minimize/occlusion. The
      dispatch order is asserted as an explicit vector (forward in start order, stop in reverse),
      `src/app/window_lifecycle_seam.cpp` forwards the existing fold rather than adding a second
      one, and `tests/fixtures/lifecycle/desktop.json` is the per-platform script.
- [x] #176: AF4: `Observable<T>` over `UpdateScheduler` — one flush per tick, no allocation on
      `set`: `include/tessera/appfw/observable.hpp`, `docs/design/observable.md`, tests
      `appfw_observable` (`tests/unit/appfw_observable_tests.cpp`,
      `appfw_observable_allocation.cpp`).
- [x] #177: AF5: `useService<T>()` codegen -- an undeclared service is a compile error with
      a stable code, `TESSERA_CG_SERVICE_UNDECLARED`, naming the component, the service type
      and every declared requirement with its TSX `file:line:column`. Resolution is
      structurally incapable of running in the frame path: the context is not retained and
      the accessors read pre-resolved pointers (1000 reads inside a `FrameScope` ->
      `in_frame == 0`). Evidence: `src/compiler/codegen/src/hooks/emit_services.cpp`, ctest
      `codegen_services_generate`/`codegen_services_runtime`, `docs/design/services/
      service-injection.md` section 11.5.
      TSX half landed (#925): `ui/services.json` reader, hook rules, `callService` IR action,
      `codegen_services_tsx_runtime`. **Still open:** `services.d.ts`, startup validation,
      manifest delivery to Studio/preview/mcp (section 11.6).
- [x] #178: AF6: `NativeSurface` refs + `SurfaceRenderer` -- the surface is a **borrowed**
      ref-counted view over handles the HAL owns (no deleter, no teardown hook), proved in
      both directions against a window that counts its own teardowns. The golden
      (`tests/golden/baseline/surface/native_surface.png`) was written on a device whose CPU
      class is read from `VkPhysicalDeviceProperties`, not from `VK_ICD_FILENAMES`, and is
      **bit-identical** between the local llvmpipe and the remote lavapipe lane
      (`237bbaeb...`). Evidence: `include/tessera/hal/surface.hpp`,
      `tests/gpu/surfaces/`, `docs/design/native-render-surfaces.md` section 10.4.
- [x] #179: AF7: `storage` module, atomic writes on `IoExecutor` — corruption fallback
      tested. Same-directory temp + flush + atomic replace
      (`src/appfw/storage_atomic.cpp`), the `IoTaskExecutor` seam in layer 0, and a fake
      `FileSystem` that fails at one named step so atomicity is proved rather than hoped for.
- [x] #180: Multi-window support: two windows with independent lifecycle, damage and pacing, and a
      static window that still idles with zero presents. Layer 1 owns the aggregate:
      `appfw::WindowRegistry` (`include/tessera/appfw/window_registry.hpp`) is a fixed-capacity table
      of `WindowLifecycle` values plus `aggregate_window_lifecycle`, the pure function that folds
      them into the one aggregate `derive_app_state` already consumed - ADR-050 section 2 derives
      every state from a phrase about the *set* ("a window focused", "all windows blurred", "no
      visible window"), so AF3's single member was a one-window special case of the rule. The
      primary window is registered by `Application`'s constructor, so a single-window app's
      aggregate is exactly the member AF3 had and every pre-#180 caller is unchanged;
      `attach_window()` adds the others and returns a `WindowId` that is never reused, and
      `make_lifecycle_sink(WindowId)` gives each window its own seam. Two rules the aggregation
      adds: a closed window is not visible even when its stale flags say it is focused, and closing
      one of two windows is not a termination request (`quitOnLastWindowClosed` is about the last
      *open* window). Layer 0 owns the walk: `WindowDevice` keeps the live window list and
      `pump_windows_once()` gives every window one bounded iteration. Two per-tick resources had to
      move to the group for that to be correct, and the two-window pacing case found both:
      `RuntimeLoop::tick()` *consumes* the render request, so a second window that ticked the loop
      itself never painted; and the app-scoped pacer gates *ticks*, so advancing it per window let
      the first window in the walk starve its siblings. Neither is visible without a real cap (an
      uncapped pacer always says "present now"), so the test asks for 30 Hz explicitly. Evidence:
      `tests/unit/appfw_window_registry_tests.cpp` (ctest `appfw_lifecycle`: the aggregation table
      row by row, close-one-of-two, the tray-app row, per-window sinks, the capacity bound),
      `tests/gpu/app_window_multi_loop_tests.cpp` (ctest `app_window_multi_loop`: one loop drives
      both, independent damage, both present in one group tick, a settled window presents nothing,
      the single-window path unchanged), and `docs/design/multi-window.md` section 10.
- [x] #181: Tray apps: a tray app runs with no visible window and zero presents, and shows a window
      on activation. The lifecycle half was already right after #180 - an empty window set is
      `closed`, which `derive_app_state` maps to `Hidden`, and `quitOnLastWindowClosed = false`
      keeps the app running - so this slice is the layer-0 half, and it is two seams. Hiding is the
      *app's* decision, not a platform query: `WindowHost::set_visible(false)` stops the driver
      presenting and `set_visible(true)` shows it and latches a full repaint, tracked as a driver
      flag rather than through `WindowPausePolicy`, because a `pauseWhenOccluded=false` config must
      not be able to make a hidden window paint. That is deliberately different from
      `WindowOptions::visible = false`, which is the offscreen/CI pattern where the app paints into
      a window nobody sees and must keep presenting - conflating the two hangs every bounded
      `run(N)` on an offscreen window, which is what the first version of this slice did to twelve
      GPU tests and two samples. The loop half is `WindowDevice::run_windows()`: the only loop
      before it was `WindowHost::run()`, which parks on *its own* window's event wait, so an app
      with no window had no loop at all. `next_wait_seconds()` is the nearer of the pacer deadline
      and the next timer, clamped so a window-less park is bounded, and `request_stop()` is the only
      way such a run can end (consumed, not merely observed, so a second run is not stopped by the
      first one's request). Evidence: `tests/gpu/app_window_tray_tests.cpp` (ctest
      `app_window_tray`: a hidden window presents nothing across several iterations and after
      damage, an offscreen-created window still presents, showing paints and the first frame is a
      full repaint, hiding again stops presenting and keeps the window in the group, a window-less
      group reports a wait and a bounded run returns at once, `request_stop()` ends an unbounded
      run, and a tray app activates into a window and paints it - verified to fail with the fix
      reverted), the layer-1 half in `tests/unit/appfw_window_registry_tests.cpp` from #180, and
      `docs/design/tray-apps.md`.
- [x] #228: One `Application` loop and one `rhi::Device` for several windows (before AF6). The
      shared owner is `app::WindowDevice` (`include/tessera/app/window_device.hpp`,
      `src/app/window_device.cpp`): one `rhi::Device`, one `Batched2DRenderer`, one `TextStack`
      (face, rasterizer, shaper, glyph atlas), one pipeline set, one `RuntimeLoop` and one
      `FramePacer`, with each `WindowHost` owning only its surface, swapchain, `AppHost`, input pump
      and accessibility host. The rule that decides every row is "created against the device or the
      swapchain format -> shared; created against a surface or a scene -> per window". The one number
      the refactor changes is the renderer's frame ring: `frames_in_flight * window_count`, because
      one tick can call `begin()` once per window. Device loss is serviced once by the group and fans
      out to every window, and a window whose swapchain cannot be rebuilt reports `stalled` without
      taking its siblings down. The single-window `WindowHost` constructor builds a private
      one-window group, so every existing caller and test is unchanged. Evidence:
      `tests/gpu/app_window_multi_tests.cpp` (ctest `app_window_multi`: one device for both windows,
      closing one leaves the other presenting, a resize of one does not relayout the other, a second
      window does not reset the group's pacing), `docs/design/multi-window.md`, and the five specs
      the issue named reconciled (`custom-elements-v1` Q9, `runtime-config-v1` Q5,
      `resource-lifecycle-v1` Q7, `overlays-and-layers-v1`, `startup-api-v1` section 10).
      **Still open:** the `Application`-level window registry (that is #180's slice), per-window
      pacing on a different-refresh monitor, and window groups with independent devices.
- [x] #450: Platform shell implementation behind `ShellService`: the module (`tessera_appfw_shell`)
      owns the policy - capability negotiation with `Unsupported`/`Denied` kept distinct, the
      clipboard bound, the secure-field rule, one operation at a time, capability handles validated
      as a token/path pair, the section 8 path rule (traversal, drive-relative, executable) and the
      drop budget - and the Win32 back end (`tessera_appfw_shell_win32`) owns the platform: clipboard
      through `hal::Clipboard`, `IFileOpenDialog`/`IFileSaveDialog`/`FOS_PICKFOLDERS` on an
      `IoTaskExecutor` worker, and `WM_DROPFILES` for external file drop. Evidence:
      `include/tessera/appfw/shell{,_types,_backend,_path,_fake}.hpp`, `src/appfw/shell*.cpp`,
      `src/platform/windows/shell_win32*.cpp`, ctest `appfw_shell` (six TUs, deterministic under
      `ManualClock`/`FakeShell`), `docs/design/shell-module.md`. **Still open:** the Linux/X11,
      macOS and mobile back ends, clipboard files/URIs, OLE drag with a drag image, the menu bar and
      tray models, and the `useClipboard` hook - all recorded in section 7 of the design note.
- [x] #1129: External URLs on Android and Linux: `create_android_shell_backend`
      (`src/platform/android/shell_android.*`, `tessera_appfw_shell_android`) over an injected
      launcher, with `ACTION_VIEW`/`CATEGORY_BROWSABLE` in the JNI bridge
      (`android/app/src/main/cpp/open_url_bridge.cpp`, `TesseraUrlOpener.java`); Linux
      `org.freedesktop.portal.OpenURI` as the fallback when `xdg-open` is absent
      (`src/platform/linux/portal_open_uri.*`) over the in-tree D-Bus client; and Win32
      `win32_open_url_wide` adopting the shared `check_open_url` floor. Evidence:
      `appfw_shell_android`, `appfw_shell_portal` (loopback bus and default-launcher selection),
      `appfw_shell_open_url`, `appfw_shell_win32`; design in `docs/design/shell-module.md`.
      **Still open:** building the Android JNI/Java lane, tapping a link on an emulator (which
      also needs the app-side caller) and the live portal check in a Flatpak without `xdg-open`
      (#1160, #1205).
- [x] #1247: Plain user-chosen files: `ShellService` open/save/folder dialogs already existed
      on Win32 + `FakeShell` (#450); this landing adds the Linux `org.freedesktop.portal.FileChooser`
      back end (`src/platform/linux/portal_file_chooser*.{hpp,cpp}`), `Storage::read_file`/`write_file`
      (raw bytes, no envelope, shared `shell_path_check`, `max_file_bytes`, `AccessDenied`, atomic
      replace, cancellation; `src/appfw/storage_file.cpp`), and migrates Notes export/import from the
      storage-root workaround to picker + plain file. Tests: `appfw_storage_file_tests`,
      `appfw_shell_linux_dialogs_tests`, `notes_persist_tests`. **Remaining:** Linux clipboard/drop
      still unsupported, Web/Android dialogs unsupported, TSX has `useFileDialog` and `FileInput`/`Dropzone` use it (#1905).
- [x] #451: Permissions: `permissions-v1` spec and `PermissionService` (spec first; #452 and #455 need it).
      **Done.** `docs/specs/permissions-v1.md` owns what five other documents mentioned but none
      defined: the five-state model (`NotDetermined`/`Granted`/`Denied`/`PermanentlyDenied`/
      `Restricted`), the closed V1 permission set with its per-platform mapping, one `request` and one
      `status` per permission with app-supplied rationale text, and the `tessera.json` declaration.
      `tessera_appfw_permission` (`include/tessera/appfw/permission.hpp`, `permission_service.hpp`,
      `permission_fake.hpp`) implements it: the four "do not ask" rules (granted, permanently denied,
      restricted, and an opted-out denial all resolve from the state table without a prompt),
      coalescing of a request that arrives while one is pending (one prompt, one answer, N callers),
      the `NotDeclared` check before the platform sees a request, and per-permission state updated
      only by a result. `FakePermissionBackend` scripts every state, a promptless platform row, a
      platform failure and a prompt that never answers. `tests/unit/permissions_tests.cpp` (22 cases,
      `appfw_permission`) covers each transition, coalescing, cancellation, staleness, eviction and the
      name round-trip; each was proven to fail with its rule disabled. `tessera.json` `permissions`
      parses and validates in `tools/codegen/project_identity.cpp` (unknown id names the valid set,
      duplicate is a no-op, non-array rejected), covered by `codegen_cli`.
      **Still open:** no per-platform back end ships (the fake is what an app, a headless run and the
      studio panel use); the `TESSERA_PERM_UNDECLARED` front-end diagnostic is specified in section 7
      rule 2 but the AST check lands with #455, which is the first component that requests a
      permission; permission groups, iOS provisional authorization and the `permissionText` manifest
      emission are open questions 1-3 of the spec.
- [x] #452: Notifications: `notifications-v1` spec and `NotificationService` (spec first; after #451).
      **Done.** `docs/specs/notifications-v1.md` owns local notifications (channels, actions,
      deduplication id, pending bound, badges), push token registration and payload delivery as
      `PushTokenRegistered`/`PushPayloadDelivered` normalized events in `os-events-v1.md` section
      2.4, cold/hot activation through deep linking, consent through `PermissionService`, and the
      per-platform mapping table (including push providers). `tessera_appfw_notification`
      (`include/tessera/appfw/notification.hpp`, `notification_service.hpp`, `notification_fake.hpp`)
      implements the policy over a `NotificationBackend` seam; `FakeNotificationBackend` scripts
      scheduling, armed and shown replacement, refusal, badge and capability (including push)
      switches. Tests: `tests/unit/appfw_notification_*` (ctest `appfw_notification`, local and
      push TUs with a shared fixture): schedule then cancel, cold and hot tap routed to a deep
      link, denied/undeclared permission as a value, revocation, push token/payload events and
      held-event bound. **Still open:** per-platform back ends and real push
      providers/credentials (#1036).
- [x] #453: Background work policy: V1 is in-process `TaskScope` only; OS-scheduled jobs deferred (owner-gated). `BackgroundCoordinator` + `TimerQueue::set_paused` land the Suspended/Hidden policy ([design](../../docs/design/background-work.md) sections 5-6).
- [x] #454: App-level test support `tessera_testing` and a guide (`ready`): service fakes, lifecycle injection, `tap/find/advance`.
      **Done.** `include/tessera/testing/` (`test_app.hpp`, `expect.hpp`) and the `src/testing/` target:
      one deterministic stack (`ManualClock`, `CompletionQueue`, `ManualIoExecutor`, `TimerQueue`,
      `RuntimeLoop`, `AppHost`, `InputPump`) with the verbs an app test wants (`tap`, `type_text`,
      `send`, `press`, `advance`, `pump_ticks`, `find`, `text_of`, `snapshot`, `expect_text`). The
      pump gets the host as its input filter, as the window driver does, so `BackRequested` reaches the
      app's handler instead of the scene (which has no Back event). `provide<T>()` registers in the
      `ServiceContext` *and* the runner, because getting those out of step is the wiring mistake the
      target exists to prevent. The AF7 fake is promoted to `include/tessera/appfw/filesystem_fake.hpp`
      beside `net_fake`/`shell_fake` so an app test and the storage contract suite assert against one
      definition, and it now treats a self-replace as a no-op rather than deleting the file.
      `docs/guides/testing-your-app.md` is the worked example on the Counter fixture. Tests:
      `testing_acceptance` (a tap increments, a conditional child appears, typing reaches the
      generated `onChange`, a failed `FakeNet` shows the error state, Back pops a route and is then
      reported unhandled) and `testing_kit` (determinism across two runs, `advance` arithmetic, a
      missing locator, duplicate ids, the file-system fake, idle paint counts). No shipping target
      links `tessera_testing`, and it links no window or GPU backend, so the suite runs on every lane.
      **Still open:** #451/#452 add the permission and notification fakes, and the form sample's test
      lands with the forms lane.
- [x] #234: Library stage 0: bare package imports of `tessera-ui` —
      `packages/tessera-ui/` (Field, Form, `tessera-package.json`), `tools/codegen/package_manifest.cpp`
      (version check), `src/compiler/lowering/src/module_lowering.cpp` (bundled `tessera-ui` imports,
      `from "tessera"` rejection), `docs/specs/package-manifest-v1.md`; tests `forms_lowering`,
      `codegen_cli`, `library_tsx_parity`.
- [x] #236: Library stage 0: behavior primitives (evidence: `packages/tessera-ui/primitives/`, `tests/unit/primitives_tests.cpp`, `tests/unit/focus_scope_tests.cpp`, `tests/unit/guarded_handler_tests.cpp`).
- [x] #237: Library stage 0: Instrument tokens, light/dark/high-contrast themes, theme versioning and
      pinning, WCAG contrast tests (evidence: `packages/tessera-ui/themes/instrument.theme.json`,
      `tests/unit/{instrument_theme_tests.cpp,theme_version_tests.cpp}`). The bundled font pack and
      swatch goldens moved to #280.
- [x] #280: Library stage 0: IBM Plex bundled font pack, exact theme pin of the pack, token swatch goldens
      (evidence: `packages/tessera-fonts/ibm-plex/` + `font-pack.json` hashes, `tests/unit/font_pack_tests.cpp`,
      `docs/specs/theme-versions-v1.md` section 5, lavapipe goldens `tests/golden/gallery/swatch_*.png`
      via `gallery_golden_swatch_*`). Not done: the pin check is not wired into `tools/codegen`; `tnum`
      is not applied by the shaper (#966, Plex figures are tabular by default).
- [ ] #286: Callback props on user components. Step 1 (forwarding `onClick={onPress}`) done: `src/compiler/lowering/src/callback_forward.cpp`, IR `callProp`, codegen `emit_call_prop`, tests `lowering_callback_forward`, `codegen_callback_forward_runtime`, spec `jsx-subset-v1.md` section 9.5. Step 2 (calling a callback from a handler body, `callback_forward.cpp` + `handler_actions.cpp` `check_callback_calls`) done in the stacked PR. Step 3 (performance gate: zero allocations per forwarded event, depth bounded by IR cycle check, `dispatch_event_to` no longer allocates its path) done in its own PR.
- [x] #238: Library stage 0: `tessera icons add` (Iconify import tool with the license gate) —
      `tools/icons/` (`tessera_icons_core` + the CLI), license gate per ADR-047 item 8 with a unit
      test per class (`icons_license`, `icons_gate`, `icons_cli`), pinned fixtures
      `tests/fixtures/icons/`, byte-exact golden `tests/golden/icons/{basic,monochrome}` with
      determinism + tree-shaking (`icons_import`), `THIRD_PARTY_NOTICES.md` icon-set policy,
      `docs/design/component-library.md` §3.1 status.
- [x] #239: Library stage 0 exit: a styled Button end to end and the gallery skeleton (native lane; the web lane is #290). Evidence: `packages/tessera-ui/Button.tsx`, `samples/gallery`, `tests/golden/gallery`, ctest `library_button_runtime` and `gallery_golden_*`.
- [ ] #240: Library stage 1 tracking (ready; #223 `SafeArea` is its first item).
  - [x] #530: `Icon` over the emitted icon set — component, tool glyph table, tint, gallery page and
    goldens, Chrome parity twin (`tools/parity/icons.html`, `parity_gate.py --page icons`) and the real
    Iconify pin (`tests/fixtures/icons/PIN.txt`, leftovers closed by #986) —
    `docs/specs/components/Icon.md`, `tests/golden/gallery/icons_*.png`.
  - [x] #1063: Stage-1 foundations and layout — `Heading`, `Divider`, `Spacer`, `Card`, `Stack`
    (`packages/tessera-ui/`, `layout.css`, `divider.css`, `card.css`; `Text` stays the intrinsic).
    Specs `docs/specs/components/{Heading,Divider,Spacer,Card,Stack}.md`; the Settings starter
    consumes them and the `settings_*` goldens replace the fake View classes; ProgressBar fills its
    container (#1167). Evidence: `library_stage1`, `library_controls_style`,
    `gallery_settings_runtime`, `gallery_foundations_runtime`, `gallery_display_runtime`.
  - [x] #1083: Stage-1 remainder after foundations — Spacer on the foundations page and in the
    Chrome twin, the display Chrome twin (`tools/parity/display.html`), field `onFocus`/`onBlur`
    forwarding on the root box, and component specs for `List`/`ListItem`/`TextField`/`TextAreaField`;
    `Tooltip` (ADR-081), `List`, the intrinsic `Image` and `ScrollView` as `ScrollableArea` (#1407)
    are built. Evidence: `gallery_foundations_runtime`, `gallery_display_runtime`,
    `gallery_inputs_runtime`, `library_field_focus`, parity `--page foundations` / `--page display`,
    `docs/specs/components/{List,ListItem,TextField,TextAreaField}.md`. Remaining: TextInput inside
    `Field` (blocked on #1064/#1091) and the inputs parity twin.
- [x] #223: `SafeArea` (safe-area-v1): inset arithmetic, host-resolved padding or margin with per-edge easing, the library component and gallery page. Evidence: `packages/tessera-ui/SafeArea.tsx`, `include/tessera/hal/safe_area.hpp`, `src/app/safe_area_state.cpp`, ctest `safe_area`, `app_safe_area`, `library_safe_area_*`, `gallery_golden_safe_area_*`.
  - [x] #301 (part): component defaults (AppBar/BottomNavigation `tsafe` tokens; window-anchored overlays placed in the host safe viewport), `TwoPane` foldable layout (`packages/tessera-ui/TwoPane.tsx`, `two-pane.css`, ctest `library_two_pane_runtime`), focused-field scroll on keyboard growth (`src/app/host_scroll.cpp`, ctest `app_safe_area`), list/length props for `SafeArea` (`library_safe_area_lowering`, golden codegen). Remaining on #301: platform insets animation curve and Android/iOS fill of `ime_insets`/`gesture_insets`/`fold` (blocked on platform backends); TwoPane gallery page/golden and a `TwoPane` opt-out placement flag are open. Stages 2 to 6
      (including `LiveCapsule`, #224) follow V1.
- [x] #302: Overlay layers (overlays-and-layers-v1): the layer core (`OverlayHost`, four layers, handles, frame-boundary open/close, modal scrim, focus trap, `aria-modal` inertness) and slice 2 (pure placement with flip/shift/RTL and a window anchor, per-frame anchor tracking inside the safe viewport, Escape/back/outside/blur dismissal, `InputPump` filter). Evidence: `include/tessera/ui/overlay/overlay.hpp`, `placement.hpp`, `src/ui/scene/overlay_*.cpp`, ctest `overlay_host`, `overlay_placement`, `overlay_dismiss`. The `tessera-ui` surface and non-modal focus are follow-ups; this unblocks #224.

## Added 2026-12-15 (ADR-138, media engine and resources)

- [x] Pressure recovery, `PressureSink::resume` — [#1787](https://github.com/thnak/Tessera/issues/1787); `include/tessera/appfw/pressure_recovery.hpp`, `src/appfw/pressure_recovery.cpp`, `pressure_recovery_tests.cpp` (`appfw_heavy_memory`), `docs/guides/vendor-runtime-release.md`, heavy-memory-v1 section 7.
- [x] `ServiceRunner` stop/restart for P4 services — [#1788](https://github.com/thnak/Tessera/issues/1788); `include/tessera/appfw/service_runner.hpp`, `service_availability.hpp`, `service_pressure_bridge.hpp`, `src/appfw/service_runner_restart.cpp`, `tests/unit/appfw_service_restart_tests.cpp`, `tests/unit/service_unload_tests.cpp`.
- [x] Leveled OS memory hint — [#1789](https://github.com/thnak/Tessera/issues/1789); `include/tessera/hal/memory_pressure.hpp`, `src/hal/window/memory_pressure.cpp`, `include/tessera/hal/os_event.hpp` `level`, `include/tessera/appfw/pressure_detector.hpp` direct level mapping, `os_event` + `platform_loop` + `appfw_lifecycle` (each level end to end through a fake HAL source), heavy-memory-v1 section 10, os-events-v1 section 2.5.
- [x] GPU memory pressure signal — [#1790](https://github.com/thnak/Tessera/issues/1790); `include/tessera/rendering/rhi/device_status.hpp` (`AllocationFailure`), `device_memory.hpp`, `Device::report/take_allocation_failure`, `include/tessera/appfw/pressure_detector.hpp`, `src/appfw/pressure_detector_gpu.cpp`, host forwarding in `include/tessera/app/lifecycle_sink.hpp` + `src/app/window_lifecycle_seam.cpp`, `tests/unit/gpu_pressure_tests.cpp` (`appfw_heavy_memory`), `image_texture_cache_tests.cpp`, heavy-memory-v1 sections 7 and 10.
- [x] Open image decoder registry — [#1791](https://github.com/thnak/Tessera/issues/1791): `IImageDecoder` registry with built-in stb_image/libwebp/libjpeg-turbo provider, framework probe-then-limits checks (`include/tessera/rendering/image/image_decoder*.hpp`, `src/rendering/image/{image_decoder_registry,stb_image_decoder}.cpp`), EXIF orientation + matrix/TRC ICC -> sRGB stages (`image_metadata.hpp`, `icc_profile.cpp`, `orientation.cpp`), animated WebP sequences + shared `runtime::FrameScheduler`/`ImageAnimationPlayer` (`frame_scheduler.hpp`, `image_animation.hpp`), shared frame-processor contract note (`docs/design/media-engine/frame-processors.md`), runtime capability -> per-target table bridge (`image_capabilities.hpp`), tests under `tests/unit/{image_decoder_registry,image_metadata,image_metadata_icc,image_animation,frame_scheduler}_tests.cpp`; design [`docs/design/image-decoders.md`](../design/image-decoders.md). Remaining follow-ups: GIF/APNG/AVIF providers, HDR gain-map tone mapping, custom-registry decode cache wiring.
- [x] Media components: preload, streaming controls, events, HTML mapping (milestone M5b) — [#1793](https://github.com/thnak/Tessera/issues/1793); `include/tessera/ui/media/` + `src/ui/media/` (`MediaPlayer`, `FakeMediaProvider`, `MediaResourceGovernor`), IR `media_sources` + `Video`/`AudioPlayer`, lowering `src/compiler/lowering/src/node_media.cpp`, tests `media_components_preload`, `media_components_playback`, `lowering_media_html`. Real platform providers/streaming engine follow ADR-138 section 11 (#1301, streaming issue).
- [x] Markdown component (milestone M5b) — [#1615](https://github.com/thnak/Tessera/issues/1615); runtime intrinsic `Markdown` + `include/tessera/ui/markdown/` + `src/ui/markdown/` (`MarkdownBinding`, bounded CommonMark-subset parser, mixed block rendering), `packages/tessera-ui/markdown.css`, lowering `src/compiler/lowering/src/node_markdown.cpp`, codegen `src/compiler/codegen/src/nodes/emit_markdown.cpp`, tests `markdown_parser`, `markdown_binding`, `lowering_markdown`, `codegen_markdown_runtime`; spec updated in `docs/specs/components/Markdown.md`. Remaining: gallery page/golden, Markdown inside list templates (per-item binding), compile-time literal lowering.

## Added 2026-12-18 (ADR-082 add-ons)

- [ ] #1126: ADR-082 add-ons: implementation slices (slices 1-7 landed; slice 8 is decision-gated).
  - [x] Slices 1, 3, 4: add-on manifest, merged services/elements registries, stylesheet/asset/shader/native
        merge and `cmake/TesseraAddOns.cmake` (evidence: `tools/codegen/add_on_*`,
        `docs/specs/add-on-manifest-v1.md`; tests `add_on_manifest*`, `add_on_merge_cli`, `add_on_resources_cli`,
        `elements_manifest`, `add_ons_cmake`).
  - [x] Slice 5: Extension API version header, `extension` marker in the public-API baseline,
        `requires.tessera` / `requires.extensionApi` checks (evidence: `include/tessera/extension/version.hpp`,
        `scripts/public-api-baseline.txt` `extension` lines; tests `add_on_manifest_cli`).
  - [x] Slice 6: capability diagnostics and audit-aid wording (evidence: `tools/codegen/add_on_capabilities.*`;
        test `add_on_capabilities`).
  - [x] Slice 7: conformance fixture with an element, a service and a stylesheet, Windows/Linux lanes,
        link-graph check, automation test and a11y notes (evidence: `tests/fixtures/add_ons/conformance/`,
        `tests/unit/add_on_conformance/`, ctest `add_on_conformance`, `docs/specs/extension-api-v1.md`).
        Remaining: custom-element TSX/pipeline resolution of add-on shader ids lands with the custom-element
        compiler slice.
  - [ ] Slice 8: runtime add-on spike (tier 3, `tools/poc/` Wasm sandbox and out-of-process candidates,
        seven measurements, outcome a new ADR); not started, decision-gated.

## Added 2026-12-18 (HTML `<dialog>` tag, #1052)

- [x] The lowercase `<dialog>` HTML tag lowers onto the overlay-backed library `Dialog` — [#1052](https://github.com/thnak/Tessera/issues/1052) (ADR-059 group E, ADR-081; split from #1041): the library-lowering table (`src/schema/src/library_lowering.cpp`) maps `dialog` to `tessera-ui/Dialog`, `open` is the controlled state (an absent attribute lowers to `false`), `aria-label` becomes the required `title`, and `onClose` is the payload-free dismiss callback; `onCancel`, `aria-labelledby` and any other attribute are rejected (`TESSERA_JSX_SUBSET_HTML_ATTR`), a missing `aria-label` is `TESSERA_IR_UNSUPPORTED`, and a missing `tessera-ui/Dialog` import is `TESSERA_IR_UNRESOLVED`. `src/schema/src/aliases.cpp` moves the row planned to mapped and `src/compiler/lowering/src/component_lowering.cpp` enforces the title and the closed default. Gallery `--page dialog` (`samples/gallery/DialogPage.tsx`) with `gallery_dialog_runtime` through the real `InputRouter` (modal entry, focus trap, Escape/Back/outside-press/Close, focus restore), `lowering_dialog_tag`, and three lavapipe goldens `tests/golden/gallery/dialog_{light,dark,high_contrast}.png`; specs `docs/specs/jsx-intrinsics-v1/html-aliases.md` §3.8 and `docs/specs/components/Dialog.md` §9. The imperative `showModal()`/`close()` flow stays out of the subset (a port writes the controlled `open` prop). Remaining (pre-existing shared modal-overlay layout limit, not the tag lowering): the centered wrapper shrink-wraps, so `.tdlg-md` percentage width does not resolve against the layer and wrapped multi-child body text can overlap; tracked as a separate overlay-layout follow-up.
