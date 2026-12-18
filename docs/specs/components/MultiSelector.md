# MultiSelector (and MultiSelectorOption)

```text
---
component: MultiSelector (and MultiSelectorOption)
family: Form Controls
tier: 5
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/MultiSelector.tsx, MultiSelectorOption.tsx, multiselector.css
verified_by: [library_form_selectors (lowering, validation, codegen, class coverage); gallery_wavec_runtime (headless runtime)]
---
```

The multi-choice sibling of [Select](Select.md) and the tier-5 contract of
[ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md). Catalogue row:
[form-controls](../../design/component-catalogue/form-controls.md). The popup is the declarative
`<Overlay>` of [ADR-081](../../../decisions/ADR-081-declarative-overlay-element.md).

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options`, `defaultValue`, `value`, `controlled`, `disabledOptions`, `placeholder`, `clearable`, `disabled`, `sheet`, `search`, `onChange` | section 3 |
| Behavior | Trigger summarises the chosen set; an `aria-multiselectable` listbox on the overlay host toggles rows and stays open; an optional search row filters rows; `sheet` mounts the same listbox in a modal bottom sheet | FR1 to FR12 |
| Accessibility | `button` trigger, `multiselectable listbox` popup of `option`s, named search `textbox`, polite live summary | AR1 to AR5 |
| Theming | Parts `tms-*`; popup unreachable by `::part()` | section 6 |
| Compatibility | A closed prop value is never removed in a minor release | AV1 |

## 2. Intent and ownership

Picks any number of values from a closed list ("Tags", "Regions"). It is not the single-choice
dropdown ([Select](Select.md)), not a checkbox group in the page ([CheckboxList](CheckboxList.md)) and not
the dual list for long lists ([TransferListSelector](TransferListSelector.md)).

- **Owns:** the open state, the chosen set, the trigger summary, focus placement and the listbox's roving group.
- **Does not own:** the popup's placement, dismissal and focus restoration (the overlay host).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the trigger and the listbox | n/a |
| `options` | `string[]` | `[]` | The closed list; the value of a row is its 1-based position | n/a |
| `defaultValue` | `int[]` | `[]` | 1-based positions that start in the chosen set, seeded once at build | out of range ignored |
| `disabledOptions` | `int[]` | `[]` | 1-based positions that cannot be toggled | out of range ignored |
| `placeholder` | string | `"Select"` | Shown while the set is empty | n/a |
| `clearable` | bool | false | A trailing button empties the set | n/a |
| `disabled` | bool | false | The trigger does not open | n/a |
| `value` | `int[]` | `[]` | With `controlled`, the 1-based chosen positions in `options`; the caller owns the set and updates it from `onChange` | positions outside `options` match no row; the count is the list length |
| `controlled` | bool | false | Show `value` and do not mutate the component's own set; toggles and Clear still report | n/a |
| `sheet` | bool | false | Touch layout: open the listbox in a modal bottom sheet instead of the anchored popup; the caller chooses it (no automatic input-form detection) | n/a |
| `search` | bool | false | Show a search row above the listbox in the popup and sheet; rows not containing the query case-insensitively get `tms-opt-hidden` while their positions stay | n/a |
| `onChange` | `(position: int) => void` | none | The toggled 1-based position; 0 after Clear | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The trigger MUST show `placeholder` while the set is empty and "<n> selected" otherwise. | The set is the control's visible state. |
| FR2 | A click, ArrowDown or ArrowUp on the trigger MUST open the listbox; a click while open MUST close it. | Disclosure pattern. |
| FR3 | Opening MUST place one `<Overlay>` anchored to the trigger and move focus into the popup: the search `textbox` when `search` is shown, else the listbox (the first enabled option). | The popup is the window's. |
| FR4 | Activating an enabled row MUST toggle its membership in the set, report its position once, and MUST NOT close the popup. With `controlled`, the row reports but the displayed `value` changes only when the caller updates it. | Several rows are picked in one visit. |
| FR5 | A disabled row MUST NOT toggle or report and MUST be skipped by the arrows. | Disabled contract. |
| FR6 | Escape, an outside press and a blur MUST close the popup and return focus to the trigger. | Host contract. |
| FR7 | `clearable` MUST show the clear button only while the set is non-empty and enabled; it empties the set and reports 0. | Nothing to clear is not a control. |
| FR8 | With `sheet`, opening MUST mount the listbox in a modal bottom sheet (`<Overlay layer="modal" side="bottom" align="center" focus="content">`) with a heading under a `region`; the anchored overlay-layer popup MUST NOT open; an outside press and Escape dismiss it and the rows toggle as in FR4. | Touch access to the same choice. |
| FR9 | At build the uncontrolled chosen set MUST start with every position of `defaultValue` that lies in `options` (1-based); out-of-range positions MUST be ignored and the initial trigger summary MUST count them. | A seed starts an edit from a chosen set. |
| FR10 | With `search`, a row whose label does not contain the query case-insensitively MUST carry `tms-opt-hidden` (`display: none`) while its 1-based position stays the position reported by `onChange` and listed in `disabledOptions`; ArrowDown in the search moves focus into the listbox; closing clears the query. | Filtering must not shift positions. |
| FR11 | The popup and sheet listboxes MUST carry `aria-multiselectable="true"`. | Screen readers announce multi-choice. |
| FR12 | With `controlled` and `clearable`, Clear MUST call `onChange(0)` and MUST NOT mutate the caller's `value`; `value` controls both the summary and `aria-selected`. | The caller owns the value. |
| AV1 | A theme may restyle the trigger, the box and the popup; it may not change the listbox pattern or the 24 px minimum target. | Interaction is portable. |
| PR1 | A closed MultiSelector MUST own no popup node. | The host creates a layer on first use. |

| State | Carried by | Painted by |
|---|---|---|
| open | `aria-expanded="true"`, `tms-open` | accent border |
| chosen row | `aria-selected="true"`, `tms-opt-on`, `tms-box-on` | filled box and raised surface |
| disabled | `aria-disabled`, `tms-disabled` | dimmed |

ORD1: `disabled` beats open.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger is a `button` named by `label` with `aria-expanded` and `aria-haspopup="listbox"` ("dialog" with `sheet`). | 4.1.2 |
| AR2 | The popup is a `listbox` named by `label` with `aria-multiselectable="true"`; rows are `option`s with `aria-selected`. | 4.1.2 |
| AR5 | With `search`, the search input is a `textbox` named "<label> search" above the listbox (not inside it). | 4.1.2 |
| AR3 | The summary is a polite live region; the clear button is named "<label> clear". | 4.1.3 |
| AR4 | Focus ring on trigger, clear button and rows; targets at least 24 px; the chosen state is never colour alone. | 2.4.7, 2.5.8, 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tms-trigger` | target | The `button` box. |
| `tms-value` / `tms-placeholder` | inherits | Summary text. |
| `tms-chevron` | target | Trailing indicator. |
| `tms-clear` | target | Trigger clear button. |
| `tms-popup` | none (reason: reachability-gap) | Popup panel wrapper, mounted in the overlay layer, outside the subtree (component-parts-v1 section 2). |
| `tms-popup-list` | none (reason: reachability-gap) | The `listbox` inside the popup panel. |
| `tms-search`, `tms-search-input` | none (reason: reachability-gap) | The optional search row and its input, above the listbox. |
| `tms-opt`, `tms-box`, `tms-opt-hidden` | none (reason: reachability-gap) | Option row, checkbox indicator and hidden-row class, inside the popup. |
| `tms-sheet`, `tms-sheet-heading`, `tms-sheet-list` | reachable | Modal bottom sheet, its heading and listbox (mounted in the modal layer, so not `::part()`-reachable from the page). |

