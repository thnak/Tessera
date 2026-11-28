# Overlay lowering: how TSX opens an overlay and names its anchor

Status: design note for issues #1048 and #1059, decision recorded as
[ADR-081](../../decisions/ADR-081-declarative-overlay-element.md) (Proposed, owner-gated). Terms: an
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
| `side`, `align`, `gap` | closed tokens and a number | `OverlayPlacement` |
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
(`update(open)`, `set_content`, `set_anchor`, `set_on_dismiss`; the destructor closes the entry). Its
callbacks share state with the entry, so a dismissal after the owner is gone cannot dangle. Test:
ctest `overlay_binding`.

### Compiler side (not built, owner-gated)

- IR: node kind `Overlay` with the props above and its children as a slot-like subtree
  ([`ir-v1.md`](../specs/ir-v1.md) additive change, IR stays v1).
- Analyzer: `Overlay` allowed once per component occurrence, not inside a list template (the host owns
  one content root per entry); `anchor` must be a `useRef` name whose element is attached in the same
  component; closed tokens checked like other intrinsics.
- Codegen: a private `OverlayBinding overlay_N_` per element, constructed in `mount` from the window's
  `OverlayHost` (a built-in service, as `RouterService` is), content built by the slot builder, the
  update pass calls `update(open)`. The children's reactive updates run only while the entry is open.
- Preview: `scene_build.cpp` mounts the content inline under a placeholder layer node, so Studio shows
  the open state; real placement is a device concern.

## (2) Naming the anchor: a `ref`

| Form | Verdict |
|---|---|
| **`ref`** (`useRef<View>(null)`, `anchor={triggerRef}`) | Chosen. The same type behavior hooks take as targets ([`behavior-hooks.md`](behavior-hooks.md) section 2); the compiler already checks that a ref is attached; the binding resolves it to a `NodeId` at open, and `OverlayHost` already tracks a node anchor through layout, scroll and resize and closes when the node is removed. |
| A node id string | Rejected: generated ids are not an authoring surface and are unstable across edits. `automation-id` is for tests ([`automation-ids-v1.md`](../specs/automation-ids-v1.md)), not for layout. |
| A rect | Kept as a later prop (`anchorPoint`, for a context menu at the pointer), not the general form: a rect cannot follow layout or scroll. |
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

## Why this is not done in this landing

It adds an IR node and a primitive element, which ADR-036 reserves to the owner, and it is the first
construct whose children are built into a node outside their lexical parent (the preview and the
generated base must agree on it). The engine piece is built and tested so the compiler slice starts from
a settled contract.
