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
| `useElementSize(ref)`, `useDocumentTitle(title)` | engine half landed (#1527): manifest entry, `element_size` and `document_title` behaviors, tests `element_size`, `document_title`, `hook_manifest`, `rules_dom_substitutes`. Not yet end-to-end: the generated base passes only the router in `Services`, so the layout read model and a `WindowTitleSink` are not wired from the host yet (section 9); the diagnostic hint still says "planned" until they are |
| `useWindowEvent`, `useIntersection`, `useStorage`, `r.scrollIntoView()` | planned, design in section 6; the hint says "planned" |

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
| `window.addEventListener` for `resize`, `focus`, `blur`, `online` | `useWindowEvent(name, handler)` | planned |
| `document.addEventListener("keydown", fn)` for a chord | `useShortcut(keys, handler)` | implemented |
| `new ResizeObserver`, `el.getBoundingClientRect()`, `offsetWidth`/`clientWidth` | `useElementSize(ref)` | planned |
| `new IntersectionObserver` | `useIntersection(ref)` | planned |
| `el.focus()`, `el.blur()` | `r.focus()`, `r.blur()` on a `useRef` | implemented |
| `el.scrollIntoView()` | `r.scrollIntoView()` | planned |
| `document.querySelector`, `getElementById`, `closest` | a `useRef` attached with `ref={r}` | implemented |
| `localStorage`, `sessionStorage` | `useStorage(key)` | planned |
| `document.title = t` | `useDocumentTitle(t)` | planned |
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

## 6. Planned substitutes: design

Each is one landing: manifest entry, lowering, runtime provider, codegen, test, and the `planned` flag cleared in
`dom_substitutes.cpp`.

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

## 9. Slice 2 (#1527) and what remains

Landed: `behavior::WindowTitleSink` (the title seam, no window handle), `Services::window_title`,
`DocumentTitle` (sets on attach, writes only on change, restores the title it found at detach or
destruction, no-op without a sink) and `ElementSize` (border box of the target from the last layout pass,
re-read in `tick`, 0 x 0 while unmeasured). Both are registered in the behavior registry and declared in
`hooks-manifest.json`; `useDocumentTitle(title)` is rewritten to the options form `useDocumentTitle({ title })`
by `rewrite_shortcuts` (same IR, test `rules_dom_substitutes`).

Remaining, in order (see section 10 for the two decisions that shape it):

1. Host wiring: `emit_behaviors.cpp` builds `Services{&router}` only. The host binding
   (`include/tessera/app/behavior_binding.hpp`) must supply `layout` (the `LayoutReadModel`) and a
   `WindowTitleSink` over `WindowHost` (no `set_title` exists on the HAL window yet), and call `tick` after
   layout. Then clear the `planned` flag of the `document.title` and size rows in `dom_substitutes.cpp`, in the
   same landing as the wiring (section 10, decision 2).
2. `useIntersection(ref)`: needs the scroll viewport clip chain in the read model to compute `ratio`.
3. `useWindowEvent(name, handler)`: a behavior over `appfw/lifecycle.hpp` events needs a handler-dispatch path
   that is not accelerator-keyed (`handler_for_binding` is).
4. `useStorage(key)`: a `[value, setValue]` pair is a state hook, not a behavior; it needs the async `Storage`
   service (ADR-104 async effects) and a new lowering kind. Its own slice, after wiring and `useWindowEvent`.
5. `r.scrollIntoView()`: `ActionKind::ScrollIntoView` through lowering, validation, codegen and the scroll system.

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
   the title and reads a size.