Tokens read: `--surface`, `--surface-raised`, `--on-surface`, `--on-surface-muted`, `--border-strong`, `--accent`, `--control-height`, `--radius-md`, `--space-*`, focus tokens.

## 7. Relationships

Composes `MultiSelectorOption`, `Overlay`; hooks `useState`, `useRef`; needs the built-in `OverlayService`. Sibling of [Select](Select.md), which shares the popup model.

## 8. Verification map

| Rule | Test | Failure signal |
|---|---|---|
| FR3, AR1, AR2 | `library_form_selectors` (Overlay, anchor, listbox and option roles) | wrong IR |
| FR8 | `library_form_selectors` (second modal-layer Overlay, bottom side, no anchor, region child) and `gallery_wavec_runtime` (sheet opens in the modal layer, toggles and dismisses) | sheet does not open |
| FR4 | `library_form_selectors` (the set is a `Set<int>` list state that lowers and generates) | state does not generate |
| FR9 | `library_form_selectors` (`defaultValue` lowers into the seeded set expression) and `gallery_wavec_runtime` (`test_multiselector_default`: one valid position seeded, 99 ignored, toggle adds up, Clear empties) | wrong seed |
| FR10, FR11, AR5 | `gallery_wavec_runtime` (`test_multiselector_search`: search row above the listbox, case-insensitive hiding, positions kept, ArrowDown moves focus, closing clears query, `aria-multiselectable="true"`) | wrong search or ARIA |
| FR4, FR12 | `gallery_wavec_runtime` (`test_multiselector_search`: controlled value shows selection, a toggle reports without mutating `value`, Clear reports 0 and keeps `value`) | controlled mutation |
| Section 6 | `library_form_selectors` class coverage of `multiselector.css` | unstyled class |
| FR1, FR2, FR5, FR6, FR7, AR3, AR4 | `gallery_wavec_runtime` (`test_multiselector`: summary text, toggle stays open, disabled row, clear, Escape/Enter focus return) | wrong state |

