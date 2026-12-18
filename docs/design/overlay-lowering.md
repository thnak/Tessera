# Overlay lowering: how TSX opens an overlay and names its anchor

Status: design note for issues #1048 and #1059, decision recorded as
[ADR-081](../../decisions/ADR-081-declarative-overlay-element.md) (Accepted; engine and compiler slices
built). Terms: an
**anchor** is what a placed overlay is positioned against; a **binding** is the engine object one
component owns for one overlay element.

## Problem

The host side is complete ([`overlays-and-layers-v1.md`](../specs/overlays-and-layers-v1.md) section
10): `OverlayHost::open(OverlaySpec)` takes a `mount` callback, a placement with a node, rect or window
anchor, a layer, focus and dismissal. TSX cannot reach it. Two questions block `Dialog`, `Popover`,
`Tooltip`, `Toast`, `Menu` and Select ([`v1-widget-set.md`](v1-widget-set.md) section 6):

1. what the compiler emits to open an overlay whose content is a component;
2. how a component says what it is anchored to.

## Options for (1)

| Option | What the compiler emits | Why not |
|---|---|---|
| A. Imperative: `overlay.open({ mount: <Panel/>, anchor })` from a handler, over a service as `useNavigate` is ([`router-shim.md`](router-shim.md)) | a service call carrying a component reference | A component is not a value (component-model-v1: no dynamic component types, no portals). The mounted component would be a second instance with its own state, so every prop is a snapshot and every callback crosses instances; Select would have to re-open the list to show a new selection. |
| B. **Declarative element**: `<Overlay open={open} anchor={ref} ...>children</Overlay>` | one IR node, one `OverlayBinding` member | Needs a new IR node (additive), so ADR-036's closed IR is touched. Chosen. |
| C. A manifest hook `useOverlay(...)` returning `open()`/`close()` | a behavior-kind hook | The content still has to be named; it degenerates into A. |

## Decision (B)

`Overlay` is a framework primitive, like `View`. It draws nothing where it is written. Its children are
**the owning component's own subtree**: codegen builds them with the same code that builds every other
child, but into the content root the host provides at mount, not under the element's parent. State,
handlers, refs and effects therefore belong to the component that wrote the `<Overlay>`; no second
instance exists, and an `onSelect` that calls `setValue` just works. This is the conditional-branch slot
machinery of [ADR-080](../../decisions/ADR-080-conditional-instance-keeps-state.md) with a different
attach point: the branch slot is attached to `OverlayHost` content, and its condition is the `open` prop.

