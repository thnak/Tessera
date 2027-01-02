# Selector

One of the tier-5 collection specs written in the [template](_template.md) format against the target
contract of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) items 3 and 4.
It is the reusable half of `Select` and the single-choice dropdown: a trigger that shows the chosen
value, and a listbox of options. Section 9 records that the component does not exist and section 10
records the popup model that is still owner-gated.

```text
component: Selector
family: Form Controls
tier: 5
status: draft
implementation: partial, packages/tessera-ui/Selector.tsx, selector.css (composes Select; sized trigger)
verified_by: [library_form_selectors (lowering, validation, codegen, class coverage)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `options`, `value`, `defaultValue`, `onChange`, `placeholder`, `disabled`, `size` | section 3 |
| Behavior | Closed shows the chosen value; activation opens a listbox on the overlay host; choosing sets the value and closes | FR1 to FR8 |
| Accessibility | `button` trigger named by the label, `listbox` popup, roving options, clamped typeahead | AR1 to AR6 |
| Theming | Two targets (`trigger`, `indicator`); the option rows delegate to Item, and `popup` is a reachability gap | section 6 |
| Overlay | One non-modal entry on the overlay layer, anchored to the trigger, Escape and outside press dismiss | section 7 |
| Compatibility | The popup model is owner-gated; a closed prop value is never removed in a minor release | AV1, open question |

## 2. Intent and ownership

A Selector picks one value from a closed list and keeps the trigger's label showing it. It is the
shared half of `Select` (a form field) and of a single-choice dropdown, and it is not a free-text
combobox (ComboBox, out of v1 scope), not a menu of actions (DropdownMenu) and not the overlay host
that draws its popup.

- **Owns:** the open state (uncontrolled by default), the chosen value when uncontrolled, the trigger
  label, focus placement across open and close, and the listbox's roving group.
- **Does not own:** the option rows' look and activation (Item), the popup's placement, dismissal and
  focus restoration (the overlay host), the form's validation and error text (Field), or the list
  data's identity (the caller's `key`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Accessible name of the trigger and the listbox | Compile error when missing |
| `options` | `SelectorOption[]` (`{ key, label }`) | required | The closed list; `key` is a stable string | Compile error when a malformed entry |
| `value` | the selected `key` | none | Controlled value | A key not in `options` shows the placeholder and is a dev diagnostic |
| `defaultValue` | the initial `key` | none | Uncontrolled initial value | Ignored when `value` is set |
| `onChange` | `(key: string) => void` | required | Reports the new `key` once per choice | Compile error; a string payload needs #1091 (section 9) |
| `placeholder` | text | `"Select…"` | Shown while no value is chosen | n/a |
| `disabled` | boolean | false | The trigger does not open; the value is still shown | n/a |
| `hideLabel` | boolean | false | Draws no visible label (the implementation shows `label` above the trigger, as Select does) | n/a |
| `size` | `sm`, `md`, `lg` | `md` | Trigger height from the element-size tokens | Falls back to `md` with a dev diagnostic |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Closed, the trigger MUST show the label of the chosen `key`, or `placeholder` when none is chosen, and MUST expose it as its text content. | The chosen value is the control's visible state. |
| FR2 | A pointer click, Enter or Space on the trigger MUST open the listbox; activating it again while open MUST close it. | The trigger toggles, so the same control opens and closes. |
| FR3 | Opening MUST place one entry on the overlay layer anchored to the trigger, and MUST focus the chosen option, or the first option when none is chosen. | Focus starts where the user is, and the popup is the window's, not the component's. |
| FR4 | Exactly one option is selectable at a time; choosing an option MUST set the value (uncontrolled), report it once through `onChange`, and close. Choosing the chosen option MUST close and MUST NOT report. | A one-of-many control reports only a change. |
| FR5 | Escape, a press outside the popup or trigger, and a window blur MUST close the popup and return focus to the trigger. | The overlay host's dismissal contract (overlays-and-layers-v1 section 10.2). |
| FR6 | While open, the trigger MUST report `aria-expanded="true"` and the popup MUST be the element it controls. | A disclosure trigger announces its state. |
| FR7 | The options MUST be one roving group: one Tab stop, arrows move, Home/End jump, and a clamped typeahead jumps to the next label that starts with the typed prefix. | The WAI-ARIA listbox pattern; the engine already does the roving and the typeahead. |
| FR8 | While `disabled`, the trigger MUST NOT open and MUST report `aria-disabled`; it stays focusable. | A disabled control explains itself; a tooltip needs a focus target. |
| AV1 | A theme may restyle the trigger's surface and the popup's elevation; it may not change the listbox pattern, the one-tab-stop rule or the 24 px minimum target. | The interaction is portable; the look is not. |
| PR1 | A closed Selector MUST own no popup node; opening and closing MUST allocate no per-frame work. | An overlay host creates a layer on first use, so a form of selectors costs nothing until one opens. |

| State | Carried by | Painted by |
|---|---|---|
| closed, empty | `placeholder` text, no `aria-expanded` | `base` |
| closed, chosen | the chosen label, no `aria-expanded` | `base` |
| open | `aria-expanded="true"` | `state:open` |
| hover | `:hover` (pointer devices only) | `base` |
| focus-visible | `:focus-visible` | the shared focus ring tokens |
| disabled | `aria-disabled="true"`, the `tsel-disabled` class | `base` |

| Id | Rule |
|---|---|
| ORD1 | `disabled` beats open: a trigger that becomes disabled while open closes the popup and cannot reopen it. |
| ORD2 | Escape wins over an option press if both arrive in one frame: the popup closes and no value is chosen. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The trigger is a `button` named by `label`; it reports `aria-expanded` and the popup it controls. | 4.1.2, 4.1.3 |
| AR2 | The popup is a `listbox` named by the same `label`; each option is an `option` with `aria-selected` on the chosen one. | 4.1.2 |
| AR3 | Focus moves into the popup on open and returns to the trigger on close, including a dismissal by Escape or an outside press. | 2.4.3 |
| AR4 | The chosen value is announced once on change through `useAnnounce` (polite), so a screen-reader user hears the new value without moving focus. | 4.1.3 |
| AR5 | The focus ring is at least 2 px, offset, 3:1 against both the control and the surface, visible in every theme. | 1.4.11, 2.4.7 |
| AR6 | The target is at least 24 by 24 px; the default `md` trigger is 32 px high. | 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `trigger` | target | The `button` box; carries `aria-expanded` and the state classes. |
| `value` | inherits | The chosen label or the placeholder; takes the text font and colour from the trigger. |
| `indicator` | target | The trailing chevron; a separate box so a theme can hide it. |
| `popup` | none (reason: reachability-gap) | The listbox lives in the overlay layer, outside the Selector's subtree, so no `::part()` rule reaches it (component-parts-v1 section 2). Its rows delegate to Item. |
| `option` | delegatesTo Item | The rows of the listbox are Items with `as="option"`. |

- **Attributes:** `aria-expanded`, `aria-disabled`, `aria-haspopup` (proposed; not in the V1 aria set,
  section 9). State classes `tsel-open`, `tsel-disabled`.
- **Variables:** `--selector-popup-min-width` (default `var(--size-element-md)` × 6),
  `--selector-focus-offset` (default `var(--focus-outline-offset)`).
- **Theme keys:** `base`, `size:sm`, `size:lg`, `state:open`, `state:hover`, `state:focus-visible`,
  `state:disabled`.
- **Tokens read:** `--color-background-surface-raised`, `--color-text-primary`,
  `--color-text-secondary`, `--color-border-control`, `--size-element-*`, `--radius-element`
  (popup `--radius-container`), `--spacing-*`, focus tokens, `--shadow-outer-med`.

## 7. Relationships

- **Composes:** Item (`as="option"`), Icon (the indicator), Popover or the `<Overlay>` element
  (ADR-081) for the popup, and the overlay host for placement and dismissal.
- **Hooks:** `useListFocus` (the options' roving group and typeahead), `useAnnounce` (the value
  change), `usePressFeedback` (the trigger). The popup's dismissal is the host's, not a hook.
- **Families:** Form Controls. Used by `Select` (with Field's label and error) and by any
  single-choice dropdown. A search field over the same list is ComboBox, out of v1.
- **Overlay and layer:** one `OverlayLayer::Overlay` entry with `dismiss_on_escape` and
  `dismiss_on_outside` on, `OverlayFocus::Content` semantics replaced by "focus the chosen option"
  (section 9), anchored to the trigger's node id, placement `Bottom`/`Start` with flip and shift.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | Evidence gap: no `Selector.tsx`; #618 tracks tier 5 | closed, empty, chosen | Empty or stale trigger label |
| FR2, FR6 | Evidence gap: component unimplemented; the host open/close is `overlay_binding` | closed, open | Popup does not open or toggle |
| FR3 | Evidence gap: component unimplemented; placement is `overlay_placement` | open | Popup unanchored or unfocused |
| FR4 | Evidence gap: component unimplemented | chosen | Value not reported, or reported twice |
| FR5 | Evidence gap: component unimplemented; dismissal is `overlay_dismiss` | open, dismissed | Focus lost to nowhere |
| FR7 | Evidence gap: component unimplemented; the group is `roving_focus` | open, arrows, typed | Two Tab stops, typeahead miss |
| FR8 | Evidence gap: component unimplemented | disabled | Opens while disabled |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: component unimplemented | closed | Layer allocated for a closed form |
| ORD1, ORD2 | Evidence gap: no precedence test | disabled+open, escape+press | Both outcomes apply |
| AR1 to AR6 | Evidence gap: no accessibility snapshot test | open, closed, disabled | Wrong role, lost focus, silent change |

## 9. Current state

**Update (form-selectors landing).** `Selector.tsx` now exists: it composes [Select](Select.md) (which implements
this contract's popup, roles and keyboard with the owner's overlay-host decision) and adds `size`
(`sm`, `md`, `lg`). `MultiSelector` and `ComplexSelector` (this contract's rich-option variant) are
siblings: see [MultiSelector](MultiSelector.md) and [ComplexSelector](ComplexSelector.md). The bullets
below describe the state before ADR-081 and are kept as history; the live gaps are Select's section 9
and those of the siblings (position values instead of keys, #1091).

`packages/tessera-ui/` has no `Selector.tsx` (`ls` confirms). Nothing in the library combines a
trigger with a listbox; `Select` is blocked on this component and on the popup model (section 10).

Gaps against sections 3 to 6:

- **The popup cannot open from TSX.** `OverlayHost` and `OverlayBinding` exist and are tested
  (`overlay_binding`), but the compiler has no `<Overlay>` element: ADR-081 is Proposed and the
  compiler slice is owner-gated. A Selector cannot be written in TSX until then.
- **`option` and `listbox` are not role tokens.** The compile-time role list has 29 tokens and
  includes neither ([common-and-events](../../specs/jsx-intrinsics-v1/common-and-events.md) section
  1.1); `aria-haspopup` is not in the accepted `aria-*` set either. The accessibility tree's `Role`
  enum likewise has no `option`/`listbox` row, so `aria-selected` is the only state expressible.
- **No `callback<string>`.** `#1091` keeps a string out of a scalar callback payload, so `onChange`
  either takes no argument (the caller reads the value from its own state after a `bind::` update) or
  the spec waits on the owner's decision. This spec writes the intended signature and marks it.
