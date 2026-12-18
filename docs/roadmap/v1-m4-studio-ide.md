# V1-M4 Sub-milestone: studio IDE ([#584](https://github.com/thnak/Tessera/issues/584), ADR-060, ADR-062)

Part of the [V1 roadmap](README.md). Moved verbatim from `AGENTS.md` on 2026-12-15; the
scheduling rules (farming protocol, priority tracks) stay in [`AGENTS.md`](../../AGENTS.md).

**Owner decisions 2026-11-19:** flexlayout-react 0.11.2 behind our own layout JSON and adapter
(dockview fallback); our JSON is canonical; VS Code default chords with browser fallbacks; stable
append-only command ids; layout per viewer only; no floating windows in V1; bottom dock collapsed by
default. Specs: [`studio-workbench-v1.md`](../../docs/specs/studio-workbench-v1.md),
[`studio-workbench-layout-v1.md`](../../docs/specs/studio-workbench-layout-v1.md); dock library ADR-062.

Landed in PR #586 (W0-W5): the workbench-core registry (commands, when-clauses, keybinding
resolver), the layout model with panel registry and persistence, the menu bar and toolbar, the
command palette / quick open / context menus, notifications, and the flexlayout dock renderer.
`designer/web/src/workbench/` (panels.json), `designer/web/src/lib/` (commands, layout), the
`workbench_*.mjs` gates.

- [x] #561: W5b: activity bar and side bar shell (Explorer live; Search live since #580, Source Control
      reserved), Ctrl+B and Ctrl+J. Landed: `regions/ActivityBar.tsx`, `workbench/sidebar.ts`, the layout
      `shell` flags and reconcile repair; gated by `workbench_commands_dock.mjs` and `workbench_layout.mjs`.
- [ ] #562: W5c: editor groups, preview tabs and path breadcrumbs (may move after V1).
- [ ] #563: W6: rewrite `scripts/ci/preview_browser_layout.mjs` for the dock.
- [ ] #564: W7: keyboard model (F6 region cycle, move-panel commands, separator resize, zen mode,
      layout presets, a11y audit).
- [x] #565: W8: keybindings JSON and settings UI (Ctrl+,), layout and override import/export.
      Landed in #1022: `designer/web/src/workbench/keybindings.js`, `workbench/layout-io.ts`,
      `regions/SettingsDialog.tsx`, `regions/KeybindingsPane.tsx`, `regions/JsonTransfer.tsx`,
      `page-settings.ts`; gated by `preview_workbench_keybindings.mjs`, `workbench_layout.mjs`,
      `preview_studio_smoke.mjs`, and developer-run `preview_browser_settings.mjs`; docs
      `studio-workbench-v1.md` section 2.6, `studio-workbench-core.md` section 5b,
      `guides/studio-keyboard.md`.
- [ ] #566: W9: MCP projection of the command registry (`commands-tools.json` generator).
- [ ] #516: dockable preview panes (Scene, Diagnostics, Canvas) in VS Code style.
- [ ] #589: studio: sash snap, double-click reset and collapse below `minSize` (layout spec §4.4) —
      the dock landed with keyboard-operable splitters only; these three are model operations on the
      layout JSON so the keyboard and mouse paths share one code path.
- [ ] #567: `studio-services-v1.md` and a no-UI protocol harness for the service workers (ADR-060,
      **ready**; nothing flips the other worker items until it lands).
- [ ] #569: move the existing compile and diagnostics views behind the worker protocol [ADR-060].
- [ ] #575: Problems panel (`view.problems`, Ctrl+Shift+M) over project-wide diagnostics.
- [ ] #580: cross-file search and replace (`view.search`, Ctrl+Shift+F).
- [ ] #581: asset editor (images, fonts, icons in the project, preview, replace, size and license info).
- [ ] #582: theme and design-token editor (Instrument tokens, light/dark/high-contrast, contrast checks).
- [ ] #583: version history for project files (local snapshots, diff view, restore).
- [ ] #590: retire or rewrite the stale `preview_browser_*` developer scripts — some still target the
      pre-workbench page and are not in CI; keep what `workbench_*.mjs` does not already cover. Partly done: check/verify/workbench retired; the WebGPU scripts
      still need a run on a WebGPU box (follow-up).
