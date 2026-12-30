# DOM and browser API substitutes v1

Status: draft, normative once [ADR-110](../../decisions/ADR-110-dom-browser-api-substitutes.md) is accepted.
Issue #1527. Terms: a **browser global** is a name the browser provides (`document`, `window`,
`localStorage`, ...); a **substitute** is the typed hook or ref operation that replaces one; a **native
effect** is a `useEffect` whose body is developer C++ ([`jsx-subset-v1.md`](jsx-subset-v1.md) section 7).

## 1. Scope and state of the code

The subset has no DOM and no JS runtime ([ADR-024](../../decisions/ADR-024-native-first-boundaries.md)).
A port still writes browser calls inside effects, and this spec says what replaces each one.

| Part | State |
|---|---|
| `TESSERA_JSX_SUBSET_DOM` for browser globals and DOM members, with the substitute in the hint (section 4) | implemented, `src/compiler/analyzer/src/dom_substitutes.cpp` |
| `useShortcut(keys, handler)` (section 5) | implemented, a rewrite to `useHotkeys` |
| `useClipboard`, `useHotkeys`, `r.focus()`, `r.blur()`, `useMediaQuery`, `useBreakpoint`, refs | already exist; they are the substitutes of their DOM counterparts |
| `useElementSize(ref)`, `useDocumentTitle(title)` | implemented end to end (#1527): `element_size` and `document_title` behaviors, host wiring (section 9), test `testing_host_wiring`; the hints no longer say "planned" |
| `useWindowEvent(name, handler)` | implemented for `"resize"`, `"focus"`, `"blur"` (section 9); `"online"`/`"offline"` wait for a connectivity service |
| `useStorage`, `useStorageJson`, `useIntersection`, `r.scrollIntoView()`, `useClipboardRead` | implemented ([ADR-118](../../decisions/ADR-118-persisted-state-use-storage.md)), section 11; tests `dom_tsx_storage`, `dom_tsx_scroll`, `intersection`, `clipboard_read`, `rules_dom_substitutes` |

## 2. Rules

- **Component scope.** A listening substitute registers when the component mounts and the engine removes it when
  the component unmounts or its dependencies change. No handle is returned and none can leak.
- **No emulation.** A substitute exposes what the engine can serve (a size, a visibility flag, a stored value), not a
  browser object. There is no `Event`, `Element` or `Storage` value in the subset.
- **Same placement as other hooks.** Top level, unconditional, in order ([`jsx-subset-v1.md`](jsx-subset-v1.md)
  section 7); inside a custom hook they expand per call site ([`custom-hooks-v1.md`](custom-hooks-v1.md)).
- **No blocking.** Storage and clipboard are async services; a substitute never blocks the UI thread
  ([`platform-shell-v1.md`](platform-shell-v1.md) section 7).

## 3. Substitute table

| Browser form | Substitute | State |
|---|---|---|
| `window.addEventListener` for `resize`, `focus`, `blur` | `useWindowEvent(name, handler)` | implemented |
| `window.addEventListener("online")`, `("offline")` | `useWindowEvent(name, handler)` | planned (no connectivity source) |
| `document.addEventListener("keydown", fn)` for a chord | `useShortcut(keys, handler)` | implemented |
| `new ResizeObserver`, `el.getBoundingClientRect()`, `offsetWidth`/`clientWidth` | `useElementSize(ref)` | implemented |
| `new IntersectionObserver` | `useIntersection(ref, { threshold })` | implemented |
| `el.focus()`, `el.blur()` | `r.focus()`, `r.blur()` on a `useRef` | implemented |
| `el.scrollIntoView()` | `r.scrollIntoView()` | implemented |
| `document.querySelector`, `getElementById`, `closest` | a `useRef` attached with `ref={r}` | implemented |
| `localStorage`, `sessionStorage` | `useStorage(key, default)`, `useStorageJson(key, default)` | implemented |
| `el.scrollIntoView()` | `r.scrollIntoView()` | planned |
| `document.querySelector`, `getElementById`, `closest` | a `useRef` attached with `ref={r}`, or a **literal** selector the compiler resolves against the component (section 3.1) | implemented |
| `localStorage`, `sessionStorage` | `useStorage(key)` | planned |
| `document.title = t` | `useDocumentTitle(t)` | implemented |
| `navigator.clipboard.writeText` | `useClipboard({ text })` | implemented |
| `navigator.clipboard.readText` | `useClipboardRead({ active })` | implemented |
| `window.innerWidth`, `matchMedia` | `useBreakpoint()`, `useMediaQuery(query)` | implemented |
| `el.innerHTML`, `outerHTML`, `insertAdjacentHTML` | JSX children | n/a |
| `el.classList` | `className` bound to state | n/a |
| `dispatchEvent` | a callback prop | n/a |

The table in `dom_substitutes.cpp` mirrors this one; a row added to one is added to the other.

### 3.1 Literal queries are resolved at compile time

`document.querySelector("<selector>")`, `document.getElementById("<id>")` and `r.closest("<selector>")` (`r` a
`useRef` of the component) with a **string-literal** argument are resolved by the compiler against the JSX
the component writes ([ADR-120](../../decisions/ADR-120-build-time-names-and-style-tables.md) decision 5;
`src/compiler/analyzer/src/dom_queries.cpp`, `dom_queries_tests`). The statement becomes
`const x = useRef(null)` and the first matching element in document order gains `ref={x}`, so the result is
an ordinary ref and costs nothing at run time.

- **Scope is the component.** The query sees the elements this component's JSX writes, including elements it
  passes to another component as `{children}` (they belong to the component where the JSX is written, not to
  the callee). It does not see the inside of another component, and it does not see list-loop items (many
  nodes, no single ref); a conditional element is visible.
- **Forms.** Tags (case-insensitive), `#id`, `.class`, compounds of them, joined by a space or `>`. No
  attribute, pseudo-class, sibling or list forms.
- **Undecidable.** A class or id the author wrote as an expression, a selector that matches nothing, an
  element that already has a `ref`, or a form outside the list is `TESSERA_JSX_SUBSET_DOM` and the hint names
  the supported forms. A **dynamic** selector string stays rejected in production.
- **Planned** (ADR-120 slice 4b): a precompiled selector (symbols and specificity) that queries the component's
  subtree at run time and returns a bounded span with no allocation, `querySelectorAll`, and `matches`
  as a build-time boolean. The scene must record the component boundary (`component_lifecycle.hpp`,
  `node_parts.hpp`) first.

## 4. Diagnostic

`TESSERA_JSX_SUBSET_DOM` (registered, [`jsx-subset-v1-jsx.md`](jsx-subset-v1-jsx.md) section 12) is reported by
`reject_dom_access`, a pass of `expand_custom_hooks` that runs before the shim and custom-hook passes:

- A **browser global** read: `document`, `window`, `globalThis`, `self`, `localStorage`, `sessionStorage`,
  `navigator`, `IntersectionObserver`, `ResizeObserver`. `window.requestAnimationFrame` and the other timing
  names keep `TESSERA_REACT_TIMING_API` ([ADR-090](../../decisions/ADR-090-no-imperative-animation-apis.md)).
- A **DOM member** on any receiver: `querySelector`, `querySelectorAll`, `getElementById`,
  `getElementsByClassName`, `getElementsByTagName`, `closest`, `addEventListener`, `removeEventListener`,
  `dispatchEvent`, `innerHTML`, `outerHTML`, `insertAdjacentHTML`, `getBoundingClientRect`, `offsetWidth`,
  `offsetHeight`, `clientWidth`, `clientHeight`, `scrollIntoView`, `classList`.
- **`r.current` on a `useRef`** (issue #1527): a ref has no `.current` — the ref IS the node — so the
  member is rejected by name (`TESSERA_JSX_SUBSET_DOM`, with the ref ops `r.focus()` / `r.blur()` /
  `r.scrollIntoView()` / `r.scrollTo(x, y)` as the suggestion) in handlers, effect bodies and pure
  expressions alike; lowering repeats the rejection for a hand-built analysis. A shadowed local or
  parameter spelled `r` keeps its ordinary `.current`.
- It applies to every body: render, handlers and native effect bodies. One diagnostic per use, spanning the member
  expression; the item is marked invalid, so it produces no IR.
- **Shadowing.** A name the item or the module declares (prop, `const`, import, helper or hook parameter, arrow
  parameter, a handler-body `const`) is not the global. A prop named `document` is a prop.
- The message is "`<use>` is not available: Tessera has no DOM or browser globals (ADR-110)"; the suggestion is
  "use <substitute> (docs/specs/dom-substitutes-v1.md section 3)" and reads "(planned, ...)" for a substitute that
  has no lowering yet.

## 5. `useShortcut`

```tsx
useShortcut("ctrl+s", save);        // save: a declared handler or an inline arrow
```

Rewritten, before the rules, to `useHotkeys({ chords: "ctrl+s", onTrigger: save })`; the import of
`useShortcut` from `"tessera"` becomes the `useHotkeys` import (dropped when already imported). The chord grammar,
the focused-subtree scope, the IME rule and the callback payload are those of
[`behavior-hooks-v1.md`](behavior-hooks-v1.md) and [`input.md`](../design/input.md); the handler may declare the
`(chord, event)` parameters. Any argument count other than two is `TESSERA_REACT_HOOK_ARG`. The lowered IR is
identical to the `useHotkeys` spelling (test `rules_dom_substitutes`).

## 6. Substitute design

Each is one landing: manifest entry, lowering, runtime provider, codegen, test, and the `planned` flag cleared in
`dom_substitutes.cpp`. `useWindowEvent`, `useElementSize` and `useDocumentTitle` have landed (section 9.1).

- **`useWindowEvent(name, handler)`**, `name` one of `"resize" | "focus" | "blur" | "online" | "offline"`: a behavior
  over the app lifecycle events (`include/tessera/appfw/lifecycle.hpp`) and
  the window metrics; `resize` fires on a metrics change, not per pixel (coalesced at the frame).
- **`useElementSize(ref)`** returns `{ width, height }` and **`useIntersection(ref)`** returns
  `{ visible, ratio }`, both over layout observation ([ADR-041](../../decisions/ADR-041-layout-observation.md),
  [`size-change-events-v1.md`](size-change-events-v1.md)): state updated from the post-layout pass, so a read in
  the same frame is the previous frame's value and an observer never triggers a second layout.
- **`r.scrollIntoView()`**: one new IR action next to `focus`/`blur` (`ActionKind::ScrollIntoView`, no value), run
  by the scroll system; the existing harness `scroll_into_view` is the runtime half.
- **`useStorage(key, default)`** (landed, section 11): `[value, setValue]` over the `Storage` service, atomic save on
  the I/O worker. The initial value is the default until the async load completes; a save posts and never blocks.
- **`useDocumentTitle(title)`**: a behavior that calls `WindowHost::set_title` when the value changes and restores
  the previous title at unmount; a no-op, not an error, on a host with no title.

## 7. Verification

| Layer | What it proves | Where |
|---|---|---|
| Diagnostics | Each browser form of section 3 is rejected with its substitute; declared names are not globals; one report per use | `tests/unit/rules_dom_substitutes_tests.cpp` |
| `useShortcut` | Same IR as `useHotkeys`; wrong argument count | same file |
| Corpus | The browser-API fixtures are rejected | `tests/golden/corpus/react-front-end.txt` |

## 9. Slice 2 (#1527)

Landed: `behavior::WindowTitleSink` (the title seam, no window handle), `Services::window_title`,
`DocumentTitle` (sets on attach, writes only on change, restores the title it found at detach or
destruction, no-op without a sink) and `ElementSize` (border box of the target from the last layout pass,
re-read in `tick`, 0 x 0 while unmeasured). Both are registered in the behavior registry and declared in
`hooks-manifest.json`; `useDocumentTitle(title)` is rewritten to the options form `useDocumentTitle({ title })`
by `rewrite_shortcuts` (same IR, test `rules_dom_substitutes`).

## 9.1 Slice 3: host wiring and `useWindowEvent` (#1527)

**Services reach the generated base through the router.** `InputRouter::set_host_services(const
behavior::Services*)` holds what the host owns (layout read model, window title sink, clipboard); the
generated `attach_behaviors(router)` builds its `Services` with `behavior::make_services(router)`
(`behavior/host_services.hpp`), which copies the host's and sets `router`. The router is the one object a
window's whole component tree already shares, so nested components and per-item instances created later
see the same services with no signature change. A host that sets none leaves the fields null, which each
behavior treats as unavailable. `Services::layout` is a `const LayoutReadModel*`: a behavior only reads.

**Host side.**

- `AppHost::layout_read_model()` is the committed layout (published after each layout pass, before the
  settle loop), and `AppHost::set_post_layout_hook` runs once per frame that did style or layout work, after
  the layout and any overlay placement is final. A state change the hook causes lands in the next frame, never
  in a second layout of the same one.
- `hal::Window::set_title(std::string_view)` (default no-op; Win32 `SetWindowTextW`, X11 `XStoreName` plus
  `_NET_WM_NAME`, Wayland `xdg_toplevel_set_title`), `WindowHost::set_title`/`title`, and
  `WindowHost::layout_read_model`/`set_post_layout_hook`.
- `HostBehaviorBinding` detects each capability of its host (the Wasm `WebAppDriver` has none and still
  binds), builds the `Services`, installs them on the router before the attach, wraps the host title in a
  `WindowTitleSink`, and ticks the component's behaviors after layout. `TestApp` supplies the same services
  (a `FakeWindowTitle`, the host's read model, the same post-layout tick), so a test sees what a window would.
- `tick_behaviors` now compares the behaviors' outputs before and after, like `refresh_behaviors`, and
  re-renders when one moved: without it a size read after layout never reached the screen.

**`useWindowEvent(name, handler)`.** `name` is `"resize" | "focus" | "blur"`; the positional form is
rewritten to `useWindowEvent({ name, onEvent })` (same IR, test `rules_dom_substitutes`). The behavior registers
nothing: the host calls the component's `dispatch_behavior_accelerator` with a reserved binding id
(`window_event_binding(kind)`, base `0xFFFF0000`, a range the router never allocates), and the behavior answers
`handler_for_binding` for the one event it listens to, so the existing handler path needs no new generated
member. `WindowHost` posts a notice for a client-size or scale change (`apply_metrics`), `Focus` and `Blur`,
coalesces it to one per kind per driver iteration, and delivers it right after the queued input
(`set_window_notice_hook`, `app/window_notice.hpp`); a burst of resizes is one `resize`. `"online"` and
`"offline"` have no source until a connectivity service exists, so the manifest does not accept them yet.

Verification: `testing_host_wiring` (a generated component reads the real 120 x 40 border box, changes the
title once on a state change and restores it, and runs a `useWindowEvent` handler), `host_behavior_binding`,
`window_event`, `document_title`, `element_size`, `behavior_registry`, `hook_manifest`,
`rules_dom_substitutes`. Not covered by a unit test: the platform `set_title` implementations and the
`WindowHost` notice coalescing need a window backend.

## 9.2 What remains

1. `useIntersection(ref)`: needs the scroll viewport clip chain in the read model to compute `ratio`.
2. `useStorage(key)`: a `[value, setValue]` pair is a state hook, not a behavior; it needs the async `Storage`
   service (ADR-104 async effects) and a new lowering kind.
3. `r.scrollIntoView()`: `ActionKind::ScrollIntoView` through lowering, validation, codegen and the scroll system.
4. `useWindowEvent` `"online"`/`"offline"`: a connectivity service as the source.
5. `useWindowEvent` in the sample hosts that call `attach_behaviors_of` by hand (`samples/guibench`, `notes`):
   they supply no services; move them to `bind_behaviors` when they need a substitute.

## 8. Open items

- The key-chord spelling accepted by `useShortcut` follows `useHotkeys` (`"ctrl+s"`), not the W3C `KeyboardEvent.key`
  strings; whether a port-friendly alias (`"Control+S"`) is accepted is the owner's call.
- `useStorage` value type: decided, see section 10.
- The DOM member list is lexical and will miss an alias (`const q = document.querySelector` is caught at `document`,
  `const w = window` at `window`).

## 10. Decisions (#1527)

1. **`useStorage` is string-only; the typed form is `useStorageJson` (ADR-118, section 11).** `localStorage` is string-only, so a port behaves the same. A typed value
   needs a serialization format (JSON, per-type encoding, versioning), which is hard to reverse once apps persist
   data, so it gets its own ADR. Strings do not block it: a later `useStorage(key, codec)` form sits on top without
   breaking string callers. A typed value is the separate hook `useStorageJson`, so string callers never change. The read is synchronous from an in-memory cache (the default until the async load completes); the write posts
   to the I/O worker and never blocks.
2. **Host wiring lands before, and in the same change as, clearing the `planned` flags.** Until the host supplies the
   layout read model and a `WindowTitleSink`, `useElementSize` reads 0 x 0 and `useDocumentTitle` does nothing; the
   `planned` hint is the honest signal while that is true. The wiring (the `Services` fields, `WindowHost::set_title`,
   `tick` after layout) and the flag removal ship together with an end-to-end test of a generated app that changes
   the title and reads a size. Done in section 9.1 (`testing_host_wiring`).

## 11. Persisted state, intersection, scroll and clipboard read (ADR-118)

**`useStorage(key, default)` / `useStorageJson(key, default)`.** `const [v, setV] = useStorage("profile.name", "anon");` is a
state cell that persists. The key is a literal of 1 to 96 printable characters (else `TESSERA_REACT_HOOK_ARG`). The raw hook
stores the string as is (`localStorage` parity). The JSON hook stores JSON text; its type is the written type argument or the
default literal's (section 11.1). Everything else about the cell is `useState` (placement, setter forms, dirty bits).

| Moment | Behavior |
|---|---|
| mount | binds to `StateStorage`; a cached value is adopted at once, otherwise one async load per distinct key; the default shows until it arrives |
| load result | applied (cell marked, update scheduled) unless the component or another one already wrote the key; a missing entry is the first launch, a corrupt or unparsable one keeps the default and is counted |
| `setV(x)` | cell updated as for `useState`; the text is cached, the other components on the key are told, one atomic save is posted (serialized per key, coalesced to the newest value); an unchanged value does nothing |
| unmount | the subscription is released |

The component requires the implicit service `svc::state_storage` (`tessera::appfw::StateStorage`, registry id
`tessera.state_storage`, header `tessera/appfw/state_storage.hpp`), which the composition root provides over a `Storage`
(`TestApp`: `provide<StateStorage>(...)` over `files()` and `executor()`). Entry names are `state.<key with bytes outside
[A-Za-z0-9_-] as %XX>`. IR: `state[].persist = { "key", "format": "raw"|"json" }` ([`ir-v1.md`](ir-v1.md)); a design-time evaluator
ignores it, except [`tessera_dev --persist`](../guides/dev-tool.md#state), which keeps these entries in its own folder.

### 11.1 The stored JSON ([ADR-163](../../decisions/ADR-163-persisted-record-codec.md))

**Types.** `boolean`, `string`, every numeric type except `uint64_t` (the decoder reads signed 64 bit integers), records,
lists and `T | null`, nested up to 32 levels. A map, tuple, function or element type anywhere in the type is
`TESSERA_IR_MALFORMED`, and the message names the member.

**Text.** `string`, `int`, `float`, `double` and `bool` cells keep the form they had before records (`"quoted"`, `42`, `0.5`,
`true`). A record is an object with every member, in declaration order, `null` for an empty nullable or optional one; a list
is an array. Inside a record or list, a non-finite float is `null` and reads back as NaN, and an integral float keeps `.0`.
The codecs are generated per record (`tessera_state_encode`/`tessera_state_decode` in `<module>_types.hpp`) over
`tessera/appfw/state_record_codec.hpp`; no RTTI or reflection.

**Between app versions.** There is no version number: the shape of the type is the contract.

| Stored text against the type | Result | Backup | Counted |
|---|---|---|---|
| a member is missing (the app added a field) | it keeps the default's value; in a list element, the zero value | no | no |
| a member is unknown (the app removed or renamed a field, or was downgraded) | ignored; the next write drops it | yes | no |
| `null` where the type has none | that member keeps the default's value | yes | no |
| any other mismatch, bad JSON, over a limit | nothing is applied, the default stays, the entry is not touched until a write | yes | `rejected()`, `failures()` |

A rename is a removal plus an addition: the old value is only in the backup. The backup is the entry `bak.<escaped key>`,
one per key, holding the whole text as it was loaded; a later lossy or rejected load replaces it. It is written when the
value loads, so before any write can replace the original. The framework never reads it.

**Limits (the text is untrusted).** At most 4 MiB (`kStateJsonMaxBytes`, the default `StorageConfig::max_entry_bytes`), JSON
nesting 64, valid UTF-8, no duplicate keys. A value that could not be read back (over 4 MiB, or a string that is not UTF-8)
is not written: the stored value stays and `failures()` counts it.

**When it runs.** Decoding runs in the load completion and at mount, encoding in the `set` that changed the cell, both on the
UI thread and never on a frame. A `set` encodes the whole value, as `JSON.stringify` does.

**`useIntersection(ref, { threshold })`** returns `{ visible, ratio }`: the target's `world_bounds()` clipped by every scrolling
ancestor's, area over area, `visible` when the ratio is above zero and at least `threshold` (default 0). It reads committed
geometry each frame (like `useElementSize`, never a layout request) and needs no layout read model, so it works under the
generated base. A state-driven `threshold` is re-evaluated each flush (`update_behavior_options`, section 9.1).

**`r.scrollIntoView()`** (a handler or effect statement on a `useRef` name): `ActionKind::ScrollIntoView`, generated as
`tessera::ui::scroll_into_view(*node)`; a no-op while the ref is empty. On any other receiver `scrollIntoView` stays
`TESSERA_JSX_SUBSET_DOM`.

**`useClipboardRead({ active })`** returns `{ text, read, failed }`: one `hal::Clipboard::read_text` on the rising edge of `active`
(UTF-8, bounded, failures as values). With no seam or an unsupported backend `failed` is true and `text` is empty. Until the host
wiring of section 9 passes the clipboard in `Services`, the read reports `failed`. `TestApp` supplies a `MemoryClipboard` (`app.clipboard()`), and a host that exposes `clipboard()` is wired by `HostBehaviorBinding`, so a paste button (`active` from a state cell, re-evaluated each flush) works under TestApp; test `dom_tsx_scroll`.

**Platforms.** The seam under `StateStorage` is `hal::FileSystem` (POSIX, Win32; Wasm through the browser's persistent file
system), the clipboard seam is `hal::Clipboard`; both have in-memory fakes (`FakeFileSystem`, `MemoryClipboard`).
