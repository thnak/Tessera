# Building a native app

How the Notes sample ([`samples/notes`](../../samples/notes/README.md)) is put together, and where a
complete native app still has to work around the framework. Everything here runs on the shipped
pipeline: TSX, `tessera_codegen`, C++, the native window driver (Vulkan). No Wasm, no Studio.

## What the app does

Notebooks (nested) and tags in a sidebar; pinned notes; sort (updated, created, title), a pinned-only
filter and a tag filter; multi-select with bulk pin, move and trash; undo and redo of edits (a coalescing
history); a markdown-lite preview (headings, bullets, bold); per-note created and updated stamps, word and
character counts; a trash with restore and delete for good; JSON export and import through Storage; search
with highlighted matches; a settings page whose options persist (theme, language en/vi, text size, default
notebook, sort, pinned-only); modal confirmations (the library `AlertDialog` over the window's
`OverlayHost`); hotkeys (Ctrl+N, Ctrl+S, Ctrl+F, Delete, Ctrl+Z, Ctrl+Y,
arrows, Space, Ctrl+A, Esc); a status bar with the save state; an accessible name on every control; a
single-pane layout under 760px; an empty-state hint on first launch; `--seed N` to fill a virtual list.

## Shape of the app

| Piece | Where | What it shows |
| --- | --- | --- |
| Screens | `ui/*.tsx` | `Routes`/`Route`/`Outlet`/`NavLink` (`/notebook/:id/note/:nid`), `VirtualList`, `Tabs`, `Chip`, `Banner`, `AlertDialog`, `useHotkeys`, `useThemeState`, `t()` |
| Model | `src/model.*`, `markdown.*`, `history.hpp`, `transfer.*`, `seed.*` | pure C++: library, filters, search, markdown runs, undo history, JSON, seed data |
| Service | `ui/services.json`, `src/notes_service.*`, `notes_editor.cpp`, `notes_actions.cpp` | observables (`rows`, `folders`, `tags`, `blocks`, `current`, `info`) and the manifest methods the TSX calls |
| Store | `ui/store.tsx` | a zustand-shaped store for UI prefs (theme, language, text size) |
| Persistence | `src/persistence.*` | appfw `Storage` (library, prefs) and `ShellService` pickers + plain-file Storage (export/import) with a completion queue back to the UI thread and a save phase |
| Composition root | `src/app_root.*`, `src/main.cpp` | router, locale, store, service and the window `OverlayService` (`attach_overlays`) in one frozen `ServiceContext`; window or `--capture` |
| Tests | `tests/notes/` and `samples/notes/tests/` | pure model tests, `TestApp` flows for every feature, persistence over the fake file system |
| Goldens | `tests/golden/notes/` | lavapipe captures of ten screens, compared by `scripts/ci/notes_app_lane.py` |

Run it from the project root (the library sheets, the theme and `locales/` load from there):

```bash
cmake --preset dev -DTESSERA_SOURCE_DIR=/path/to/Tessera
cmake --build --preset dev
./build/dev/notes                         # the window, first launch shows the empty-state hint
./build/dev/notes --seed 5000             # a large library (the list shows the first 4096)
./build/dev/notes --capture out.png --seed --route /trash --width 420 --height 700
```

`--capture` also takes `--open ID`, `--tag NAME`, `--query TEXT`, `--check K`, `--theme`, `--lang`, `--scale`.

## What to do first

