# ADR-118: Persisted state (`useStorage`, `useStorageJson`) and the remaining DOM substitutes

- Status: Implemented
- Date: 2026-12-09
- Area: app-framework
- Issues: #1527
- Evidence: [emit_storage.hpp](../src/compiler/codegen/src/hooks/emit_storage.hpp), [state_storage.cpp](../src/appfw/state_storage.cpp) and [dom_substitutes.cpp](../src/compiler/analyzer/src/dom_substitutes.cpp) implement `useStorage`/`useStorageJson`.
- Related: issue #1527, [ADR-110](ADR-110-dom-browser-api-substitutes.md) (this is the "own ADR" its decision 1 asked for
  the typed value), [ADR-050](ADR-050/README.md) (service requirements),
  [ADR-104](ADR-104-timers-and-async-in-effects.md) (the implicit-service precedent), [ADR-041](ADR-041-layout-observation.md),
  [dom-substitutes-v1.md](../docs/specs/dom-substitutes-v1.md) sections 6 and 10, [ir-v1.md](../docs/specs/ir-v1.md)
- History: **Proposed** (implemented; the owner confirms the points marked "owner" below)

## Context

ADR-110 left `useStorage` string-only and said a typed value needs a serialization format, so it gets its own decision.
The same landing finishes the substitutes that need no host wiring: `useIntersection`, `r.scrollIntoView()` and a clipboard
read. `useWindowEvent`, `useElementSize`, `useDocumentTitle` and the host wiring of the behavior services belong to
the behavior-options work and are not touched here.

## Decision

1. **A persisted state is a state cell with a key, not a new hook kind.** `const [v, setV] = useStorage("key", default)`
   is rewritten by the front end to the `useState` it stands for, and the literal key rides on the statement
   (`Statement::persist_key`) into the IR (`state[].persist = { key, format }`, additive: a state with no key writes
   the bytes it wrote before, so every golden is unchanged). Reads, writes, dirty bits, record-free equality gating and
   every handler form are therefore the ones `useState` already has.
2. **Two spellings, two formats.** `useStorage` keeps a `string` as is, which is what `localStorage.setItem` stored, so a
   port's data keeps working. `useStorageJson` keeps a `string`, `int`, `float` or `bool` as JSON text (`"quoted"`, `42`, `0.5`,
   `true`); the type is the written type argument or the default literal's. A value that does not parse keeps the default
   (the entry is not deleted), the tolerant rule of `persist_fields.hpp`. Records and lists are **not** persisted in V1
   (owner: a record needs a generated codec per type and a version rule, which is the next slice).
3. **The key is a literal** (1 to 96 printable characters), so the entry name is known at compile time and a dynamic key
   cannot create unbounded entries. A non-literal key is `TESSERA_REACT_HOOK_ARG`.
4. **The store is a service the component requires.** The lowering adds the implicit requirement `svc::state_storage`
   (`tessera::appfw::StateStorage`, registry id `tessera.state_storage`), exactly like `TimerHost`, so startup validation
   names a component whose composition root forgot it, `mount(context)` resolves it for every component including
   children, and nothing depends on the host-wiring gap of the environment hooks.
5. **Async and non-blocking by construction.** `StateStorage` is a cache over `Storage` (atomic replace, corruption
   fallback, I/O worker). The component starts at its default; the stored value arrives as a completion on the UI thread
   (mark the cell, schedule an update); a write updates the cache at once, tells the other components bound to the key
   (the `storage` event of a browser, minus the writer), and posts one save. Saves of a key are serialized and coalesced to
   the newest value. A write made before the load completed wins over the load.
6. **`r.scrollIntoView()`** is `ActionKind::ScrollIntoView` (additive, `target` a `ref::`, no value) generated as a call of
   `tessera::ui::scroll_into_view(*node)`, the scroll system's own function (no host wiring); a no-op while the ref is
   empty. `el.scrollIntoView()` on anything that is not a `useRef` stays `TESSERA_JSX_SUBSET_DOM`.
7. **`useIntersection(ref, { threshold })`** is the `intersection` behavior: `{ visible, ratio }` from the target's
   `world_bounds()` clipped by every scrolling ancestor's, re-read each frame. It needs no layout read model (the model only
   gates "not measured yet" when the host supplies one), so it works under the generated base today.
8. **`useClipboardRead({ active })`** is the `clipboard_read` behavior, the substitute of `navigator.clipboard.readText()`:
   one read of `hal::Clipboard` on the rising edge of `active`, outputs `text`, `read`, `failed`. A missing or unsupported
   seam is `failed`, never an empty paste. Copy stays `useClipboard({ text })`.
9. **Platforms.** The seam under `StateStorage` is `hal::FileSystem`: POSIX and Win32 implementations exist; the Wasm build
   backs it with the browser's persistent file system (owner: confirm the Wasm file system is mounted persistent in the
   web host, the one platform item this change cannot test). Tests use `FakeFileSystem` under `ManualIoExecutor`
   (`TestApp::files()`/`executor()`), so load and save are the production path with deterministic timing.

## Consequences

- A ported `localStorage` hook becomes one line, with typed scalars and no JSON glue, and the diagnostic for a browser
  global names `useStorage`/`useStorageJson`, `useIntersection` and `scrollIntoView` without "planned".
- `useStorage` is not usable inside a custom hook body whose call site the expansion pass renames, until the expansion
  carries `persist_key` (it does: `clone_statement` copies it); a custom hook declaring its own storage key works per call
  site.
- The preview evaluator ignores persistence: the cell behaves as plain state at design time.
  (`tessera_dev` differs: [`dev-tool.md`](../docs/guides/dev-tool.md#state).)

## Alternatives

- **A writable environment value (`useThemeState` style).** The native app does not call `attach_environment` for the
  generated base today, so it would not work outside the preview; rejected for the service route above.
- **A behavior with outputs.** A behavior cannot return a setter.
- **`useStorage<T>` with automatic JSON for every type.** Needs a generated codec and a version rule per record; deferred.

## Follow-up

Record and list values (a generated codec), a `StateStorage` quota diagnostic surfaced to the app, and wiring
`Services::clipboard`/`layout` from the host (the behavior-options work) so `useClipboardRead` can succeed under the
generated base.
