# AlertDialog

A component spec in the [template](_template.md) format (ADR-064 item 4). An AlertDialog is a Dialog
that interrupts the page to report something and requires an explicit acknowledgement. It shares
[Dialog](Dialog.md)'s anatomy, layer, focus and lifecycle; this file states only the differences and
does not repeat the rules that are identical.

```text
component: AlertDialog
family: Overlay
tier: 6
status: current
implementation: complete, packages/tessera-ui/AlertDialog.tsx, alertdialog.css (variant icon not drawn, section 9)
verified_by: [gallery_wavec_runtime]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | Dialog's props, plus `acknowledgeLabel`; no `dismissOnOutside`/`dismissOnEscape` | section 3 |
| Behavior | Same open/close path as Dialog, but no dismissal without the acknowledge action | FR1 to FR3 |
| Acknowledgement focus | Initial focus lands on the acknowledge action, never on Cancel | AR4 |
| Accessibility | Role `alertdialog` (currently unmapped), mandatory name, described body | AR1 to AR4 |
| Theming | The same parts as Dialog, with a `variant` for intent | section 6 |
| Compatibility | A part name or a closed value is never removed in a minor release | AV1 |

## 2. Intent and ownership

An AlertDialog reports a consequential outcome or asks a destructive question ("Delete this
notebook?") and cannot be dismissed by accident. It is not a plain Dialog that happens to contain a
warning, nor a Banner (which does not interrupt), nor a Toast (which does not ask).

- **Owns:** the acknowledgement contract: exactly one required action that closes it, plus the
  Dialog regions it inherits.
- **Does not own:** the layer, scrim, trap, restore and lifecycle (inherited from Dialog and the
  modal layer of `OverlayHost`); the consequence of the action (the caller's handler).

## 3. Public concepts

The Dialog table applies unchanged except where listed here.

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `acknowledgeLabel` | text | required | The one action that closes the AlertDialog | Compile error when missing |
| `onAcknowledge` | `() => void` | required | Runs when the acknowledge action is pressed | Compile error |
| `cancelLabel` | text | none | An optional second action; empty hides it | n/a |
| `onCancel` | `() => void` | none | Runs when Cancel is pressed; it also closes | n/a |
| `variant` | `info`, `warning`, `danger` | `warning` | Intent, carried as a class suffix and an icon | Falls back to `warning` with a dev diagnostic |
| `dismissOnOutside` | — | forbidden | An AlertDialog never closes on an outside press | Compile error when written |
| `dismissOnEscape` | — | forbidden | Escape closes only if `cancelLabel` is set, and then counts as cancel | Compile error when written |

## 4. Behavior rules

Identical rules are not restated: Dialog's rules for the controlled `open` prop, initial focus, the
trap, focus restore, no callback after close, and frame-boundary opening and closing apply to
AlertDialog verbatim, and Dialog's precedence rules for nested modals and idempotent close apply
too. They are proven by the same host tests listed in Dialog section 8 and are not duplicated in
the table below. The differences:

| Id | Rule | Reason |
|---|---|---|
| FR1 | The acknowledge action MUST be present and MUST be the only way, besides Cancel, to close the AlertDialog. Escape and outside press MUST NOT close it unless Cancel exists. | An alert must be acknowledged, not dismissed by a stray gesture (overlays section 4: destructive confirmation is separate). |
| FR2 | Counted as one `onOpenChange(false)`: pressing the acknowledge action first calls `onAcknowledge` and then requests close; Cancel calls `onCancel` and then requests close. If `onAcknowledge` changes state that keeps `open` true the close is refused, as Dialog's controlled prop requires. | Keeps the controlled-prop contract and lets the caller veto a close mid-flight. |
| FR3 | Escape, when `cancelLabel` is set, MUST behave as Cancel (call `onCancel` then request close) and MUST be consumed; Back MUST do the same. When `cancelLabel` is empty, Escape and Back MUST be consumed and close nothing. | A keyboard user needs a way out, and Back must not fall through to the page. |
| ORD1 | When `onAcknowledge` and `onCancel` could both apply (a double press or a queued event), the first to reach the owner wins and the entry closes once; the second is ignored. | One close, one callback. |
| AV1 | A theme may colour `variant:info`, `variant:warning` and `variant:danger` and change the icon. It may not add, remove or reorder the regions or change the acknowledgement rule. | The contract is behaviour, not paint. |

## 5. Accessibility rules

Dialog's accessibility rules for role, mandatory name, initial focus, focus visibility, escape,
restore, target size and contrast apply, with the acknowledgement specifics below. Where an
AlertDialog's rule replaces a Dialog one it says so.

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The role MUST be `alertdialog`, not `dialog`, so a screen reader announces it as requiring attention. The component's inner box carries `role="alertdialog"` and the title as its name; the host's modal root keeps its own `dialog` role around it (`overlay_host.cpp`, `role_of`). | 4.1.2 |
| AR2 | The accessible name remains mandatory (`title`), as for Dialog AR2; an AlertDialog with no name is a compile error. | 4.1.2 |
| AR3 | On open the name and description SHOULD be announced together (an assertive or dialog-scoped announcement), not only focused. Until the host can scope an announcement to a layer this is an evidence gap. | 4.1.3 |
| AR4 | Initial focus MUST land on the acknowledge action; focus MUST NOT start on Cancel or on the box. | 2.4.3 |

## 6. Anatomy, parts and theming

The Dialog parts (`dialog`, `header`, `title`, `body`, `footer`, `close`) apply. A `close` control
MUST NOT be rendered: an AlertDialog has no X, only its named actions.

| Part | Mapping | Notes |
|---|---|---|
| `icon` | inherits | The variant glyph; `currentColor`, so it follows the variant's text colour. |
| `acknowledge` | delegatesTo Button | The required action; variant from `danger`/`primary` by intent. |
| `cancel` | delegatesTo Button | The optional second action, a ghost Button. |

- **Attributes:** `data-variant` is the ADR-064 item 5 spelling, but `data-*` is rejected by the JSX
  subset today, so the variant is a class suffix (`tald-danger`).
- **Variables:** the Dialog variables apply. Additional: `--alert-dialog-icon-size`.
- **Theme keys:** `base`, `variant:info`, `variant:warning`, `variant:danger`, and Dialog's size keys.
- **Tokens read:** Dialog's tokens plus `--color-status-info`, `--color-status-warning`,
  `--color-status-danger` and their `on-` forms.

The box is 40% of the window wide, at least 360px and at most 90% of the window.

## 7. Relationships

- **Composes:** Dialog (the anatomy and the modal layer), Heading, Text, Button, Icon.
- **Hooks:** none directly; the host owns the trap. `useAnnounce` may be used by the caller for the
  outcome, but the acknowledgement dialogue itself is announced by focus (AR1).
- **Families:** Overlay, tier 6 (ADR-064 item 3). Sibling of Dialog.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `gallery_wavec_runtime` (`wavec_alert_tests.cpp`): an outside press and Escape without a cancel action close nothing | open | Escape or a press closes it |
| FR2 | same: Delete runs `onAcknowledge` once and closes; Keep runs `onCancel` once and closes | acknowledge, cancel | Two closes or a missing callback |
| FR3 | same: Escape with a cancel action runs `onCancel` and closes; without one it closes nothing | open | Escape falls through |
| ORD1 | Evidence gap: no double-press test (a controlled `open` makes the second press target a closed entry) | closing | Second callback runs |
| AR1 | same: an `alertdialog` named by the title is found in the modal layer | open | Announced as generic |
| AR2 | `title` is a required prop of the component (lowering rejects a missing one); no separate test | open | Nameless alert |
| AR3 | Evidence gap: no layer-scoped announcement | open | Name and body not announced |
| AR4 | same: the acknowledge button holds focus on open, Tab stays inside | open | Focus starts on Cancel |
| AV1 | same: the variant class follows `danger`, the default `warning` and `info`; danger draws a destructive acknowledge button; no themed golden yet (evidence gap) | rest | Variant not themed |

## 9. Current state

Implemented (issue #1248): `packages/tessera-ui/AlertDialog.tsx` and `alertdialog.css` over the same declarative modal
`<Overlay>` as [Dialog](Dialog.md). Props: `open`, `title`, `description`, `variant` (`info`, `warning`, `danger`),
`acknowledgeLabel`, `onAcknowledge`, `cancelLabel`, `onCancel` and the body Children. Run headless over the gallery page
`wavec` (`gallery_wavec_runtime`, `wavec_alert_tests.cpp`): closed means no modal entry; open mounts an `alertdialog`
named by the title, described by the description, with the buttons Delete and Keep and no Close; the acknowledge action holds
initial focus and Tab stays inside; an outside press closes nothing; Escape counts as Cancel when there is one; an alert with
no Cancel ignores Escape and an outside press and closes only through its acknowledge action. The page also covers the default
`warning` variant (class, one acknowledge action) and the `info` variant (class, one OK action that closes).

Where the component differs from the draft above:

- **No `dismissOnOutside`/`dismissOnEscape` props.** They are not props at all (a caller cannot write them, so the "compile
  error when written" rule is met by the prop type); the component hands the host `dismissOnEscape={cancelLabel !== ""}` and
  `dismissOnOutside={false}`.
- **Initial focus by tree order.** The host focuses the first focusable node, so the footer lists the acknowledge action first
  and `tald-footer` is a `row-reverse`, which draws Cancel on the left. A screen reader therefore reads the acknowledge action
  before Cancel; `autoFocus` on a library `Button` would remove the trick (Button has no such prop yet).
- **No variant icon.** `variant` is a class suffix (`tald-danger`) that colours the border; `danger` also draws the
  acknowledge action in the danger look. The `icon` part and `--alert-dialog-icon-size` are not implemented.
- **The role gap of the draft is closed:** `a11y::Role::AlertDialog` and the `alertdialog` token exist.

Remaining Dialog gaps apply: the scrim is host-owned and not a part, `data-*` and `aria-modal` are not writable, and
`aria-describedby` is stored on the node but not resolved into the semantics tree.

## 10. Decisions and open questions

- **DEC1:** AlertDialog is a Dialog variant with a stricter contract, not a separate composite; the
  shared rules live in Dialog and are linked, so the two cannot drift.
- **DEC2:** Acknowledge is required and Cancel is optional. "Exactly one way out that is a named
  action" is what distinguishes an alert from a dialog.
- **DEC3:** Initial focus is the acknowledge action, not the safe Cancel: an alert is not a
  destructive-by-default dialog, and the caller chooses `danger` when it wants the caution.
- **DEC4:** Escape counts as Cancel when Cancel exists and as nothing otherwise; this keeps WCAG
  2.1.2 (no keyboard trap) without letting an alert be dismissed blindly.
- **DEC5:** The component uses the real `alertdialog` role; shipping `role="dialog"` under the AlertDialog name would hide
  the difference from every screen reader.
- **Open:** whether an AlertDialog may carry a third action; whether the `variant` and the icon are
  two props or one; whether the acknowledge action may be async/pending (a destructive action over the
  network), which would need the pending-state rule of ADR-064 item 9.
