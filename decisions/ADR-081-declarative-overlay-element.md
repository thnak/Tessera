# ADR-081: Overlays open from TSX through a declarative `<Overlay>` element anchored by a `ref`

- Status: Implemented
- Date: 2026-11-28
- Area: compiler
- Issues: #305, #1035, #1048, #1059
- Evidence: [overlay.hpp](../include/tessera/ui/overlay/overlay.hpp), [codegen_overlay_emit.cpp](../tests/unit/codegen_overlay_emit.cpp) and the overlay lowering implement `<Overlay>`.
- Related: [overlay-lowering.md](../docs/design/overlay-lowering.md),
  [overlays-and-layers-v1](../docs/specs/overlays-and-layers-v1.md),
  [ADR-029](ADR-029-interaction-completeness.md), [ADR-036](ADR-036-own-jsx-frontend-and-react-like-model.md),
  [ADR-080](ADR-080-conditional-instance-keeps-state.md). Issues: #1048, #1059 (from #305, #1035).
- History: Accepted (owner, 2026-12-08). The compiler slice is implemented: IR node, analyzer rules, codegen over an ownership slot and the preview (see Follow-up). It added an IR node and a primitive element (touches ADR-036's closed IR and the "no portals" line of component-model-v1).

## Context

`OverlayHost` can open an overlay with a placement, focus policy and fallback, but TSX has no way to
call it. The open questions were (a) the compiler lowering of "an overlay open with a component as
mount" and (b) how a component names its anchor. Select, Dialog, Popover, Tooltip, Toast and Menu wait
on both.

## Decision

1. **Declarative, not imperative.** `<Overlay open={...} anchor={ref} layer side align gap focus
   onDismiss>children</Overlay>` is a framework primitive. Its children are the owning component's
   own subtree, built into the host's content root at mount. No component is passed as a value and
   no second instance exists (state and handlers stay the author's component's).
2. **Controlled.** `open` is the only input that opens or closes; a host dismissal calls `onDismiss`
   and the component sets its state. The engine object is `OverlayBinding` (built, tested).
3. **The anchor is a `ref`** (`useRef<View>`), resolved to a node id when the overlay opens. A rect
   is a later `anchorPoint` prop for context menus; a window anchor is the default when no ref is given.
   Node id strings are not an authoring surface. *Amended by #1616:* a node owned by another component
   is addressed by its stable element id (`<Overlay anchorId="...">`, the author-written `id` prop of
   that node), resolved each frame and optionally re-anchored when the target returns; a `ref` cannot
   cross a component boundary and a record-list step carries a string target.
4. **Library components own their trigger** (`<Popover trigger={...}>`) so no ref is passed as a prop.

## Consequences

- One additive IR node (`Overlay`) and an analyzer rule set; codegen reuses the branch-slot machinery
  of ADR-080 with the host content root as the attach point; the preview mounts the content inline.
- Dialog, Popover, Select and the other overlay components become ordinary TSX over one element.
- Children of an `<Overlay>` are not built under their lexical parent, so the node tree and the source
  tree differ for that element (documented; the a11y tree follows the scene, which is correct).

## Alternatives

- **Imperative `overlay.open({ mount: <C/> })` over a service**: needs a component as a value and a
  second instance with snapshot props. Rejected.
- **A `useOverlay` behavior hook**: same naming problem for the content. Rejected.
- **Node id or rect as the general anchor**: unstable or unable to follow layout. Rejected.

## Follow-up

Done: the compiler slice (IR node, analyzer, codegen, preview, `OverlayService`), see
[overlay-lowering.md](../docs/design/overlay-lowering.md). Next: `Popover`, `Dialog`, Select and
`Menu` in `packages/tessera-ui`. Tracked in the narrowed #1059.

## Implementation notes

- The element takes **one** child element (wrap siblings in a `View`), which keeps the content a single
  owned subtree the host can take and give back; this is the `ErrorBoundary`/`Suspense` rule.
- The host needed one additive hook, `OverlaySpec::unmount` (and `OverlayBinding::set_unmount`), run
  on every close path before the content root is destroyed, so the owner takes its subtree back.