- [ ] #391: studio D-S2 + D-S4: open a project folder (File System Access API, zip elsewhere), file
      tree, edit, explicit save, multi-file preview. **Landed** in #508 (open folder/zip, limits, Save
      with conflict check, Download), #511 (new file, rename, delete, Reopen last folder), the
      entry-component dropdown, the bounded Recent-projects list (`designer/web/src/lib/`, one
      handle per directory in IndexedDB), drafts in browser storage, and view-only locked text files
      with a "generated header may be out of date" advisory (PR #586); evidence
      `scripts/ci/preview_project_load.mjs`, `scripts/ci/preview_browser_project_io.mjs`. The issue
      stays open for what is genuinely left: creating an empty directory and one manual OS-picker
      check in Chrome/Edge (folder rename/move/delete landed: `scripts/ci/preview_project_folder_ops.mjs`).
- [x] #431: studio: one three-column workspace (project tree, tabbed code, preview panes for
      scene/canvas/diagnostics) replacing the three top-level tabs (owner direction 2026-11-17).
      Builds on #391's IO layer (zip and path confinement landed in PR #425); keep `?view=` so
      `#p5=` links work. Room must be left for #171's panes and #433's overlay. Landed in #439.
- [x] #433: studio: draw the fold hinge and the safe-area insets as a page-only overlay (the
      follow-up #408 left in `designer-studio-v1.md` section 6.1). Landed 2026-11-27: the Canvas
      pane's **Overlay** toggle shades the hinge band, the safe-area/keyboard/gesture insets and the
      cutout rectangles the running tree was laid out inside. The geometry is the engine's —
      `tessera_canvas_overlay` is a QUERY over `CanvasSceneSession::metrics()`, so arming it presents
      nothing and the band cannot disagree with the layout it explains; the page only scales those
      rectangles (`designer/web/src/views/canvas-fold.ts`, DOM in `canvas-fold-layer.ts`). It is page
      DOM, so never engine paint and never a byte the viewer receives. It refreshes from the APPLY
      that carries a new posture, not from the toolbar callback that precedes it (a refresh there
      reports the device the canvas is about to leave). Evidence: ctest `canvas_overlay`,
      `scripts/ci/preview_fold_overlay.mjs` (scaling, the per-side maximum, the zero-area rules),
      `scripts/ci/preview_browser_fold_overlay.mjs` (wired, one frame per posture, no frame to arm).
- [ ] #690: studio: drag-resize the canvas viewport safely, plus the web-like responsive tools.
      **Slice (a), the limits, landed** (2026-11-27): one clamp holds every size path — a typed size, a
      device profile's DPR, a raw `viewport.set` — to extent 1..8192, DPR 0.01..4 and a 256 MiB
      backing store, so no input can ask for a size the device cannot create. An over-limit value is
      clamped and named (`clamped` in the viewport report, and the pane says which device it got); a
      zero/negative/NaN value is refused and leaves the picture. The rule is one pure function
      (`tools/codegen/canvas_viewport_request.cpp`) with the page's copy in
      `designer/web/src/views/canvas-viewport.ts`, pinned to the same table by ctest
      `canvas_viewport_limit` and `scripts/ci/preview_viewport_limits.mjs`; the slice also fixed
      `tessera_canvas_draw` being handed the logical rectangle instead of the physical extent the page
      sized. Evidence: `docs/design/canvas-input-session.md` §5.4, `designer-protocol-v1.md` §15.3.
      **Slice (b), the drag handles and the coalescing, also landed** (2026-11-27): three grips (right,
      bottom, corner) in the canvas' own positioned box, a live readout, and — the rule the gesture
      exists to keep — **one step per display refresh**, not one per pointer event, plus exactly one
      settled step on pointer-up so the released size is exact even when it lands between two frames.
      The arithmetic is pure and gated in Node (`canvas-resize.ts`, `preview_canvas_resize.mjs`: five
      moves inside one frame cost one step); the DOM half is `canvas-resize-layer.ts`, which **delegates
      from the document in the capture phase** because the session is created before React commits the
      grips, and resolves the readout on first write for the same reason. A drag goes through the
      page's own `setCustomSize`, so the profile chip reads `custom` and every other view reads the
      size the canvas is showing. Two bugs the browser gate caught and the Node gate could not: the
      travel was divided by the **DPR**, which halved every drag at DPR 2 (the canvas' CSS box is the
      *logical* viewport, so the divisor is the pane's zoom and nothing else), and the zoom was read
      from the canvas rather than its zooming stage, where a CSS transform scales the rect and the
      layout box alike and the ratio is always 1. Evidence: `preview_browser_canvas_size.mjs` (the
      grips, the readout, the frame bound, the exact released size — mutation-checked by removing the
      `apply` call), `docs/design/canvas-input-session.md` §5.6.
- [ ] #598: studio: "the canvas stays 320x240 after a viewport change". **Re-checked 2026-11-27 and it
      does not reproduce** against `main`: with the suspected React-owned `width={320} height={240}`
      restored on the element, `canvas.width` still follows the viewport, because the session writes
      after React's commit and React never re-renders that leaf (the issue itself says "strong
      suspect, not proven"). Rather than remove the attributes on a theory they were left alone, and
      the property the issue is about is now a gate:
      `scripts/ci/preview_browser_canvas_size.mjs` drives the Device menu in headless Chromium and
      asserts the store follows the viewport, the CSS box keeps the logical size, and the two agree
      with the reported DPR — at DPR 1 and at DPR 2 (768x1024 → a 1536x2048 store), which is also
      where #599's geometry half lives, since a presented WebGPU frame cannot be read back in
      headless Chromium. The issue stays open for whoever next sees the symptom on a real device.
- [x] #599: studio/engine: at device pixel ratio 2 the app painted at half size in the top-left of
      the canvas — the paint side never applied the device scale, though the layout side was given
      it. `scene_frame_paint_tree()` now composes it onto every position, the border snapping and
      the vector raster extent, exactly as the app's frame does (`src/app/window_frame.cpp`); the
      scale comes from `options.dpi_scale` on the single-frame path and
      `CanvasSceneSession::dpi_scale()` on the canvas path. At 1.0 the transform is skipped, so every
      existing golden is byte-identical. Regression: the parity corpus's `dpr` case (a full-bleed box
      at DPR 2 must show its colour at the far corner of the doubled target — mutation-checked by
      reverting the `set_content_scale` call, which turns it red). Evidence:
      `scripts/ci/scene_frame_parity.py`, `docs/design/canvas-input-session.md` §5.5.
