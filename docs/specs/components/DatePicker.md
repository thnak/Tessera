# DatePicker

A component spec in the [template](_template.md) format (ADR-064 item 4). A field that shows a date and
opens a [Calendar](Calendar.md) in a popup anchored under it.

```text
component: DatePicker
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/DatePicker.tsx, datepicker.css
verified_by: [library_calendar_toast (pending registration), datepicker_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `placeholder`, `value`, `defaultValue`, `controlled`, `today`, `min`, `max`, `firstDay`, `weekdays`, `monthNames`, `disabled`, `onChange` | section 3 |
| Behavior | Field opens a popup, a pick sets the date and closes it | FR1 to FR5 |
| Overlay | `<Overlay layer="overlay" anchor={field}>` (ADR-081), focus into the popup | FR2, FR3 |
| Accessibility | Named button with `aria-expanded`, popup is a named `dialog` | AR1 to AR3 |

## 2. Intent and ownership

- **Owns:** the field, the open state, the selection (uncontrolled) and the popup chrome.
- **Does not own:** the grid (Calendar), placement and dismissal (the overlay host), typed input.

## 3. Public concepts

All date props are Calendar's: the `yyyymmdd` int key, 0 for none, `today`, `min`, `max`, `firstDay`,
`weekdays`, `monthNames`, passed through. Own props: `label` (field and dialog name), `placeholder`
(default "Select a date", shown when the value is 0), `value`/`defaultValue`/`controlled` (as Rating),
`disabled`, `onChange(value)` (only when the date changes).

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The field MUST show `yyyy-mm-dd` of the date, or `placeholder` when 0. | Locale-neutral text |
| FR2 | A click, Enter or Space on the field MUST toggle the popup; disabled MUST NOT. | Button contract |
| FR3 | The popup MUST be an overlay-layer entry under the field (side bottom, align start, gap 4) that takes focus on open; Escape or a press outside MUST close it and the host MUST return focus to the field. | Host dismiss rules |
| FR4 | Picking a day MUST set the date (uncontrolled), call `onChange` if it changed, and close the popup, also when the same day is picked. | `onPick` |
| FR5 | `min`/`max` MUST bound the Calendar. | Range contract |

Typed input is not offered: the subset cannot split a string, so `2026-12-08` cannot be parsed into
its parts. A compact digits field (`yyyymmdd` parsed with `parseIntOr`) is possible later.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The field MUST be a focusable `button` named `label` with `aria-expanded` "true" or "false" and `aria-disabled`. | 4.1.2 |
| AR2 | The popup MUST be a `dialog` named `label` containing the Calendar. | 4.1.2 |
| AR3 | Focus MUST move into the popup on open and return to the field on close (host). | 2.4.3 |

## 6. Anatomy, parts and theming

`tdp`, `tdp-field` (`-enabled`/`-disabled`, `-open`/`-closed`, `-filled`/`-empty`), `tdp-value`, `tdp-glyph`,
`tdp-pop`. Tokens: surface, surface-raised, border, border-strong, accent, radius-md/lg, control-height,
control-padding-x, shadow-floating-*, focus-ring(-width), opacity-disabled, on-surface(-muted).

## 7. Relationships

Composes `Calendar`, `<Overlay>`, `View`, `Text`; hooks `useState`, `useRef`.

## 8. Verification map

| Rule | Test |
|---|---|
| Lowering, validation, codegen | `library_calendar_toast` |
| FR1-FR5, AR1-AR3 | Evidence gap: headless test pending registration (_registration/Calendar.txt) |

## 9. Current state

Implemented, and run headless (see the runtime run at the end of this section). Gaps: the popup's Calendar is built once, so a later open shows the
month last visited rather than the selected month; no `aria-haspopup` prop exists; no typed input.

**Runtime run (`wavec_runtime_tests`).** Verified: the field button `aria-expanded` and the placeholder; open mounts a `dialog` named by the label holding the calendar with focus inside; a day before `min` is disabled and keeps the popup open; Escape closes without a change; picking from the keyboard reports `20261215`, closes, shows `2026-12-15` and returns focus to the field; an outside press closes. Component fixes: `onChange` was guarded by `k !== current` after `setOwn(k)` had already made them equal, so it never fired (the call now comes first), and the `▾` glyph is not in the gallery font (a tofu box), so the field draws `v` like Select. The popup's Calendar still shows the month last visited, as noted above.

## 10. Decisions and open questions

- **DEC1:** A button-styled field, not a `TextInput`, until a date can be parsed from text.
- **DEC2:** The picker owns its trigger (ADR-081 item 4), so no ref crosses a component boundary.
- **Open:** a Popover component to share this overlay recipe; typed input.