- **Focus the chosen option is not a host mode.** `OverlayFocus` offers `Default`, `Content` (the
  first focusable child) and `None`; there is no "the selected item". FR3 needs the host's
  `apply_focus` to take a target, or the component to call `FocusManager::request_focus` after the
  mount.
- **`useTypeahead` does not exist as a hook.** ADR-064 item 7 names it core, but the registry has no
  `typeahead` entry: `behavior_registry_tests.cpp` asserts `!is_registered("typeahead")`, because
  typeahead is a flag on the roving group (`useListFocus`'s `typeahead` option), not its own
  behavior. FR7 uses that flag; the separate hook is not implementable and is not cited.
- **A component has one tab stop only through its parent.** `useListFocus` sets the group on the
  target's subtree; the Selector's listbox is a child of the overlay content, so the group target is
  the listbox node the component builds inside the `<Overlay>`, not the trigger.
- **Little evidence.** Shown on the gallery Fields page (goldens `fields_light` and `fields_dark`); every other section 8 row is an evidence
  gap.
- **The popup is unreachable by `::part()`.** A part is matched only below its component host
  ([component-parts-v1](../../specs/component-parts-v1.md) section 2), and the popup is mounted in the
  overlay layer, not under the trigger. The listbox is styled through a stable class on the content
  the component builds, which is the only path today.

## 10. Decisions and open questions

- **DEC1:** the Selector is the trigger plus the listbox, and `Select` composes it with Field's label
  and error; the popup shape is defined once, not per consuming control.
- **DEC2:** the popup is one non-modal overlay-layer entry, not a modal sheet, because a listbox is
  not a dialog and must let the user see the rest of the form.
- **DEC3:** the option rows are Items rather than a private row type, so keyboard, typeahead and the
  checked marker have one implementation.
- **DEC4:** the popup is uncontrolled-open by default; a controlled `open` is a later prop if a
  caller needs to script it.
- **Open (owner-gated):** the Select popup model of
  [v1-widget-set.md](../../design/v1-widget-set.md) section 4, "a dedicated listbox on the overlay
  host, or the native menu where one exists", is **not decided**. This spec defines the
  overlay-host listbox as the proposed shape (the native menu does not exist on Linux or in the Wasm
  preview, [v1-widget-set.md](../../design/v1-widget-set.md) section 6) and names the native-menu
  alternative as the unanswered question.
- **Open:** whether a section-scoped search over the options ships before ComboBox; whether `size`
  belongs on the Selector or is inherited from a size context (tier 0).
