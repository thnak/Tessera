# Dialog

A component spec in the [template](_template.md) format, written against [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 4 and built on the declarative overlay element of [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md) ([lowering note](../../design/overlay-lowering.md), host semantics in [overlays-and-layers-v1.md](../overlays-and-layers-v1.md)).

```text
component: Dialog
family: Overlay
tier: 6
status: current
implementation: complete, packages/tessera-ui/Dialog.tsx, dialog.css, plus the `<dialog>` tag lowering
verified_by: [gallery_wavec_runtime, lowering_tag_controls, gallery_dialog_runtime, gallery_golden_dialog_light, gallery_golden_dialog_dark, gallery_golden_dialog_high_contrast, library_behaviour_heavy]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `title`, `description`, `size`, `flush`, `dismissOnEscape`, `dismissOnOutside`, `closeLabel`, `primaryLabel`, `secondaryLabel`, `onClose`, `onPrimary`, `onSecondary`, Children body | section 3 |
| Behavior | Controlled open in the modal layer; the host supplies scrim, inert base, focus trap and restore | FR1 to FR5 |
| Dismissal | Escape and Back close and an outside press does not, unless `dismissOnEscape`/`dismissOnOutside` say otherwise; explicit close and action buttons | FR4, FR5, ORD1 |
| Accessibility | Region named by `title`, heading, described by `description`, named close button | AR1 to AR5 |
| Theming | `dialog.css`, theme tokens only | section 6 |
| Compatibility | Part names and prop names are API; a size or part is never removed in a minor release | AV1 |

## 2. Intent and ownership

A Dialog interrupts the page for a decision or a short task and hands focus back when it closes. It is
not a mandatory acknowledgement (AlertDialog), an inline message (Banner) or a non-modal panel
([Popover](Popover.md)).

- **Owns:** the header (title and close), the description, the body slot, the action row and the size tier.
- **Does not own:** the open state (the caller), the layer, scrim, focus trap and restore (the window's
  `OverlayHost`), the meaning of the actions (the caller's callbacks), colour and shadow (the theme).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `open` | bool | required | The only input that opens or closes | n/a |
| `title` | string | required | Visible heading and accessible name | n/a |
| `description` | string | empty | Supporting text; empty draws nothing | n/a |
| `size` | `sm`, `md`, `lg` | `md` | Width tier (30%, 50%, 75% of the window) | Unknown class, no width |
| `flush` | bool | false | Body bleeds to the box edges (leading [DialogHeroHeader](DialogHeroHeader.md) band); header, description and footer keep their inset | n/a |
| `dismissOnEscape` | bool | true | Escape and Back dismiss the dialog (`onClose` runs). An alert dialog that only its buttons may close sets it false (ADR-100) | n/a |
| `dismissOnOutside` | bool | false | A press outside the box dismisses it; the modal layer's default is not to | n/a |
| `closeLabel` | string | `"Close"` | Name of the close button; empty hides it | n/a |
| `primaryLabel`, `secondaryLabel` | string | empty | Footer buttons (secondary first, primary last); both empty removes the footer | n/a |
| `onClose` | `() => void` | none | Escape, Back or the close button: the caller sets `open` false | n/a |
| `onPrimary`, `onSecondary` | `() => void` | none | Button callbacks | n/a |
| Children | the body | | Content between description and footer | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Dialog MUST be one `<Overlay layer="modal" side="center">` over its own subtree; the host adds the scrim, makes the base inert and traps focus. | Properties of the modal layer, not of a component |
| FR2 | `open` MUST be the only input that opens or closes; a host dismissal MUST only call `onClose`. | Controlled, ADR-081 decision 2 |
| FR3 | On open focus MUST move inside; on close it MUST return to the opener. | Host behavior, WCAG 2.4.3 |
| FR4 | Escape and Back MUST call `onClose`; a press outside MUST NOT. | Modal-layer defaults |
| FR5 | The close button and the footer buttons MUST call `onClose`, `onSecondary`, `onPrimary`; a missing callback is a no-op. | Caller owns meaning |
| FR6 | A closed Dialog MUST cost no layer node, no focus work and no layout (its subtree is owned detached). | ADR-081 codegen slot |

| State | Carried by | Painted by |
|---|---|---|
| closed | no host entry | nothing |
| open | entry in the modal layer | `tdlg`, `tdlg-<size>` |
| open, flushed | entry in the modal layer | `tdlg-flush` (body to the edges; header, description, footer re-inset) |
| focus-visible (close) | engine | focus ring on `tdlg-close` |

ORD1: a missing `onClose` leaves the host's dismissal as a no-op, so the Dialog stays closed in the host
until `open` goes false and true again (the binding rule of ADR-081). AV1: a theme may change colour, radius,
padding, shadow; it may not change the layer, the regions or their order.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The content is a `region` named by `title` inside the host's modal root; the title is a level-2 `heading`. | 4.1.2, 1.3.1 |
| AR2 | `aria-describedby` MUST name the description text node. | 1.3.1 |
| AR3 | The close control MUST be a focusable `button` named `closeLabel`, at least `--control-height-compact` square. | 2.5.8 |
| AR4 | Focus MUST stay inside while open and Escape MUST leave. | 2.1.2 |
| AR5 | Initial focus MUST land inside (the first focusable node, the close button when there is no other). | 2.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tdlg-root` | target | Placeholder where the element is written; draws nothing |
| `tdlg`, `tdlg-sm`, `tdlg-md`, `tdlg-lg` | target | The box |
| `tdlg-flush` | target | Box modifier: body bleeds; header, description and footer keep `--space-5` inset |
| `tdlg-header`, `tdlg-title`, `tdlg-close` | target | Header row |
| `tdlg-description`, `tdlg-body`, `tdlg-footer` | target | Regions |
| scrim | none (host) | Not a part |

- **Tokens read:** surface-raised, border, border-width, radius-xl/md, on-surface(-muted), surface-hover,
  focus-ring, space-1..5, shadow-floating-*, control-height-compact, font and line-height tokens.
- Widths are percentages because the theme defines no container-size tokens.

## 7. Relationships

Composes `View`, `Text`, [Button](Button.md); hooks `useId`. Layer: the modal layer of `OverlayHost`.

The lowercase `<dialog>` tag lowers onto this component (see section 9): `open` is its controlled
prop, `aria-label` becomes `title` (the accessible name and visible heading), `onClose` is the
Escape/Back/close callback, and the children are the body. A missing `aria-label` is
`TESSERA_IR_UNSUPPORTED`; a missing `open` lowers to `false` (closed).

## 8. Verification map

`library_behaviour_heavy` (`tests/unit/library_behaviour/heavy_tests.cpp`) drives the shipped TSX through the real input router: role, name, state, pointer, keyboard, focus order and disabled state.

| Rule | Test | Failure signal |
|---|---|---|
| Dismiss props (ADR-100) | `library_menu_select` (Dialog `dismissOnEscape`/`dismissOnOutside` are expressions on the modal Overlay), `lowering_overlay`, `overlay_binding`; `gallery_wavec_runtime` `test_dialog` (Escape disabled and outside press dismisses when set) | flags stay fixed |
| `flush`, `size`, empty `closeLabel`, footer-less form | `library_menu_select` (box carries the conditional flush class, flushed page lowers), `gallery_wavec_runtime` `test_dialog` (band flush with body at the content edge; header title inset 20px; `tdlg-sm`/`tdlg-md`/`tdlg-lg`; no buttons when both labels are empty) | bleed, inset or size class lost |
| FR1 to FR6, AR1 to AR5 | `gallery_wavec_runtime` `test_dialog` (closed has no entry; region named by title with `aria-describedby`, level 2 heading and Close/Cancel/Delete order; focus moves in, Tab and Shift+Tab stay inside; Escape closes through `onClose` once; outside press does not dismiss; Close/Cancel/Delete each run their callback once; keyboard opener gets focus back); host half in `overlay_host`, `overlay_dismiss`, `overlay_binding`, `codegen_overlay_runtime` | Base takes a hit, focus escapes, Escape ignored |
| `<dialog>` tag lowering (#1052) | `lowering_dialog_tag` (component, `open` expression/flag/absent, `aria-label` to `title`, `onClose` handler, rejected `onCancel`/`aria-labelledby`, unnamed and unimported diagnostics), `gallery_dialog_runtime` (`<dialog>` trigger opens the modal layer; focus trap, Escape/Back, outside press, focus restore through the real InputRouter), `gallery_golden_dialog_{light,dark,high_contrast}` (styled open dialog per theme on lavapipe) | Tag maps to a non-modal View, name lost, flags ignored |

## 9. Current state and JSX-subset limits

Implemented, and run headless (see the runtime run at the end of this section).

- `dismissOnEscape` and `dismissOnOutside` are props handed to `<Overlay>` as bool expressions (ADR-100), read
  when the dialog opens: a change while it is open applies on the next open. A non-dismissible dialog
  (AlertDialog) sets both false and offers its buttons. `persistent` is not a prop (a modal never closes on blur).
- The footer is two action props, not a slot. A `footer?: ReactNode` named slot is expressible since
  [ADR-131](../../../decisions/ADR-131-named-and-indexed-slots.md) but not offered yet. Extra actions go in the body.
- `<Overlay id>` is a literal, so the host's content root is labelled `dialog`, not by the title; the title
  names the inner region.
- No `aria-modal` prop on `View`; the host's modal root carries it.
- `flush` is a class on the box, not a layout mode: with it the body's left edge is the box's content edge (border inside), so a leading [DialogHeroHeader](DialogHeroHeader.md) band reaches the edges; header, description and footer regain `--space-5` inline padding. It composes with every `size` and never changes a padded dialog.

**`<dialog>` tag (#1052).** `samples/gallery/DialogPage.tsx` writes the HTML tag rather than the
component: `<dialog open={open} aria-label="Delete project?" onClose={...}>` lowers to the imported
library `Dialog` (the fixed rewrite table in `src/schema/src/library_lowering.cpp`). `gallery_dialog_runtime`
opens it through a View trigger with `role="button"` through the real `InputRouter`, and checks the
modal layer entry, the region named by the title, focus moving in and staying trapped across Tab and
Shift+Tab, Escape calling `onClose` once and closing it, an outside press not dismissing it, and focus
returning to the opener. The gallery captures the open state per theme as
`tests/golden/gallery/dialog_light.png`, `dialog_dark.png` and `dialog_high_contrast.png`
(lavapipe, `--page dialog --click dialog-open`). Modal sizing (fixed in the shared modal overlay and
the library `Dialog`; the tag lowering is unaffected): the centered overlay's content wrapper lays
out as a block instead of the old adapter's default flex row, so the dialog's auto height is measured
at its final width rather than stretched to a height resolved while that width was still indefinite
(which had let the second body child overlap the first paragraph). The size tiers are
`30vw`/`50vw`/`75vw` with `box-sizing: border-box`, so they resolve against the window layer as the
table below documents, not against the shrink-to-fit content box (an 800x640 host used to lay the
region out at about 193 px). The three goldens show the settled box.

**Runtime run (`samples/gallery/wavec_runtime_tests.cpp`, the page `wavec`).** Verified over a real `AppHost`, `OverlayHost` and `OverlayService`: closed means no modal entry; open mounts one entry whose region is named by the title with `aria-describedby`, a level 2 heading and the buttons Close, Cancel, Delete in that order; focus moves inside (the frame after the entry mounts, when the window loop's per-frame `sync_focus_trap` sees the trap); Tab and Shift+Tab stay inside; Escape reaches `onClose` and closes; a default press outside does not dismiss; Close, Cancel and Delete each close it and run their own callback once (the page logs which one ran). The page also exercises the size tiers (`tdlg-md` default, `tdlg-sm`, `tdlg-lg` with `flush`), an empty `closeLabel` with no action labels (no buttons, heading and Escape intact), and `dismissOnEscape={false}` with `dismissOnOutside={true}` (Escape does nothing, an outside press runs `onClose` once). Engine finding: a pointer press on a Button's label focuses nothing (the hit target is the non-focusable child `Text`, and the router clears focus instead of focusing the nearest focusable ancestor), so a mouse-opened Dialog has no opener to return focus to; opened from the keyboard, focus returns.

## 10. Decisions and open questions

- DEC1: `onClose` rather than `onOpenChange(bool)`: the only report is "closed".
- DEC2: the flags are props, so a caller can build a non-dismissible Dialog; [AlertDialog](AlertDialog.md) (issue #1248) is the dedicated acknowledgement component with the stricter contract (no close button, the acknowledge action holds focus).
- Open: named slots for the footer, and a width token set.
