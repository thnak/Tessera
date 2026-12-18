# TransferListSelector

```text
---
component: TransferListSelector
family: Form Controls
tier: 5
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/TransferListSelector.tsx, transferlistselector.css (body: transferlist.css)
verified_by: [library_form_selectors (lowering, validation, codegen, class coverage); gallery_wavec_runtime (headless runtime)]
---
```

A field whose value is picked in a [TransferList](TransferList.md) inside a popup
([form-controls](../../design/component-catalogue/form-controls.md)). The popup is the declarative
`<Overlay>` of [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `items`, `defaultValue`, `description`, `placeholder`, list and button labels, `disabled`, `sheet`, `onChange`, `onApply` | section 3 |
| Behavior | A trigger shows the applied count; its popup holds a TransferList with Apply and Cancel | FR1 to FR7 |
| Accessibility | `button` trigger with `aria-haspopup="dialog"`; the TransferList's roles inside | AR1, AR2 |

## 2. Intent and ownership

For choosing many of a list too long for a checkbox popup ([MultiSelector](MultiSelector.md)).

- **Owns:** the open state, the applied count and the field label and description.
- **Does not own:** the lists and the draft ([TransferList](TransferList.md)), placement and dismissal (the host).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Field label, trigger name and TransferList name | n/a |
| `items` | `string[]` | `[]` | The closed list; texts unique | see TransferList |
| `defaultValue` | `string[]` | `[]` | Item texts applied initially, in order; forwarded to TransferList and counted once at build | see TransferList |
| `description` | string | `""` | Help text under the label; empty draws nothing | n/a |
| `placeholder` | string | `"Select"` | Shown while nothing is applied | n/a |
| `availableLabel`, `selectedLabel`, `applyLabel`, `cancelLabel` | string | as TransferList | Forwarded | n/a |
| `disabled` | bool | false | The trigger does not open | n/a |
| `sheet` | bool | false | Touch layout: mount the TransferList in a modal bottom sheet under a heading instead of the anchored popup; chosen by the caller | n/a |
| `onChange` | `(position: int) => void` | none | A row moved (0 for bulk) | n/a |
| `onApply` | `(count: int) => void` | none | The applied count | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The trigger MUST show `placeholder` while the applied count is 0 and "<n> selected" otherwise; `defaultValue` seeds the initial applied count and rows. | The applied set is the visible state. |
| FR2 | A click, ArrowDown or ArrowUp on the trigger MUST open the popup; a click while open MUST close it. | Disclosure pattern. |
| FR3 | Apply MUST update the count, report it and close; Cancel MUST restore the applied set and close. | Commit or discard. |
| FR4 | Escape, an outside press and a blur MUST close the popup; the draft MUST be kept for the next open. | Dismissal is not a decision. |
| FR5 | A disabled field MUST NOT open and MUST report `aria-disabled`. | Disabled contract. |
| FR6 | The TransferList MUST keep its state across closes. | Its subtree is the author's (ADR-081 item 1). |
| PR1 | A closed field MUST own no popup node. | The host creates a layer on first use. |
| FR7 | With `sheet`, opening MUST mount the TransferList in a modal bottom sheet (`<Overlay layer="modal" side="bottom" align="center" focus="content">`) under a heading in a `region`; the anchored popup MUST NOT open; Apply, Cancel, outside dismissal and kept draft work as in FR3, FR4 and FR6. | Touch access to the same picker. |

States: open `ttls-open`, disabled `ttls-disabled`. ORD1: `disabled` beats open.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger is a `button` named by `label` with `aria-expanded` and `aria-haspopup="dialog"`; the summary is a polite live region. | 4.1.2, 4.1.3 |
| AR2 | Inside the popup the TransferList's roles, names and keyboard apply; focus moves in on open and returns to the trigger on close. | 2.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttls-label`, `ttls-desc` | inherits | Field label (also the shared `field-label` part) and description. |
| `ttls-trigger`, `ttls-chevron` | target | Trigger box and indicator. |
| `ttls-popup` | none (reason: reachability-gap) | Mounted in the overlay layer. |
| `ttls-sheet`, `ttls-sheet-heading`, `ttls-sheet-body` | reachable | Modal bottom sheet, heading and body (mounted in the modal layer). |
| Transfer list | delegatesTo TransferList | Body, footer, reorder controls and rows. |

## 7. Relationships

Composes `TransferList`, `Overlay`; hooks `useState`, `useRef`; needs the built-in `OverlayService`.

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| FR1, FR2, AR1 | `library_form_selectors` (Overlay, anchor, dismissal binding) and `gallery_wavec_runtime` (`test_transferlist_selector_default`: seed count, popup order, Apply) | wrong IR or count |
| FR7 | `library_form_selectors` (modal-layer Overlay, bottom side, no anchor, region child, `sheet` bool prop) and `gallery_wavec_runtime` (sheet opens the TransferList, Apply closes and reports) | sheet does not open |
| Section 6 | `library_form_selectors` class coverage of `transferlistselector.css` | unstyled class |
| FR3 to FR6, AR2 | `gallery_wavec_runtime` (`test_transferlist_selector_default` and `test_transferlistselector_sheet`) | wrong commit or close |

## 9. Current state

Implemented, and the popup and `sheet` variants are covered headless through the gallery
(`test_transferlist_selector_default`, `test_transferlistselector_sheet`). Gaps: the applied list is
not readable by the caller (only its count, #1091); the pointer popup is non-modal, so a dialog-style
focus trap is not applied there (the host's Escape and outside dismissal are; the `sheet` variant is
modal); FR6 relies on a component inside an `<Overlay>` keeping its state, which the headless reopen
check covers for the sheet.

## 10. Decisions and open questions

- DEC1: Apply and Cancel live in the TransferList (`footer`) so the draft and the applied set stay in one component.
- DEC2: `defaultValue` is forwarded unchanged to both TransferList instances and counted at build;
  the caller picks `sheet`; automatic sheet selection is not built because the host does not yet
  push `useMediaQuery` media contexts to generated components.
