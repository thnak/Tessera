# Developing without a C++ rebuild (`tessera_dev`)

`tessera_dev` runs a project folder through the TSX interpreter, the same evaluation as the web
Studio and [`tessera_preview`](preview-cli.md), and keeps it running: click and type, navigate,
take screenshots, read diagnostics, and save a `.tsx` or `.css` file to see it applied with the
state kept. By default it opens no window and the screen is what `screenshot` writes;
[`--window`](#a-live-window) shows it live.

`tessera_dev` does not run the project's own C++ ([mock services](#mock-services) can answer for it). An app builds its own
[dev binary](#your-c-in-the-dev-session) for that: the same tool with the app's services linked in.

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
| `--no-mocks` | ignore the project's [mock services](#mock-services) |
| `--mock ID` | app dev binary only: a mock answers this interface; repeatable |
| `--window` | session only: [a live window](#a-live-window) |

Exit codes: 0 done, 1 the project produced no screen (`shot`), 2 usage or setup.

**Stylesheets your C++ attaches.** An app that loads a sheet or theme from C++ (no TSX file imports
it) looks unstyled here until you name it with `--stylesheet` or `--theme-asset`. The diagnostic
`TESSERA_DEV_SHEET_UNUSED` lists the candidates. A theme your C++ selects through a class of a
service value cannot be selected from the command line.

## Session protocol

One JSON object per line each way, the envelope of the
[devtools protocol](../specs/devtools-protocol-v1.md): a request has `id`, `cmd` and the command's
arguments beside them; the reply has the same `id`, `ok`, and `result` or `error`.

A line is at most 1 MiB, the harness protocol's cap. A larger reply is an `internal` error with
detail `lineCap` (the command itself ran), and a large tree's `snapshot` is one: give `snapshot`,
`tree`, `status`, `diagnostics`, `state.list` or `mocks.list` a `path` to write the result to that
file and get the path back. An event over the cap carries `event`, `ok` and the diagnostic
`TESSERA_DEV_LINE_CAP`. A window takes the next request once you have read the earlier replies.

```json
{"id":"1","cmd":"click","text":"Add"}
{"id":"2","cmd":"screenshot","path":"/tmp/after.png"}
```

The first line is a `ready` event, and each file change sends a `reload` event. Both carry `ok`,
`running`, `route`, `routes`, `droppedCells` and `diagnostics`.

| `cmd` | Arguments | Does |
| --- | --- | --- |
| `status`, `diagnostics` | `path` (optional) | the fields of the events above |
| `snapshot`, `tree` | `path` (optional) | the node tree: ids, roles, text, bounds |
| `click` | `uiId`, or `text`, or `x` and `y` | a press |
| `type` | `text`, optional `uiId` | types into the focused field (`uiId` is pressed first) |
| `setValue` | `value`, optional `uiId` | selects all, then types |
| `key` | `key`, optional `modifiers` (`shift`, `ctrl`, `alt`, `meta`) | a `KeyboardEvent.key` name |
| `scroll` | `dx`, `dy`, optional `x`, `y` (default: the centre) | scrolls the container under the point, in logical pixels |
| `navigate`, `back` | `path` | moves the router |
| `advance` | `ms` | advances the clock: timers fire only here |
| `screenshot` | `path` | writes a PNG |
| `viewport` | `width`, `height`, optional `scale` | resizes, keeping state |
| `theme` | `scheme` (`light`, `dark`) or `theme` | switches and rebuilds |
| `reload` | | reads the files again |
| `state.list`, `state.save`, `state.load`, `state.delete`, `state.clear` | `name` | [saved state](#state) |
| `mocks.list`, `mocks.trace`, `mocks.reset` | `path` (trace, optional) | [mock services](#mock-services) |
| `close` | | ends the session (so does closing stdin) |

Time is a manual clock: each input advances it enough for transitions to finish, and nothing else
moves it, so a script gives the same screens every run.

## Your C++ in the dev session

A dev binary links the app's own library with the interpreter. The C++ is compiled once; a
`.tsx`, `.css` or theme edit then applies without a rebuild, over the running services. This is
the trusted, debug-time reload of [ADR-140](../../decisions/ADR-140-tsx-interpreter-tier.md)
section 7: the app's own targets link none of it.

```cmake
tessera_add_component_library(notes_core TSX ui/App.tsx ...)   # the app's library, as usual
if (COMMAND tessera_add_dev_app)
    tessera_add_dev_app(notes_dev APP notes_core SOURCES dev/dev_app.cpp)
endif ()
```

```bash
cmake --build build --target notes_dev
./build/notes_dev --window            # or a session on stdin, as tessera_dev
```

`tessera_add_dev_app(<target> APP <library> SOURCES <files> [ROOT <dir>] [LIBRARIES <libs>])`
defines a target that is `EXCLUDE_FROM_ALL` and never installed. `ROOT` (default: the current
source directory) is the project folder; the binary runs in it, so relative paths of the app's C++
resolve. It needs a Tessera source tree (`add_subdirectory`); an installed SDK has no dev tool, and
there the function is not defined.

The dev source is the app's composition root without its window, against
[`tessera/dev/app.hpp`](../../tools/dev/include/tessera/dev/app.hpp):

```cpp
class MyDev final : public tessera::dev::App {
    tessera::appfw::ServiceContext& services() override;       // frozen, every useService<T>
    tessera::dev::AppStyle style() override;                   // sheets, theme asset, fonts
    std::string theme_id() override;                           // the theme C++ selects now
    void commit() override;                                    // e.g. NavController::commit()
    bool native(const tessera::dev::NativeEvent&) override;    // `// bind::` handlers
};
std::unique_ptr<tessera::dev::App> tessera::dev::make_app(const AppContext&, std::string& error);
```

[`samples/notes/dev/dev_app.cpp`](../../samples/notes/dev/dev_app.cpp) is a complete one. Give the
app demo data there; the dev binary should not write into the app's real data folder.

**What is connected.** The build generates a bridge from `ui/services.json` and the project's
stores: observables are read and subscribed, calls run, an awaited call resumes its handler when
the C++ task finishes, and `RouterService` drives the session's routes. A member the generator
cannot convert is named in the build log. Changes to `services.json`, to C++ or to the *logic* of a
store need a rebuild.

**What is not.** `LocaleService` (the language does not switch), `useResource`, and the members of
a developer component class: a `// bind::` handler reaches C++ only through `App::native`, which
you write. C++ state survives a reload, because the process does, but
[saved states](#state) do not hold it.

## Mock services

A `*.mock.ts` file answers for a service of `ui/services.json`, so a screen can be seen loaded, failing or empty
without C++. It is picked up automatically (dot folders, `node_modules`, `build*`, `generated` and `packages`
are skipped) and applied again on save.

```ts
export default defineMock({
  interface: "demo.shop",                      // the service's `id`
  methods: {
    load: (args, ctx) => ctx.callIndex === 0
      ? { error: { code: "E_DOWN", message: "the shop is down" }, delayMs: 500 }
      : { value: "ready", delayMs: 500 },
  },
  observables: {
    count: (args, ctx) => ({ value: ctx.session.count ?? 0 }),
  },
});
```

The reply of an awaited call with `delayMs` waits for `advance`, so a loading state can be screenshotted:
press, `screenshot`, `advance` 500, `screenshot`. The TypeScript a mock may use, how values are checked and
the limits are in [studio-mock-services-v1](../specs/studio-mock-services-v1.md#16-the-native-dev-tool).

**One real service, mocked in part.** In an app dev binary mocks are off until named. `ctx.real` is the real
value of an observable, and what the mock does not list stays C++.
[`samples/notes/mocks/notes.mock.ts`](../../samples/notes/mocks/notes.mock.ts) makes every save fail this way:

```bash
./build/notes_dev --mock tessera.sample.notes   # the real library; Ctrl+S shows "Save failed"
$T samples/notes                                # the same mock with its sample rows, no C++
```

| Command | Answers |
| --- | --- |
| `mocks.list` | each file: interface, `bound`, `unbound` or `error` with the reason, whether it serves, its members and call count |
| `mocks.trace` | the calls in order, the [trace of section 7](../specs/studio-mock-services-v1.md#7-trace); `path` writes it to a file |
| `mocks.reset` | forgets `ctx.session`, counters, the trace and the mock clock |

A broken mock never stops the screen: it is a `TESSERA_MOCK_*` diagnostic with file, line and column, and the
service behaves as if it had no mock. [Saved states](#state) hold each `ctx.session` and the counters.

## A live window

`--window` shows the running tree in the app window host, with the same commands on stdin and the
same events on stdout. Time is real there, so timers and transitions run by themselves.

Tab moves through the same stops as in the built app (links, `tabIndex` nodes, controls) and shows
the app's `:focus-visible` rule; a `Text` with inline spans is not previewed yet.

The window takes the left button, the wheel, keys, typed text and IME composition, and follows its
own size and scale. It has no right or middle button, drag and drop, clipboard or pointer shapes,
and it is not exposed to accessibility tools. A `viewport` command lasts until the window is
resized. A `screenshot` is answered when the GPU has finished, without blocking the window. Closing
the window or sending `close` ends the session; the end of stdin does not.

**Reloading while you use it.** The window looks for edited files, reads them and compiles on a
worker thread, and keeps the old screen live meanwhile: clicks, typing and timers go on, and the
state they change is what the new screen starts from. The swap itself (building the new tree and
laying it out) runs on the window's thread, so the window still pauses for that part, which grows
with the size of the tree. One build is out at a time; a later save is picked up by the next check.
`reload`, `theme`, `state.load` and `state.clear` are answered once their build has been applied, and
the lines sent after them wait until then. A build that is superseded or still running when the
window closes is cancelled between its stages and its thread is joined. The mock services' files and
the fonts are read on the window's thread (fonts only at start).

It needs a build with the app window host and the Vulkan backend; elsewhere `--window` says so.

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

State a `secure` field fills is secret ([ADR-164](../../decisions/ADR-164-secret-state.md)): saved
states, `state.list`, snapshots and the mock trace leave it out, and a reload or a load starts the
field empty.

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

- **Developer C++ in `tessera_dev`.** Without a [mock](#mock-services), services, their observables and
  calls read defaults or do nothing, so data that C++ supplies is missing and awaited calls never answer. Build the app's
  [dev binary](#your-c-in-the-dev-session).
- **Images and vector assets** are not drawn: the space is laid out and left empty.
- **`VirtualGrid` and custom elements** are left out and reported. A `VirtualList` is built whole
  when the dev session has it (every row, no windowing), so it is not a performance measure.
- **`@import` inside an attached sheet** is not followed.
- **The native build** remains the judge of input feel, performance and platform behaviour.
- **Build-staged files.** A file that only a CMake step copies beside the project is not found.