## 9. Current state

Implemented, and run headless (`gallery_wavec_runtime`, `test_multiselector` in
`samples/gallery/wavec_selector_tests.cpp`, `test_multiselector_default` and
`test_multiselector_search`, plus the sheet case): placeholder and "<n> selected" summary, toggle
on/off by pointer and keyboard with one `onChange` per toggle and the popup staying open,
`aria-selected` plus the filled box, a disabled row that never toggles and is skipped by the
arrows, Clear emptying the set and reporting 0, Escape/Enter focus return to the trigger, the
`defaultValue` seed (valid positions only), the optional in-popup search row (`search`), the
controlled `value`/`controlled` mode, `aria-multiselectable="true"` on both listboxes, and the
`sheet` modal bottom sheet (same listbox, heading, outside dismissal). A `Set` state can be built
at run time from a list (`new Set(list)`, spread, `filter` and the other list-valued initials,
jsx-subset-v1 section 8.3). Gaps:

- **No automatic sheet selection.** `sheet` is chosen by the caller; the variant does not probe the
  input form because the host does not yet push `useMediaQuery` media contexts to generated
  components (the hook itself has a codegen surface, not an app-host bridge).
- **Focus enters the first enabled option**, not a chosen one (Select, section 9).

## 10. Decisions and open questions

- DEC1: the popup stays open on a toggle; the single-choice close-on-choice rule is Select's.
- DEC2: the summary is a count, not a join of labels, because V1 has no string join over a list.
- DEC3: the search row lives in a `tms-popup` panel above the `listbox`, not inside it, so the
  listbox contains only `option`s; rows are hidden rather than removed so positions stay stable.
- DEC4: `controlled` uses the same `value` + `controlled` pattern as Select; the caller updates
  `value` from `onChange(position)` and the component never mutates its own state in that mode.
- Open: an overlay focus target that starts on the chosen row; automatic input-form detection.
