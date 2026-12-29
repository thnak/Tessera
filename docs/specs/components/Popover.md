# Popover

A component spec in the [template](_template.md) format, written against [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4 and built on the declarative overlay element of [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md) ([lowering note](../../design/overlay-lowering.md), host semantics in [overlays-and-layers-v1.md](../overlays-and-layers-v1.md)).

```text
component: Popover
family: Overlay
tier: 6
status: current
implementation: complete, packages/tessera-ui/Popover.tsx, popover.css
verified_by: [library_behaviour_heavy]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `triggerLabel`, `open`, `controlled`, `showArrow`, `side`, `align`, `gap`, `onToggle`, Children panel | section 3 |
| Behavior | Owns a trigger; opens an anchored panel in the overlay layer; host tracks the anchor | FR1 to FR5 |
| Dismissal | Escape and a press outside dismiss; a press on the trigger toggles | FR4 |
| Accessibility | Trigger button with `aria-expanded` and `aria-haspopup="dialog"`; panel is a `dialog` named by `label` | AR1 to AR3 |
| Theming | `popover.css`, theme tokens only | section 6 |
| Compatibility | Part and prop names are API | AV1 |

## 2. Intent and ownership

A small non-modal panel next to a control: filters, a share box, extra detail. It is not a Dialog (no
scrim, no trap) and not a menu (no roving selection).

- **Owns:** the trigger, the open state when uncontrolled, the panel box and the optional arrow.
- **Does not own:** placement beyond below-start (see section 9), the layer and focus handling (the host),
  the panel content (the caller's Children).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name of the panel | n/a |
| `triggerLabel` | string | required | Text and accessible name of the trigger | n/a |
| `open`, `controlled` | bool | false, false | Caller-owned state; `open` ignored unless `controlled` | n/a |
| `showArrow` | bool | false | Pointer on the panel edge facing the trigger | n/a |
| `side` | `top`, `bottom`, `start`, `end` | `bottom` | Which side of the trigger the panel opens on (an expression of `<Overlay>`, ADR-100); the host flips it when it does not fit | Unknown token keeps `bottom` |
| `align` | `start`, `center`, `end` | `start` | Alignment along the trigger's edge | Unknown token keeps `center` |
| `gap` | float | 6 | Logical pixels between trigger and panel; negative values clamp to 0 | n/a |
| `onToggle` | `() => void` | none | Request to flip; also on host dismissal | n/a |
| Children | the panel body | | Content | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Popover MUST be one `<Overlay layer="overlay" anchor={trigger} side="bottom" align="start" gap={6}>` over its own subtree. | ADR-081; the library owns the trigger (decision 4) |
| FR2 | Uncontrolled it MUST start closed, flip on trigger click, Enter and Space, and close on host dismissal. | Disclosure pattern |
| FR3 | Controlled it MUST show `open` and only call `onToggle`. | Caller owns state |
| FR4 | Escape and a press outside MUST dismiss and call `onToggle` once; a press on the trigger MUST NOT dismiss in the host (it toggles through the click). | Overlays spec, dismissal on anchor |
| FR5 | Focus MUST move into the panel on open and return to the trigger on close. | Host `focus="content"` |
| FR6 | A closed Popover MUST cost no layer node. | Detached owned subtree |

| State | Carried by | Painted by |
|---|---|---|
| open | `aria-expanded="true"`, `tpop-open` | accent trigger border |
| closed | `aria-expanded="false"`, `tpop-closed` | default border |
| focus-visible | engine | ring on trigger |

AV1: a theme may change colour, radius, padding, shadow and the arrow; not the layer or the dismissal defaults.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger MUST be a focusable `button` named `triggerLabel` with `aria-expanded`. | 4.1.2 |
| AR2 | The panel MUST be a `dialog` named by `label`. | 4.1.2 |
| AR3 | Focus MUST be visible on the trigger and inside the panel; Escape MUST leave. | 2.4.7, 2.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tpop`, `tpop-open`, `tpop-closed` | target | Root with the trigger |
| `tpop-trigger` | target | Button |
| `tpop-panel` | target | Panel box (positioned for the arrow) |
| `tpop-arrow` | target | Rotated square, top and left borders |

- **Tokens read:** surface, surface-raised, surface-hover, border, border-width, radius-md/lg, accent, on-surface,
  focus-ring, space-2..4, shadow-floating-*, control tokens, font tokens. The arrow offset is a literal geometry constant.

## 7. Relationships

Composes `View`, `Text`; hooks `useRef`, `useState`. Layer: overlay layer of `OverlayHost`. Sibling of [Dialog](Dialog.md).

## 8. Verification map

`library_behaviour_heavy` (`tests/unit/library_behaviour/heavy_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

| Rule | Test | Failure signal |
|---|---|---|
| Placement props (ADR-100) | `library_menu_select` (Popover `side`/`align`/`gap` are expressions, `popover.css` styles every arrow class), `overlay_binding` (side applies on reopen) | panel stuck below |

## 9. Current state and JSX-subset limits

Implemented, and run headless (see the runtime run at the end of this section).

- Placement is three props, not one `placement` token: `side`, `align` and `gap` are expressions on `<Overlay>`
  (ADR-100), read when the panel opens. The arrow follows the requested side (`tpop-arrow-<side>`), not a side the
  host flipped to, and stays a fixed offset from the start edge.
- The trigger is a string `triggerLabel`, not a slot or a ref prop (one Slot per component; ref as prop is
  unspecified). A custom trigger needs named slots or ref props.
- The trigger reports `aria-haspopup="dialog"` and `aria-expanded` (ADR-100 added `aria-haspopup`).
- `dismissOnEscape` and `dismissOnOutside` are expressible now but not Popover props: layer defaults apply.
- Issue #1890 scope: a Popover is click-owned and has no hover-leave dismissal, so no anchor-to-content grace region is needed; the menu-aim geometry and a future hover-owned variant are recorded in [`use-menu-aim-v1.md`](../use-menu-aim-v1.md) section 6.

- Sequential focus: the panel holds focus with `tabIndex={-1}`, and Tab from it starts again at the first control of the window, because the engine does not continue from a node outside the Tab order. The content is also last in Tab order (the overlay layer). Engine gap.

**Runtime run (`wavec_runtime_tests`).** Verified: trigger `aria-expanded` false to true, one overlay-layer entry holding a `dialog` named by the label with `tpop-arrow` first, a second trigger click closes, Escape and an outside press close, focus returns to a keyboard-focused trigger. Component fix: the panel is now `tabIndex={-1}`; a panel of plain text had nothing focusable, so the host took no focus in and had nothing to restore. Controlled mode is not on the gallery page and is not covered.

## 10. Decisions and open questions

- DEC1: `onToggle` (not `onOpenChange`) to match Accordion.
- DEC2 (issue #1890): no `useMenuAim` on Popover — content does not dismiss on pointer leave, so adding hover intent would not prevent any flicker and could delay clicks; a hover-opened popover variant would use the same hook.
- Open: custom trigger, an arrow that follows a flipped side.
