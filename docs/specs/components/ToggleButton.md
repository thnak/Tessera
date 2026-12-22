# ToggleButton

The tier-3 pressed-state button of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is the Button look with a toggle contract:
a `button` that stays down when it is on — bold, mute, a layout mode.

```text
component: ToggleButton
family: Action
tier: 3
status: draft
implementation: complete (packages/tessera-ui/ToggleButton.tsx, button.css)
verified_by: [library_toggle_button]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `pressed`, `defaultPressed`, `controlled`, `onChange`, `variant`, `size`, `disabled` | section 3 |
| Behavior | A binary toggle that stays on; uncontrolled by default | FR1 to FR4 |
| Accessibility | Focusable `button` named by `label`, `aria-pressed` true/false | AR1 to AR3 |
| Theming | Shares Button's parts and adds the `tbtn-on` state | section 6 |
| Compatibility | The toggle is a `button`, never a `switch` or a checkbox | AV1 |

## 2. Intent and ownership

A ToggleButton is a mode control that shows its state on the button itself: bold/italic in an editor,
a grid/list view, a mute. It is not the Checkbox or Switch (a form value, not a mode) and not the
Button (an action that fires once). It shares Button's look so the two sit together.

- **Owns:** the pressed state (uncontrolled) or the rendering of the controlled one, and the
  `aria-pressed` report.
- **Does not own:** the mode the toggle switches (the caller's `bind::` state), the look of the
  variant (Button's), or the keyboard roving when it sits in a toolbar (that is the toolbar's).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The accessible name | Compile error when missing |
| `pressed` | boolean | false | The controlled state | n/a |
| `defaultPressed` | boolean | false | The uncontrolled seed | n/a |
| `controlled` | boolean | false | `pressed` wins over the seed | n/a |
| `onChange` | `(pressed: bool) => void` | none | Reports the next state once per toggle | n/a |
| `variant` | `primary`, `secondary`, `ghost`, `danger` | `secondary` | Button's variants | Falls back to secondary |
| `size` | `md`, `sm` | `md` | Button's sizes | Falls back to md |
| `disabled` | boolean | false | The toggle cannot change | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click, Space or Enter MUST toggle the state and report it once through `onChange`. | A toggle fires once per activation. |
| FR2 | Uncontrolled (the default), the toggle owns its state from `defaultPressed`; controlled, it renders `pressed` and only `onChange` moves it. | The same controlled/uncontrolled rule as Switch and Checkbox. |
| FR3 | The "on" look MUST be the persistent `tbtn-on` fill, distinct from the momentary `tbtn-pressed`. | A held-down look lasts; a press look does not. |
| FR4 | A disabled toggle MUST NOT change and MUST NOT call `onChange`; it keeps `aria-pressed` at its current value and reports `aria-disabled`. | A disabled control explains itself. |
| AV1 | A ToggleButton is always a `button` with `aria-pressed`; it is never a `switch` or a `checkbox`. | The role is the contract, not a theme choice. |
| PR1 | Toggling MUST repaint only the button, not its parent. | A toolbar of toggles must not relayout. |

| State | Carried by | Painted by |
|---|---|---|
| off | `tbtn-idle` | Button's base |
| on | `tbtn-on` | `tbtn-on` fill |
| press | `tbtn-pressed` (a key press) or `:active` | Button's pressed fill |
| focus-visible | `:focus-visible` | the shared focus ring |
| disabled | `tbtn-disabled`, `aria-disabled` | Button's base |

| Id | Rule |
|---|---|
| ORD1 | `disabled` beats `pressed`: a disabled toggle keeps its state but cannot change it. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The toggle is a focusable `button` named by `label`. | 4.1.2 |
| AR2 | It reports `aria-pressed="true"` or `"false"` (the WAI-ARIA toggle-button pattern), never "mixed". | 4.1.2 |
| AR3 | The target is at least 24 × 24 px and the focus ring is visible; both are Button's. | 2.5.8, 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `surface` | delegatesTo Button | The button box; Button's parts and rules apply. |

- **Attributes:** `aria-pressed`, `aria-disabled`.
- **Variables:** none of its own; Button's variables apply.
- **Theme keys:** Button's, plus `state:on` for the `tbtn-on` fill.
- **Tokens read:** Button's tokens, including `--accent-pressed` for the on fill.

## 7. Relationships

- **Composes:** the Button look (`button.css`), the caller's children.
- **Hooks:** none; the state is local `useState` or the caller's `bind::`.
- **Families:** Action. Sits in a toolbar beside Button and SegmentedControl.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | Evidence gap: no runtime toggle test | on, off | Does not toggle, or reports twice |
| FR3 | `library_toggle_button` (button.css carries `tbtn-on`) | on | No held-down look |
| FR4 | Evidence gap: no disabled test | disabled | Toggles while disabled |
| AV1 | Evidence gap: no accessibility snapshot | all | Wrong role |
| PR1 | Evidence gap: no repaint probe | on | Parent relayouts |
| ORD1 | Evidence gap: no precedence test | disabled+on | State changes |
| AR1 to AR3 | Evidence gap: no accessibility test | all | Wrong role, invisible focus |

## 9. Current state

`packages/tessera-ui/ToggleButton.tsx` implements the control and `button.css` gains the `tbtn-on`
fill. `library_toggle_button` lowers it as a project (it keeps `useState`, so the presentational
writer rejects it), assigns identity, validates, generates, and checks the sheet's on state.

Gaps: no runtime toggle test (the click/keyboard path is not exercised), no disabled or precedence
test, no accessibility snapshot. Shown on the gallery Fields page (goldens `fields_light` and `fields_dark`).

## 10. Decisions and open questions

- **DEC1:** It shares `button.css` rather than a separate sheet, so a ToggleButton and a Button in
  one toolbar cannot drift apart.
- **DEC2:** It is a `button` with `aria-pressed`, not a `switch`: a mode control, not a form value.
- **Open:** whether a toolbar needs roving focus across its toggles (a toolbar group), or each
  toggle stays an ordinary Tab stop; today each is its own Tab stop.
