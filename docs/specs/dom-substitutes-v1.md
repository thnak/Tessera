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
| `useIntersection`, `useStorage`, `r.scrollIntoView()` | planned, design in section 6; the hint says "planned" |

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
| `new IntersectionObserver` | `useIntersection(ref)` | planned |
| `el.focus()`, `el.blur()` | `r.focus()`, `r.blur()` on a `useRef` | implemented |
| `el.scrollIntoView()` | `r.scrollIntoView()` | planned |
| `document.querySelector`, `getElementById`, `closest` | a `useRef` attached with `ref={r}` | implemented |
| `localStorage`, `sessionStorage` | `useStorage(key)` | planned |
| `document.title = t` | `useDocumentTitle(t)` | implemented |
| `navigator.clipboard.writeText` | `useClipboard({ text })` | implemented |
| `window.innerWidth`, `matchMedia` | `useBreakpoint()`, `useMediaQuery(query)` | implemented |
| `el.innerHTML`, `outerHTML`, `insertAdjacentHTML` | JSX children | n/a |
| `el.classList` | `className` bound to state | n/a |
| `dispatchEvent` | a callback prop | n/a |

The table in `dom_substitutes.cpp` mirrors this one; a row added to one is added to the other.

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
- **`useStorage(key)`**: `[value, setValue]` of a string over the `Storage` service
  ([`persist.hpp`](../../include/tessera/appfw/persist.hpp) envelope, atomic save on the I/O worker). The initial value
  is the default until the async load completes; a save posts and never blocks.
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

1. **`useStorage` is string-only in V1.** `localStorage` is string-only, so a port behaves the same. A typed value
   needs a serialization format (JSON, per-type encoding, versioning), which is hard to reverse once apps persist
   data, so it gets its own ADR. Strings do not block it: a later `useStorage(key, codec)` form sits on top without
   breaking string callers. A non-string type argument is rejected with a diagnostic that names the planned codec
   form. The read is synchronous from an in-memory cache (the default until the async load completes); the write posts
   to the I/O worker and never blocks.
2. **Host wiring lands before, and in the same change as, clearing the `planned` flags.** Until the host supplies the
   layout read model and a `WindowTitleSink`, `useElementSize` reads 0 x 0 and `useDocumentTitle` does nothing; the
   `planned` hint is the honest signal while that is true. The wiring (the `Services` fields, `WindowHost::set_title`,
   `tick` after layout) and the flag removal ship together with an end-to-end test of a generated app that changes
   the title and reads a size. Done in section 9.1 (`testing_host_wiring`).
