# DatePicker

A component spec in the [template](_template.md) format (ADR-064 item 4). A field that shows a date,
optionally takes it typed, clears it, offers presets, and opens a [Calendar](Calendar.md) in a popup
anchored under it.

```text
component: DatePicker
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/DatePicker.tsx, datepicker.css (uses Calendar and CalendarPresets)
verified_by: [library_date_core, library_calendar_toast, date_core_math (typed parse, presets), datepicker_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `placeholder`, `value`, `defaultValue`, `controlled`, `today`, `min`, `max`, `firstDay`, `months`, `showWeekNumbers`, `markedDays`, `disabledDays`, `weekdays`, `monthNames`, `typeable`, `clearable`, `clearLabel`, `openLabel`, `invalidMessage`, `rangeMessage`, `presetLabels`, `presetDays`, `presetsPlacement`, `presetsLabel`, `dayFirst`, `disabled`, `hideLabel`, `onChange` | section 3 |
| Behavior | Field opens a popup, a pick sets the date and closes it; typed text, Clear, presets | FR1 to FR10 |
| Overlay | `<Overlay layer="overlay" anchor={field}>` (ADR-081), focus into the popup | FR2, FR3 |
| Accessibility | Named button (or textbox and button) with `aria-expanded`, popup is a named `dialog`, errors are alerts | AR1 to AR5 |

## 2. Intent and ownership

- **Owns:** the field, the open state, the selection (uncontrolled), the typed draft and its validation,
  the preset placement and the popup chrome.
- **Does not own:** the grid (Calendar), the preset buttons (CalendarPresets), placement and dismissal
  (the overlay host), the clock (the app passes `today` and the preset keys).

## 3. Public concepts

Date props are Calendar's: the `yyyymmdd` int key, 0 for none, `today`, `min`, `max`, `firstDay`,
`months`, `showWeekNumbers`, `markedDays`, `disabledDays`, `weekdays`, `monthNames`, passed through.
Own props:

| Prop | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | required | Visible label above the field, and the field and dialog name |
| `hideLabel` | bool | false | Draws no visible label; `label` stays the accessible name |
| `placeholder` | string | "Select a date" | Shown when the value is 0 (the button text, or the input placeholder) |
| `value`, `defaultValue`, `controlled` | int, int, bool | 0, 0, false | As Rating |
| `typeable` | bool | false | A text input (`yyyymmdd`, eight digits) plus an open-calendar button, instead of one button |
| `dayFirst` | bool | false | The button form shows `dd/mm/yyyy` in place of `yyyy-mm-dd`; the typed input is not affected |
| `clearable` | bool | false | A Clear button while a date is set (or text is typed) |
| `clearLabel`, `openLabel` | string | "Clear date", "Open calendar" | Button names |
| `invalidMessage` | string | "Enter a date as yyyymmdd" | Alert for text that is not a date |
| `rangeMessage` | string | "That date is not available" | Alert for a date outside `min`/`max` or in `disabledDays` |
| `presetLabels`, `presetDays` | string list, int list | empty | Preset names and their keys (same positions) |
| `presetsPlacement` | string | "start" | `"start"` (a list at the inline-start side), `"bottom"` (a row under the calendar) or `"both"` |
| `presetsLabel` | string | "Presets" | Name of the preset group |
| `disabled` | bool | false | No opening, typing, or clearing |
| `onChange` | `(value: int) => void` | none | Only when the date changes (a pick, a commit of typed text, a clear) |

**Computing today-relative presets.** A component has no clock and no date arithmetic across months, so
the app computes the keys and passes them in (`presetDays` follows the app's `today`). In C++ with
`tessera::time` (proved by `date_core_math`):

```cpp
#include "tessera/time/date_only.hpp"

int key_of(const tessera::time::DateOnly& d) { return d.year() * 10000 + d.month() * 100 + d.day(); }

