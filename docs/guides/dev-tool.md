# Developing without a C++ rebuild (`tessera_dev`)

`tessera_dev` runs a project folder through the TSX interpreter, the same evaluation as the web
Studio and [`tessera_preview`](preview-cli.md), and keeps it running: click and type, navigate,
take screenshots, read diagnostics, and save a `.tsx` or `.css` file to see it applied with the
state kept. It opens no window; the screen is what `screenshot` writes.

The project's own C++ does not run (see [What is not there](#what-is-not-there)).

## Build and run

The target is `tessera_dev`, built with the other preview tools:

```bash
cmake --preset dev
cmake --build --preset dev --target tessera_dev
T=build/dev/src/compiler/codegen/tessera_dev
$T path/to/project                                  # a session on stdin and stdout
$T shot path/to/project --route /settings --out settings.png
```

The folder needs a `tessera.json` with `app.entry`. Package imports (`tessera-ui`, `packages` of
`tessera.json`) resolve as in a native build; only the files the project imports are loaded. A
package that the build would stage and that is not in the project folder is read from the Tessera
checkout's `packages/` (`--packages DIR` or `TESSERA_PACKAGES_DIR` overrides). A CMake build tree
inside the project (a folder with `CMakeCache.txt`) is not loaded.

| Option | Meaning |
| --- | --- |
| `--route PATH`, `--link URL` | start route; a link's scheme is dropped (`app://orders/4` is `/orders/4`) |
| `--width N`, `--height N`, `--scale F` | logical viewport (default: `tessera.json` `window`) and device scale |
| `--scheme light\|dark` | `prefers-color-scheme` |
| `--stylesheet FILE` | a sheet the app's C++ attaches; repeatable, in attach order |
| `--theme-asset FILE`, `--theme ID` | theme asset and active theme |
| `--font FILE` | text face, repeatable (default: the test font of the checkout) |
| `--persist`, `--state-dir DIR`, `--state NAME` | [saved state](#state) |
| `--backend vulkan\|null` | `null` has no pixels, for trees and diagnostics only |
| `--no-watch` | session only: reload on request only |

Exit codes: 0 done, 1 the project produced no screen (`shot`), 2 usage or setup.

**Stylesheets your C++ attaches.** An app that loads a sheet or theme from C++ (no TSX file imports
it) looks unstyled here until you name it with `--stylesheet` or `--theme-asset`. The diagnostic
`TESSERA_DEV_SHEET_UNUSED` lists the candidates. A theme your C++ selects through a class of a
service value cannot be selected from the command line.

## Session protocol

One JSON object per line each way, the envelope of the
[devtools protocol](../specs/devtools-protocol-v1.md): a request has `id`, `cmd` and the command's
arguments beside them; the reply has the same `id`, `ok`, and `result` or `error`.

```json
{"id":"1","cmd":"click","text":"Add"}
{"id":"2","cmd":"screenshot","path":"/tmp/after.png"}
```

The first line is a `ready` event, and each file change sends a `reload` event. Both carry `ok`,
`running`, `route`, `routes`, `droppedCells` and `diagnostics`.

| `cmd` | Arguments | Does |
| --- | --- | --- |
| `status`, `diagnostics` | | the fields of the events above |
| `snapshot`, `tree` | | the node tree: ids, roles, text, bounds |
| `click` | `uiId`, or `text`, or `x` and `y` | a press |
| `type` | `text`, optional `uiId` | types into the focused field (`uiId` is pressed first) |
| `setValue` | `value`, optional `uiId` | selects all, then types |
| `key` | `key`, optional `modifiers` (`shift`, `ctrl`, `alt`, `meta`) | a `KeyboardEvent.key` name |
| `navigate`, `back` | `path` | moves the router |
| `advance` | `ms` | advances the clock: timers fire only here |
| `screenshot` | `path` | writes a PNG |
| `viewport` | `width`, `height`, optional `scale` | resizes, keeping state |
| `theme` | `scheme` (`light`, `dark`) or `theme` | switches and rebuilds |
| `reload` | | reads the files again |
| `state.list`, `state.save`, `state.load`, `state.delete`, `state.clear` | `name` | [saved state](#state) |
| `close` | | ends the session (so does closing stdin) |

Time is a manual clock: each input advances it enough for transitions to finish, and nothing else
moves it, so a script gives the same screens every run.

## Reload

The folder (and every file given by option) is checked four times a second. A save rebuilds the
program and carries state by component, cell and type, the Studio's rule
([`compiler-wasm.md`](../design/compiler-wasm.md)). A cell whose type changed starts at its
initializer and is listed in `droppedCells`. A file that does not compile keeps the last good tree
and reports file, line and message. Dot folders, `node_modules`, `build*` and `generated` are not
watched.

## Routes

The routes are the `<Route path>`s of the program, matched like the runtime's route table.
`useNavigate`, `Link`, params and query values work. Guards, loaders, deep-link hosts,
`useBlocker` and writing query values are native-only and are not modelled.

## State

The state folder is `PROJECT/.tessera/dev-state` (`--state-dir`); add it to `.gitignore`. It is
never the app's own data folder.

**`useStorage` / `useStorageJson`** values are kept in memory, so they are gone when the session
ends. With `--persist` they are written to `<state-dir>/storage` with the runtime's entry names and
format ([`dom-substitutes-v1.md`](../specs/dom-substitutes-v1.md), section 11).

**Saved states** are named snapshots of the whole session: every state cell of every component,
the route history and the `useStorage` entries, in `<state-dir>/snapshots/<name>.json`. They work
with or without `--persist`.

```json
{"id":"3","cmd":"state.save","name":"full-cart"}
```

```bash
$T path/to/project --state full-cart                 # resume there
$T shot path/to/project --state full-cart --out cart.png
```

Loading replaces the stored entries with the snapshot's. After an edit, a cell that no longer
matches starts at its initializer and is reported. `state.clear` forgets cells, route and entries,
and leaves saved states alone. Record cells are not saved.

## Diagnostics

Compiler and stylesheet errors keep their own codes. The session adds:

| Code | Meaning |
| --- | --- |
| `TESSERA_DEV_COMPILE`, `_FILE`, `_THEME` | the reload, a named file or the theme asset failed |
| `TESSERA_DEV_SHEET_UNUSED` | a project sheet nothing imports |
| `TESSERA_DEV_SERVICE_DEFAULT` | a C++ observable reads its default value |
| `TESSERA_DEV_CALL_IGNORED` | a C++ service call did nothing |
| `TESSERA_DEV_DEGRADED`, `_UNSUPPORTED` | a value was left empty, or a construct left out |
| `TESSERA_DEV_UNRUN`, `_EFFECT` | a handler or effect could not run |
| `TESSERA_DEV_ROUTE_UNKNOWN` | no route matches the path |
| `TESSERA_DEV_STORAGE_MEMORY` | `useStorage` without `--persist` |

## What is not there

- **Developer C++.** Services, their observables and calls (including store actions implemented as
  services) read defaults or do nothing, so data that C++ supplies is missing. Awaited service
  calls never answer.
- **Constructs the preview cannot build** (virtualized lists, custom elements) are left out and
  reported.
- **`@import` inside an attached sheet** is not followed.
- **A live window.** Use the native build for input feel, performance and platform behaviour.
- **Build-staged files.** A file that only a CMake step copies beside the project is not found.
