# Building a native app

How the Notes sample ([`samples/notes`](../../samples/notes/README.md)) is put together, and where a
complete native app still has to work around the framework. Everything here runs on the shipped
pipeline: TSX, `tessera_codegen`, C++, the native window driver (Vulkan). No Wasm, no Studio.

## Shape of the app

| Piece | Where | What it shows |
| --- | --- | --- |
| Screens | `ui/*.tsx` | `Routes`/`Route`/`Outlet`/`NavLink`, `VirtualList`, `TextInput`, `useHotkeys`, `useThemeState`, `t()` |
| Services | `ui/services.json`, `src/notes_service.*` | a C++ service with observables (`items`, `current`, `count`), read by `useService` |
| Store | `ui/store.tsx` | a zustand-shaped store for UI prefs (query, theme, language) |
| Persistence | `src/persistence.*` | appfw `Storage` (atomic save/load on a worker) plus a `CompletionQueue` back to the UI thread |
| Composition root | `src/app_root.*`, `src/main.cpp` | router, locale, store and service wired into one frozen `ServiceContext`; window or `--capture` |
| Tests | `tests/notes_tests.cpp` | `TestApp` (no window): flows, keyboard, search, theme, language, restart |
| Goldens | `tests/golden/notes/` | three lavapipe captures, compared by `scripts/ci/notes_app_lane.py` |

Run it from the project root (the library sheets, the theme and `locales/` load from there):

```bash
cmake --preset dev -DTESSERA_SOURCE_DIR=/path/to/Tessera
cmake --build --preset dev
./build/dev/notes                       # the window
./build/dev/notes --capture out.png --seed   # one windowless frame
```

## What to do first

1. Declare the data as a service (`services.json`) and keep the rules in C++; TSX reads observables.
2. Build the composition root once and hand its `ServiceContext` to the generated root.
3. Put every `useHotkeys` on the root component (see #1217) and guard by route in the service.
4. Let the host drive virtual lists: the window driver and `TestApp` realize the rows after layout (#1218), and a row can be a component (#1219).
5. Persist through `Storage`; deliver results with the completion queue.
6. Test with `TestApp` and capture goldens from lavapipe only, never by hand.

## Gaps found while building it

Each gap has an issue with a minimal repro; the sample carries a workaround and a comment naming it.

| Gap | Issue |
| --- | --- |
| Child components never receive the `ServiceContext` (the sample attaches each child by hand) | [#1216](https://github.com/thnak/Tessera/issues/1216) |
| `useHotkeys` in a child component never fires | [#1217](https://github.com/thnak/Tessera/issues/1217) |
| A handler or callback prop in a list item template cannot read a loop record (the sample passes the row id) | [#1239](https://github.com/thnak/Tessera/issues/1239) |
| A list item template cannot take a dynamic `className`, `aria-label` or `id` (the sample prints a marker) | [#1240](https://github.com/thnak/Tessera/issues/1240) |
| Automation ids repeat across list rows that hold a component instance (the sample taps by bounds) | [#1241](https://github.com/thnak/Tessera/issues/1241) |
| A service call cannot take an event payload (`e.value`) | [#1221](https://github.com/thnak/Tessera/issues/1221) |
| Handler argument papercuts (template literal, ternary, `boolean` vs `bool`) | [#1222](https://github.com/thnak/Tessera/issues/1222) |
| Diagnostics of imported components name the entry file | [#1223](https://github.com/thnak/Tessera/issues/1223) |
| Multi-component layout: developer classes live in `--out`, host boxes need `display: contents` | [#1224](https://github.com/thnak/Tessera/issues/1224) |
| No frame-boundary hook or app runtime helper (router commit, row sync) | [#1225](https://github.com/thnak/Tessera/issues/1225) |
| No runtime loader or generator for `locales/*.json` | [#1226](https://github.com/thnak/Tessera/issues/1226) |
| No zustand `persist` adapter | [#1227](https://github.com/thnak/Tessera/issues/1227) |
| Library `TextField` string payload | [#1091](https://github.com/thnak/Tessera/issues/1091) |

Fixed since: the window host and `TestApp` drive `VirtualList` (the generated `sync_virtual_lists()`
is an `UpdateTicket::sync` hook the host calls after layout, and `tessera_app` links `tessera_virtual`,
#1218); a `VirtualList` item template takes a component instance (#1219).

Fixed directly while building the sample:

- ADR-040 bases rewrote `Self::member` but not `&Name::member`, so `useThemeState` environment
  consumers failed to compile (`emit_base.cpp`).
- A window built on a group that already had a completion wake crashed in the constructor
  (`WindowDevice::register_window` asked the host for its window before it existed).
- `TestApp::mount(component, context)` mounts a service-reading component and renders it once.
- A component prop named `id` is a prop of that component in a list template, not node metadata (#1220).
- A handler passes a text field's `e.value` to a service call (#1221).
- A `useEffect` whose body is setter and service calls needs no `bind::` region, and `[current.id]`
  lists a field of a `useObservable` record (#1228).

## What a complete-app author still cannot do

- Close over a loop record in a row handler, or give a row a dynamic class (#1239, #1240); a row is a component with an id callback, and the selection marker is a character.
- Use hotkeys, services or `t()` in nested components without the manual attach (#1216, #1217).
- Load a locale or persist a store without hand-written glue (#1226, #1227).