| Prop | Kind | Maps to |
|---|---|---|
| `open` | reactive boolean | the edge input of `OverlayBinding::update` |
| `layer` | closed token: `overlay`, `modal`, `tooltip`, `toast` | `OverlaySpec::layer` |
| `anchor` | a `ref` (see below), absent for a window-anchored or unplaced overlay | `OverlayPlacement::anchor` |
| `anchorId` | string: the `id` element id of a node owned by another component (#1616); an expression retargets the live entry | `OverlaySpec::anchor_id`; `OverlayBinding::set_anchor_id` |
| `anchorFallback` | closed token: `close` (default) or `center` | `OverlaySpec::missing_anchor` |
| `anchorPoint` | `{ x, y }` in window logical px (#1327), lowered to the `anchorPointX`/`anchorPointY` expression props | `OverlayPlacement::anchor` as a rect point (`OverlayAnchor::at`); wins over `anchor` and `anchorId` |
| `side`, `align`, `gap` | closed tokens and a number | `OverlayPlacement` |
| `ring`, `cutout`, `spotlightPadding`, `ringWidth` | booleans and numbers (#1616) | `OverlaySpec::spotlight` (ring and modal scrim cutout) |
| `focus` | `content` or `none` | `OverlaySpec::focus` |
| `dismissOnEscape`, `dismissOnOutside`, `persistent` | booleans | the same-named spec fields |
| `onDismiss` | a handler form (setter call, `bind::`) | `OverlayBinding::set_on_dismiss` |
| `priority`, `id` | number, string | spec fields; `id` is also the `aria-label` |

**Controlled.** `open` is the only thing that opens or closes the entry, as `checked` is for `Switch`.
When the host dismisses (Escape, back, outside press, blur) the binding forgets the entry and calls
`onDismiss`, where the component writes `setOpen(false)`. `OverlayBinding` acts on edges of the prop,
so a component that ignores `onDismiss` stays closed until the prop goes false and true again, and a
prop that does not change opens nothing.

### Engine side (built, #1048/#1059)

`include/tessera/ui/overlay/overlay_binding.hpp`, `src/ui/scene/overlay_binding.cpp`: `OverlayBinding`
(`update(open)`, `set_content`, `set_anchor`, `set_anchor_id`, `set_on_dismiss`; the destructor closes
the entry). Its callbacks share state with the entry, so a dismissal after the owner is gone cannot
dangle. The stable-id anchor (`set_anchor_id`, #1616) is resolved by element id in
`OverlayHost::place`, retargeted live on update, and drives the host's ring and scrim cutout; see
[`overlays-and-layers-v1.md`](../specs/overlays-and-layers-v1.md) section 10.4. Tests: ctest
`overlay_binding`, `overlay_spotlight`.

### Compiler side (built)

- Schema and IR: `Overlay` is an intrinsic row ([`elements-other.md`](../specs/jsx-intrinsics-v1/elements-other.md)
  section 4.2) and an additive IR node kind ([`ir-v1.md`](../specs/ir-v1.md) section 3.7, IR stays v1).
  The props are literals plus the `open` expression, `anchor` is the `ref::` id as a literal string and
  `onDismiss` is an event. It takes exactly one child element (the `ErrorBoundary`/`Suspense` rule).
- Analyzer and lowering: `TESSERA_IR_UNSUPPORTED` for a closed token out of range, a second child, a
  conditional or loop child, an `Overlay` as the component root or inside a `.map` list template;
  `TESSERA_IR_UNRESOLVED` when `anchor` is not a `useRef` of the component or the ref is not attached to
  an element of it (checked after the whole tree is lowered, so the trigger may follow the overlay);
  `TESSERA_IR_UNKNOWN_PROP` for `className`, `style`, `ref` and any other event than `onDismiss`. The IR
  validator repeats the structural rules as `TESSERA_IR_OVERLAY`. Lowering adds the built-in
  `OverlayService` to the component's `services` (as the router shim adds `RouterService`).
- Codegen (`emit_overlay.cpp`): the child subtree is built once, in `build()`, into an ownership slot
  (`overlay_<n>_owned_`), so every binding in it keeps its node pointers whether or not the overlay is
  open (the branch-slot rule of ADR-080). `mount()` builds a private `OverlayBinding` over
  `OverlayService::host()`; its content callback moves the subtree into the host's content root, and its
  `unmount` callback takes it back before the host destroys that root, on every close path (the one
  host hook this slice added, `OverlaySpec::unmount`). `apply_state()` hands `open` and the anchor's node
  id to the binding, which acts on edges. The parent attaches nothing for the element and the child-set
  walk does not count it. `unmount()` takes the subtree back and closes the entry. A component with no
  `Overlay` generates not one byte of this.
- Preview: `scene_build_children.cpp` mounts the content inline under a placeholder node of element kind
  `Overlay`, always (Studio shows the open state); real placement is a device concern.
- Tests: `lowering_overlay` (acceptance, rejections, validator, golden IR), `codegen_overlay_golden` and
  `codegen_overlay_runtime` (the generated base over a real `OverlayHost`: open, dismiss through
  `onDismiss`, reopen with the state kept, unmount while open), `scene_overlay` (preview).

Known limits: each `<Overlay>` is its own binding (several per component are allowed). The children's
reactive updates run while the entry is closed too, against the detached subtree, which keeps the
code path the same as a detached conditional branch. A host that closes an entry by itself because the
anchor node left the tree does not call `onDismiss` (it is not a dismissal); the component's `open` stays
true until it changes, so the overlay does not reopen until the prop goes false and true again.

## (2) Naming the anchor: a `ref`

| Form | Verdict |
|---|---|
| **`ref`** (`useRef<View>(null)`, `anchor={triggerRef}`) | Chosen. The same type behavior hooks take as targets ([`behavior-hooks.md`](behavior-hooks.md) section 2); the compiler already checks that a ref is attached; the binding resolves it to a `NodeId` at open, and `OverlayHost` already tracks a node anchor through layout, scroll and resize and closes when the node is removed. |
| A node id string | Rejected: generated ids are not an authoring surface and are unstable across edits. `automation-id` is for tests ([`automation-ids-v1.md`](../specs/automation-ids-v1.md)), not for layout. |
| A rect | Kept as a later prop (`anchorPoint`, for a context menu at the pointer), not the general form: a rect cannot follow layout or scroll. Landed with #1327 as the point anchor over the `ref`: `anchorPoint={{ x, y }}` lowers to the two expression props `anchorPointX`/`anchorPointY`, and the binding places `OverlayAnchor::at(Rect{x, y, 0, 0})` in preference to the node anchor. |
| Window | The default when `side` is set and no `anchor` is given (a top-centre toast). |

Open point (c): a library component such as `Popover` or `Select` receives the trigger's ref as a prop,
or owns the trigger. Passing a `ref` as a prop is not specified today; the library avoids it by owning
the trigger: `<Popover trigger={...}>` renders the trigger in a `View` it holds a ref to and passes that
ref to its `<Overlay>`. That needs no new rule.

## What the library builds on it (after acceptance)

- `Popover`: `<Overlay layer="overlay" focus="content" anchor={own ref}>`.
- `Dialog`: `layer="modal"`; the host already traps focus and makes the base inert.
- `Select`: a trigger `button` with `aria-haspopup="listbox"` plus a `Popover` holding `option` nodes
  in a `focusGroup` (arrows rove, Escape dismisses, focus returns to the trigger, all host features).
  Selection sets the `aria-live` text the a11y builder now reads.
- `Tooltip`, `Toast`, `Menu`: the other layers; Toast queueing stays library policy.

## Why the node tree differs from the source tree

An `<Overlay>` is the first construct whose children are built into a node outside their lexical
parent. The generated base and the preview agree on it: the content is the owner's own subtree, mounted
in the host while open (generated) or inline under a placeholder (preview).