1. Declare the data as a service (`services.json`) and keep the rules in C++; TSX reads observables.
2. Build the composition root once and hand its `ServiceContext` to the generated root.
3. Declare `useHotkeys` where it is used; the context and the accelerator dispatch reach nested components (#1216, #1217). Guard by route in the service when a screen stays mounted.
4. Let the host drive virtual lists: the window driver and `TestApp` realize the rows after layout (#1218), and a row is a component (#1219).
5. Persist through `Storage`; deliver results with the completion queue.
6. Publish finished strings and scalar counts next to records: `t()` arguments and conditions cannot read
   record fields (#1245, #1250).
7. Test with `TestApp` and capture goldens from lavapipe only, never by hand.

## The app runtime

`app::AppRuntime` (`tessera/app/app_runtime.hpp`) owns the window device group, the completion
queue with its cross-thread wake, and the I/O worker whose results that queue delivers:

```cpp
tessera::app::AppRuntime runtime(device_options);      // declare first: it outlives the windows
tessera::app::MountedApp mounted(app, root, scheduler); // build, mount; unmounts on scope exit
tessera::app::WindowHost host(root, sheet, options, runtime.device(), &scheduler);
runtime.run(host, app);                                // frame hooks, behaviors, the window loop
runtime.shutdown();                                    // before anything an I/O job uses dies
```

`tessera new` writes this shape. Services that need file or network work take `runtime.io()` and
`runtime.completions()`. Persistence needs no wiring of its own: `runtime.open_storage` returns a
`Storage` (`tessera/appfw/storage.hpp`) that the runtime owns, on the native file system, with
the root directory created. Call it at start-up:

```cpp
tessera::appfw::StorageConfig config;
config.root = "my-data";
tessera::appfw::Storage& storage = runtime.open_storage(config);
```

A deterministic test or a different file system still builds `Storage` itself.

Two things need no call at all. The host drives the `NavController` built over its scheduler: it
pushes the table's initial route at the first frame (unless the app pushed one, a deep link for
instance) and publishes each later request at a frame boundary. The window also blinks the caret of
the focused text field. Back and forward need no call either: the mouse's side buttons, Alt+Left /
Alt+Right and the browser keys walk the route history (`set_back_handler` and
`set_forward_handler` run before it). To take either over, set `NavControllerConfig::host_driven = false` and call
`commit()` yourself, or set `WindowOptions::caret_active` and `caret_target_fn`
(`app::CaretSeam` answers both). `runtime.run` is `attach`, `bind_behaviors` and `host.run`; call
those instead to keep the binding (`set_after_input`) or to add frame hooks
(`add_frame_hook`).

## Workarounds the app carries

| Need | Workaround | Gap |
| --- | --- | --- |
| Clickable rows | a `ListRow` component; its click passes the row id and Ctrl to `pick_id` (a row handler may also read the loop record's fields directly, #1239) | — |
| More than 4096 rows | the generated geometry now grows to 1048576; the notes service may lift its cap | #1244 |
| Enter in a text field | Ctrl+Enter hotkey with `allowInTextInput` | #1246 |
| Narrow window | `@media (max-width: 760px)` plus classes on the body; the app hands the window/capture paths a `PreparedStyleSheet`, so the rule follows the window size and re-resolves on a drag-resize (#1251) | — |
| Highlight spacing, markdown runs | `white-space-collapse: preserve` on the run's class | — (fixed, #1252) |
| Multi-line note body | `TextArea` with `rows`/`wrap` (see [`text-editing-v1.md`](../specs/text-editing-v1.md) section 7) | — (fixed, #1252) |

## Gaps found while building it

Each gap has an issue with a minimal repro; the sample carries a workaround and a comment naming it.

| Gap | Issue |
| --- | --- |
| A list item template cannot take a dynamic class | [#1240](https://github.com/thnak/Tessera/issues/1240) |
| Handler argument papercuts | [#1222](https://github.com/thnak/Tessera/issues/1222) |
| Diagnostics of imported components name the entry file | [#1223](https://github.com/thnak/Tessera/issues/1223) |
| Multi-component layout: developer classes live in `--out`; a custom command lists outputs by hand | [#1224](https://github.com/thnak/Tessera/issues/1224), [#1237](https://github.com/thnak/Tessera/issues/1237) (host `display: contents` default and `Routes` `className` fixed; the hand-kept output list remains but is now guarded, see below) |
| No runtime loader for `locales/*.json` | [#1226](https://github.com/thnak/Tessera/issues/1226) |
| No zustand `persist` adapter | [#1227](https://github.com/thnak/Tessera/issues/1227) |
| Automation ids repeat across list rows that hold components | [#1241](https://github.com/thnak/Tessera/issues/1241) |
| `t()` arguments cannot read record fields | [#1245](https://github.com/thnak/Tessera/issues/1245) |
| A template in a component prop cannot read a record field (`` count={`${f.count}`} ``): the service publishes `Folder.count` and `TagItem.count` as text | none filed |
| No `onSubmit` on a controlled text field | [#1246](https://github.com/thnak/Tessera/issues/1246) |
| String `+` and `.length` are not lowered | [#1250](https://github.com/thnak/Tessera/issues/1250) |

Fixed directly while building the sample:

- `app::AppRuntime` (#1238) owns what surrounds the windows; see "The app runtime" above. The
  sample keeps its `CommittingRouter`, because its tests and captures navigate with no window loop.
- The destructive confirmations use the library modal `AlertDialog` (#1248) instead of an inline
  strip: `ListPane` binds `open` to the pending confirmation and its actions to
  `confirm()`/`cancel()`, so the host supplies the scrim, focus trap, Escape-to-cancel and focus
  restore. `AppRoot` provides the window's `OverlayService` through `attach_overlays`; the window,
  capture and record paths mount the generated app once the host exists (and unmount it before the
  host dies).
- Export/Import reaches the user's own JSON file through `ShellService`'s save/open picker and
  `Storage::read_file`/`write_file` (plain bytes, no envelope), replacing the storage-root
  `notes-export.json` workaround (#1247); tested with `FakeShell` and the fake file system in
  `notes_persist_tests`.
- ADR-040 bases rewrote `Self::member` but not `&Name::member`, so `useThemeState` environment
  consumers failed to compile (`emit_base.cpp`).
- A window built on a group that already had a completion wake crashed in the constructor.
- `TestApp::mount(component, context)` mounts a service-reading component and renders it once.
- `TestApp::mount(component, context)` attaches the scheduler before `mount(context)`, so nested children render their `t()` props (#1249).
- `TestApp` resolves the stylesheet against the configured window, so viewport `@media` rules answer
  (`tests/unit/testing/kit_tests.cpp`).
- `WindowHost` and `capture_frame`/`capture_sequence` take a `PreparedStyleSheet`
  (`ui::style::prepare_stylesheet(css)`), resolved against the window/capture size and re-resolved
  when a resize crosses a breakpoint, so viewport `@media` rules follow the window (#1251); a
  `CompiledStyleSheet` keeps its frozen answer. Tests: `app_capture_prepared_sheet` (unit) and
  `app_window_prepared_sheet` (GPU).
- `WindowHost::device()` lends the window's RHI device to hosted content (caller-owned textures
  in a node, the gallery `ChartsHost` shape) in window mode, the twin of capture mode's
  `CaptureOptions::lend_device` (#1703). It returns the device-group's device, or `nullptr` when
  the group has no usable backend; the borrow ends with the host (or the group), and a
  device-loss recovery may replace it, so re-read it rather than caching it. `AppHost` stays
  device-free by design; an app that owns its `WindowDevice` may use `WindowDevice::device()`
  instead. Test: `app_window_multi` (GPU).
- A component prop named `id` is a prop in a list template, not node metadata (#1220).
- A handler passes a text field's `e.value` to a service call (#1221).
- The context and accelerator dispatch reach nested components (#1216, #1217); the host drives `VirtualList` and a row can be a component (#1218, #1219).
- The composition root reads its `SupportedLocale` table from the generated `notes_locales.hpp`
  instead of a hand-kept `kLocales` (#1234).
- A `useEffect` whose body is setter and service calls (its `return () => ...` cleanup too, #1235) needs no `bind::` region, and `[current.id]` lists a field of a `useObservable` record (#1228); a handler passes `e.value` to a service call or store action, and every readable payload-record field (plus scalar callback values from select/slider-style props) is available to handler expressions (#1221, #1235).
- The window no longer opens blank: the route is pushed, `--seed` applies and the first list sync
  realizes rows before the first layout (#1231).
- A component host is `display: contents` by default (ADR-136, #1237): the hand-written
  `Shell, NoteList, … { display: contents; }` rules are no longer needed for layout sharing, and a
  `<Routes className="…">` styles its wrapper (router-shim-v1 section 4.1, #1237). A `flex-grow` or
  `flex-shrink` declared on the host travels to the first real box below it when that box declares
  none of its own (ADR-136 decision 6), so `.page > * { flex-shrink: 0 }` keeps holding components.
  Margins declared on the host travel the same way, edge for edge (decision 7), so
  `.row > * { margin-inline-end: … }` still spaces components between each other. The one
  deliberate exception is a host above a `<Scroll>`, whose content extent is measured from direct
  children's bounds — see the comment in `samples/notes/ui/app.css`.
- The codegen output list is still hand-kept in the sample CMake files (#1237 item 3, guarded
  by #1224 item 2): a custom command must name its outputs at configure time, before the CLI
  exists, and the two candidate mechanisms (a depfile, which only Ninja reads on the
  custom-command path, and a configure-time `--list-outputs --dry-run`, which needs the tool
  built first) each break a lane the samples support today. `--list-outputs` writes the real
  list after a run, and `scripts/check_sample_outputs.py` replays each sample's codegen call
  and fails on drift; the Linux lane runs it after its full build, where the CLI already
  exists. The component lists in `GROUP` variables keep the hand list to one line per component.

## What a complete-app author still cannot do

- Give a row a dynamic class (#1240). Closing over a loop record's fields in a row handler works (#1239): `onClick={() => open(n.id)}` and a component's `onOpen={() => open(n.id)}` both capture only the read fields.
- Load a locale or persist a store without hand-written glue (#1226, #1227).
- Submit a field with Enter (#1246).
