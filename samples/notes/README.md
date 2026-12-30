# notes

A complete native Notes app, scaffolded with `tessera new --template settings` (issue #77) and grown into a real
application: routes, a virtual list, search, a create/edit/delete form, a store, saved notes, English and
Vietnamese, light and dark themes, hotkeys, tests and lavapipe goldens. The walkthrough and the list of
framework gaps it found are in [docs/guides/native-app.md](../../docs/guides/native-app.md).

`ui/` holds the screens, `src/` the developer classes, the `NotesService`, persistence and the composition
root; the tree below is the original scaffold.

## What is here

```text
notes/
|-- tessera.json        project configuration (docs/specs/project-config-v1.md)
|-- CMakeLists.txt      builds the app against a Tessera checkout or SDK
|-- src/
|   |-- main.cpp        window, --capture, --seed and the other flags
|   |-- model.*         notebooks, entries, filters, search (pure C++)
|   |-- markdown.*      markdown-lite runs; history.hpp undo/redo; transfer.* JSON; seed.* sample data
|   |-- notes_*.cpp     NotesService: rows, editor, actions (manifest methods of ui/services.json)
|   |-- persistence.*   Storage (library, prefs) + ShellService picker/plain-file export/import
|   |-- app_root.*      composition root (router, locale, store, service)
|   `-- *.hpp/.cpp      one developer class per component (ADR-040)
|-- tests/              model, TestApp and persistence tests (registered from tests/notes/)
|-- locales/            en.json, vi.json
`-- ui/                 App, Shell, NotesNav, ListPane, NoteEditor, TrashDetail, SettingsPage, ... .tsx; app.css
```

`generated/` and `build/` are build output: `tessera_codegen` writes `App.g.hpp` there and
they are gitignored. Never edit `App.g.hpp`; change `ui/App.tsx` and regenerate.

## Build it

`tessera new` downloaded nothing, so the framework has to be somewhere already.

```bash
# Route B (works today): build against a Tessera checkout.
cmake --preset dev -DTESSERA_SOURCE_DIR=/path/to/Tessera
cmake --build --preset dev
./build/dev/notes --frames 120
./build/dev/notes --frames 120 --trace out/trace.json   # opens in ui.perfetto.dev
# A scripted demo session as PNG frames (fixed-step clock, lavapipe-exact), for the README video:
./build/dev/notes --record frames --seed --width 1100 --height 720   # frames/frame_0000.png ...

# Route A: an installed Tessera SDK providing TesseraConfig.cmake (issue #77 task 2,
# not released yet).
cmake --preset dev -DCMAKE_PREFIX_PATH=/path/to/tessera-sdk
```

Requirements are the framework's (docs/guides/getting-started.md): CMake >= 3.24, a C++23
compiler, the Vulkan SDK with `VULKAN_SDK` set and `glslc` on `PATH`, and a font.

## Regenerate

```bash
tessera_codegen --write --out generated --namespace notes --root . ui/App.tsx   # CMake lists every component
```

CMake runs that for you. The developer class `src/App.hpp`/`App.cpp` is written once and is
never rewritten by the generator (ADR-040).

## Add a component

1. Create `ui/Widget.tsx`.
2. Put `// Note: bind::<id>` next to logic that needs developer C++.
3. Regenerate; the generator scaffolds `Widget.hpp`/`.cpp` into `generated/` once.
4. Move or copy that class next to `src/App.hpp` and fill in the members.


## Mock a service

`mocks/notes.mock.ts` makes every save fail. `tessera_dev samples/notes` runs the screens over its sample
rows without C++; `notes_dev --mock tessera.sample.notes` keeps the real service and changes only the save
state ([dev tool, mock services](../../docs/guides/dev-tool.md#mock-services)).

## The component library

This template imports Heading, Divider, Spacer, Stack, Switch, RadioGroup, Radio and Button from
the bundled `tessera-ui` package (the `packages` entry of `tessera.json`). CMake copies the
package into `packages/` (gitignored) from `-DTESSERA_SOURCE_DIR` or `-DTESSERA_PACKAGES_DIR`; the
app loads its stylesheets and the Instrument theme from there at run time, so run it from the
project root.

Version control is yours to initialise: `tessera new` does not run `git init`.