- [x] #436: engine: a window or emulator resize re-resolves `@media` and re-lays out the running
      preview in place — `AppHost::resize` now updates the media context, and `set_viewport` re-lays
      out the live session without re-evaluating the source (state cells, hover and focus survive;
      `cascade_generation()` is the evidence that the cascade re-resolved only when a size crossed a
      breakpoint). Evidence: PR #486, `tests/unit/scene_viewport_tests.cpp`, `src/app/host_viewport.cpp`.
- [x] #440: perf: one state change no longer costs n + 1 `update()` calls — ADR-056 landed in its
      three slices: #441 read-set analysis (`src/compiler/codegen`, `compute_read_sets`),
      #442 the emitted dirty mask (`apply_state` re-evaluates only dirty bindings), #443 a parent
      schedules a child's ticket instead of calling `update()`. Evidence: `codegen_update_fanout`,
      PR #553 (`docs/design/observable.md` §7).
- [x] #444: studio: live edit — an edit applies itself (150 ms debounce, `Ctrl+Enter` applies now,
      last good frame kept on error) and Run became Restart app. `designer/web/src/page-live.ts` is
      the page's only timer; the session's `requestFrame()` collapses a burst of applies into one
      frame, measured via `CanvasSceneSession::frames_painted()`. Evidence: PR #482.
- [x] #445: engine: Back and Volume input events, Home/Recents/Power mappings, unhandled Back and the
      saved-state record (device profiles E1) — `EventType::VolumeKey`, the system-button split from
      text dispatch, `src/hal` mappings. Evidence: PR #553 (`cd66991d`, `8792e706`).
- [x] #446: studio: `platform.event` message and the Wasm viewer path (E2) —
      `tools/codegen/wasm_canvas_platform.cpp`, `tessera_canvas_platform_event`, the shared
      `PlatformEventDriver` (`scene_platform.cpp`) both the Wasm export and the native scripted run
      use, `designer/web/src/views/canvas-platform.ts`, `designer/web/src/lib/platform-events.ts`;
      `scene_input_parity.py` gained five platform cases. Evidence: PR #586.
- [x] #447: studio: device profiles as data, selector, restart on device change (E3) — seven profiles
      under `designer/web/public/profiles/`, `lib/device-profile.ts` + `device-profile-load.ts`.
- [x] #448: studio: platform panel, hardware button strip, ordered event log and replay (E4) —
      `designer/web/src/workbench/PlatformDock.tsx`, `designer/web/src/page-platform.ts`,
      `scripts/ci/preview_platform_events.mjs`. Evidence for #447/#448: PR #586.
- [x] #434: studio: mock services (`*.mock.ts`), console and call trace — the **studio-side half**
      landed in PR #586: the `mock` accepted-file kind (64 files / 8 MiB), the static subset scan,
      the sandbox worker with network/clock/DOM/dynamic-code globals removed, `designer/web/mock/`,
      the Mock console and Call trace dock (`mock-console.ts`, `MockConsolePanel.tsx`), the lazy
      esbuild-wasm transpiler with its own budget row, `preview_mock_host.mjs` / `preview_mock_sandbox.mjs`.
      The engine-visible half (mocks feeding the preview) stays gated on the ADR-050 service seam,
      which is why `studio-mock-services-v1.md` is still "proposed"; that residual is tracked under
      #642, not here.
- [ ] #435: studio D-S9: startup-phase preview (freeze at P0, P2, P4). **Blocked** on startup slices
      S3 and S5 in Wasm; one open question first (real `AppHost` or reduced stage machine).
