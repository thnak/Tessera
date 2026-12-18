# ADR-110: Typed substitutes for DOM and browser APIs

- Status: Implemented
- Date: 2026-12-08
- Area: compiler
- Issues: #1527
- Evidence: [window_event.cpp](../src/ui/behavior/window_event.cpp), [intersection.cpp](../src/ui/behavior/intersection.cpp) and the other behavior hooks implement the DOM substitutes (with [useStorage](ADR-118-persisted-state-use-storage.md)).
- Related: issue #1527, [ADR-041](ADR-041-layout-observation.md) (layout observation),
  [ADR-024](ADR-024-native-first-boundaries.md) (no JS runtime), [ADR-064](ADR-064-astryx-style-component-system.md) (behavior
  hooks), [ADR-065](ADR-065-custom-hooks-by-compile-time-inlining.md), [ADR-090](ADR-090-no-imperative-animation-apis.md)
  (the precedent: a rejected browser API names its replacement), [dom-substitutes-v1.md](../docs/specs/dom-substitutes-v1.md),
  [jsx-subset-v1-jsx.md](../docs/specs/jsx-subset-v1-jsx.md) section 12, [platform-shell-v1.md](../docs/specs/platform-shell-v1.md)
- History: **Proposed** (slice 1 implemented; the owner confirms the open points in the spec)

## Context

Ported React code reaches for the browser inside effects: `window.addEventListener`, `document.title`,
`localStorage`, `ResizeObserver`, `navigator.clipboard`, `el.scrollIntoView()`. The subset has no DOM and no
JS runtime (ADR-024), so none of it can run, and until now the front end did not say so: a native effect body
holding `window.addEventListener(...)` was accepted as a placeholder, `localStorage.getItem(...)` in a render
expression failed later with `TESSERA_IR_UNRESOLVED`, and the corpus fixture meant to be rejected
(`react/rejected/browser-api.tsx`) was reported as accepted by the parse. `jsx-subset-v1-jsx.md` already promised
`TESSERA_JSX_SUBSET_DOM` for "DOM/window/document access" and emitted it only for `dangerouslySetInnerHTML`.

## Decision

1. **No DOM, typed substitutes.** Every browser API a port needs has a named replacement over an engine service
   (table in the spec, section 3). A substitute is a hook or a ref operation with a typed signature; none
   emulates the browser object.
2. **A browser global is a compile error that names the replacement.** `TESSERA_JSX_SUBSET_DOM` is reported for a
   read of `document`, `window`/`globalThis`/`self`, `localStorage`, `sessionStorage`, `navigator`,
   `IntersectionObserver` and `ResizeObserver`, and for the DOM members `querySelector*`, `getElementById`,
   `addEventListener`, `innerHTML`, `getBoundingClientRect`, `classList` and the like on any receiver, in every
   body including a native effect body. The hint names the substitute and says "planned" while its lowering has not
   landed, so the hint never promises a hook the front end would then refuse. A name the component declares (a prop,
   a `const`, an arrow parameter) is not the global and is left alone.
3. **Listeners are scoped to the component.** A substitute that listens (`useWindowEvent`, `useShortcut`,
   `useIntersection`, `useElementSize`) registers when the component mounts and is removed by the engine when it
   unmounts or the dependency changes. There is no handle to leak and no `removeEventListener` to forget.
4. **`useShortcut(keys, handler)` is sugar for `useHotkeys`.** A front-end rewrite before the rules, so it adds no
   hook, behavior or IR kind; it lowers to the same IR as the `useHotkeys` call it stands for.
5. **Staged.** (Update, [ADR-118](ADR-118-persisted-state-use-storage.md): `useStorage`/`useStorageJson`,
   `useIntersection`, `r.scrollIntoView()` and `useClipboardRead` are implemented; `useWindowEvent`, `useElementSize` and
   `useDocumentTitle` follow the behavior-options work.) Slice 1 (this ADR's commit): the diagnostics and `useShortcut`. `useClipboard`, `useHotkeys` and the
   `focus()`/`blur()` ref operations already exist and are the substitutes for their DOM counterparts. The
   remainder (`useWindowEvent`, `useElementSize`, `useIntersection`, `useStorage`, `useDocumentTitle`,
   `scrollIntoView`) each needs a runtime provider and an IR/codegen path; the spec section 6 fixes the design of each
   so they can land one at a time without changing slice 1.

## Consequences

- A port gets one actionable diagnostic per browser use instead of a late IR error or silent acceptance.
- `react/rejected/browser-api.tsx` and the DOM-using `react-port` corpus fixtures now fail with
  `TESSERA_JSX_SUBSET_DOM`; their goldens change.
- The rejection is lexical: a browser global reached through an alias (`const w = window`) is rejected at the
  alias, and a global smuggled through a prop is out of the compiler's reach, which is the same limit as every other
  name-based rule.

## Alternatives

- **Emulate `document`/`window` objects**: needs a JS runtime or a large fake, and silently diverges from the
  browser. Rejected (ADR-024).
- **Leave the rejection to the generic `TESSERA_JSX_SUBSET_CALL`/`BIND_MISSING`**: the message does not say what to
  write instead, which is the whole point of the issue.
- **Name hooks in hints before they exist**: misleads; the hint says "planned" instead.

## Follow-up

The six planned substitutes, one commit each; the spec lists them in order with the seam each uses. Landed so
far: `useShortcut`, `useDocumentTitle`, `useElementSize` and `useWindowEvent` (spec sections 9 and 9.1: the host
services reach the generated base through the router, `tick_behaviors` re-renders on a moved output, and a
window notice reaches a component as a dispatch with a reserved binding id).