int plus_days_key(int today_key, int days) {
    const auto today = tessera::time::DateOnly::make(today_key / 10000, today_key / 100 % 100,
                                                     today_key % 100);
    const auto shifted =
        tessera::time::DateOnly::from_days_since_epoch(today->days_since_epoch() + days);
    return key_of(*shifted);
}
// presetDays = { today, plus_days_key(today, 1), plus_days_key(today, 7), plus_days_key(today, 30) }
```

In TSX the page component takes the keys as props (or a state seeded from the native side) and passes
`presetLabels={["Today", "Tomorrow", "In a week"]}` with `presetDays={[t0, t1, t7]}`; a pure-TSX
`+ n days` would repeat the month-length math of Calendar and is not offered.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The field MUST show `yyyy-mm-dd` of the date (`dd/mm/yyyy` with `dayFirst`, button form), or `placeholder` when 0. | Locale-neutral by default |
| FR2 | A click, Enter or Space on the button (the open button when `typeable`) MUST toggle the popup; disabled MUST NOT. ArrowDown in the field opens it. | Button contract |
| FR3 | The popup MUST be an overlay-layer entry under the field (side bottom, align start, gap 4) that takes focus on open; Escape or a press outside MUST close it and the host MUST return focus to the field. | Host dismiss rules |
| FR4 | Picking a day or a preset MUST set the date (uncontrolled), call `onChange` if it changed, and close the popup, also when the same day is picked. | `onPick` |
| FR5 | `min`/`max`/`disabledDays` MUST bound the Calendar and the presets (a preset out of range is disabled). | Range contract |
| FR6 | Typed text MUST be committed on Enter and on blur, and only when it is exactly the eight digits `yyyymmdd` of a real date (month 1 to 12, day within the month, leap years included, year 1000 or later) inside the bounds. Empty text clears the date. | Strict input |
| FR7 | Text that is not a date MUST keep the draft and, after Enter or blur, show `invalidMessage`; a real date outside the bounds MUST show `rangeMessage`; typing again MUST hide the message; no `onChange` fires for rejected text. | Error without data loss |
| FR8 | The field MUST show the committed date again once editing ends (a pick, a clear, or a commit). | One source of truth |
| FR9 | With `clearable`, the Clear button MUST appear while a date is set or text is typed, MUST set the date to 0 (calling `onChange(0)` when it was set) and MUST not appear when disabled. | Clear contract |
| FR10 | Presets MUST appear at the inline-start side for `"start"`, below the calendar for `"bottom"`, both for `"both"`, and not at all when `presetLabels` is empty. | Placement |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Without `typeable` the field MUST be a focusable `button` named `label` with `aria-expanded` "true" or "false", `aria-haspopup="dialog"` and `aria-disabled`. | 4.1.2 |
| AR2 | With `typeable` the input MUST be a `textbox` named `label` (with `aria-invalid` while an error shows) and the open button a `button` named `openLabel` with `aria-expanded`. | 4.1.2 |
| AR3 | The popup MUST be a `dialog` named `label` containing the Calendar (and the preset groups, named `presetsLabel`). | 4.1.2 |
| AR4 | Focus MUST move into the popup on open and return to the field on close (host). | 2.4.3 |
| AR5 | An error message MUST be a `role="alert"` text under the field and the field border MUST change (not color alone: the message is text). Clear is a `button` named `clearLabel`. | 3.3.1, 4.1.3 |

RTL: the field and popup are rows with inline margins and mirror (the preset list sits at the right in
RTL). No motion. Light, dark and density by tokens.

## 6. Anatomy, parts and theming

`tdp`, `tdp-label` (the visible label, also `::part(field-label)`), `tdp-row` (`-enabled`/`-disabled`, `-open`/`-closed`, `-filled`/`-empty`, `-invalid`/`-valid`),
`tdp-trigger` (also `tdp-field`, the button the runtime test finds), `tdp-input`, `tdp-value`, `tdp-glyph`, `tdp-clear`, `tdp-open-btn`, `tdp-error`, `tdp-pop`,
`tdp-body`, `tdp-main`; presets use `tcal-presets*` (calendar.css). Tokens: surface, surface-raised,
border, border-strong, accent, danger, radius-md/lg, control-height, control-padding-x,
shadow-floating-*, focus-ring(-width), opacity-disabled, on-surface(-muted), space-1.

## 7. Relationships

Composes `Calendar`, `CalendarPresets`, `<Overlay>`, `TextInput`, `View`, `Text`; hooks `useState`,
`useRef`. A range picker composes its own field around `Calendar` (see Calendar.md, Range contract).

## 8. Verification map

| Rule | Test |
|---|---|
| Lowering, validation, codegen | `library_date_core`, `library_calendar_toast` |
| FR6 (the typed parse arithmetic), presets recipe | `date_core_math` (a C++ mirror of the whole-string parse and the leap rule) |
| FR1-FR5, FR7-FR10, AR1-AR5 | Evidence gap: headless test pending registration (_registration/DateCore.txt) |

## 9. Current state and limits

Implemented, and run headless for the button field (runtime run below); typed input, Clear and presets are verified only at compile time and by the date_core_math arithmetic. Limits:

- **Typed input is the eight digits `yyyymmdd` only.** The code generator emits only the list form of `slice`
  (`string_slice` exists in `list_ops.hpp` but is not wired), so the dashed `yyyy-mm-dd` cannot be cut
  apart; the text is read whole with the strict `parseIntOr` and its length, month and day are checked.
  Other orders, separators or localized text are rejected, not guessed. Years before 1000 cannot be typed.
  Request to the compiler work: emit `string_slice` for a string receiver, then a dashed form is possible.
- **`typeable` is opt-in** (default false keeps the single button field). The text input keeps one event
  slot besides `onChange` (blur); Enter and ArrowDown are handled on the field row.
- **The typed draft commits on blur or Enter only**, not per keystroke, so `onChange` never sees a
  half-typed date.
- The popup's Calendar is built once, so a later open shows the month last visited rather than the
  selected month.
- Presets are keys supplied by the app (no clock in a component); they do not move with midnight unless
  the app updates the props.
- A field in the `typeable` mode has no calendar focus ring on the row itself (the input and each
  button show their own).

**Runtime run (`wavec_runtime_tests`).** Verified: the field button `aria-expanded` and the placeholder; open mounts a `dialog` named by the label holding the calendar with focus inside; a day before `min` is disabled and keeps the popup open; Escape closes without a change; picking from the keyboard reports `20261215`, closes, shows `2026-12-15` and returns focus to the field; an outside press closes. Component fixes: `onChange` was guarded by `k !== current` after `setOwn(k)` had already made them equal, so it never fired (the call now comes first), and the `▾` glyph is not in the gallery font (a tofu box), so the glyph is `v` like Select. The popup's Calendar still shows the month last visited, as noted above.

## 10. Decisions and open questions

- **DEC1:** A button-styled field by default and a text input by opt-in, so the common case keeps a
  single named button.
- **DEC2:** The picker owns its trigger (ADR-081 item 4), so no ref crosses a component boundary.
- **DEC3:** Presets are two parallel lists (the subset has scalar and same-type array props, no
  records); `CalendarPresetItem` pairs them by position.
- **Open:** a Popover component to share this overlay recipe; a native date parser callable from the
  expression subset (then a locale-aware typed format); a focus request into the popup's selected day.
