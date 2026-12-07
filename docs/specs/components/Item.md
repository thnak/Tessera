# Item

One of the tier-5 collection specs written in the [template](_template.md) format against the target
contract of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) items 3 and 4.
Section 9 records that the component does not exist and the engine gaps that block it.

```text
component: Item
family: Table and List
tier: 5
status: draft
implementation: partial (packages/tessera-ui/Item.tsx, item.css; the `row` form only)
verified_by: [library_item]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `as`, `selected`, `disabled`, `onSelect`, `children`, one optional `leading` slot | section 3 |
| Behavior | One activation per click, Enter or Space; selected and disabled states; no state of its own | FR1 to FR8 |
| Accessibility | Role from `as` (`listitem`, `option`, `menuitem`), named by `label`, one tab stop in its parent group | AR1 to AR5 |
| Selection | `selected` is the caller's value; the Item reports it and never stores it | FR4, DEC1 |
| Theming | Two targets (`item`, `leading`); variant and state through attributes and state classes | section 6 |
| Compatibility | `as` values and part names are public API; a closed value is never removed in a minor release | AV1 |

## 2. Intent and ownership

An Item is one row of a collection: a list row, a selectable option or a menu item. It is not a
Button (activation reports a selection, it does not start an action), not the List or Menu that holds
it, and not a control with a value of its own.

- **Owns:** activation reporting, its own parts and row layout, focusability, press feedback, and the
  role/state attributes its `as` value selects.
- **Does not own:** the selected value (the caller), roving focus and typeahead (the parent's focus
  group), opening and closing a popup (Selector, DropdownMenu), the leading content (the caller's
  node), or its position in a set (the container writes `aria-posinset`/`aria-setsize`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Accessible name and the typeahead key | Compile error when missing |
| `as` | `row`, `option`, `menuitem` | `row` | The role and selection attribute the Item takes from its parent | Falls back to `row` with a dev diagnostic |
| `selected` | boolean | false | The caller's selection value for this row | n/a |
| `disabled` | boolean | false | Not activatable; stays in the tree and focusable | n/a |
| `onSelect` | `() => void` | required | Called once per activation | Compile error |
| `children` | `Children` | required | The visible content of the row | Compile error |
| `leading` | a slot (one node) | none | Optional leading content, for example an Icon | `TESSERA_IR_SLOT` today: a component has at most one Slot (section 9) |

Implemented today: `label`, `selected`, `disabled`, `onSelect`, `children`, in the default `row`
form. `as` and `leading` are specified but not expressible (section 9): `as` would need a role
expression or a branch on a literal-only `role`, and `leading` would need a second Slot. A caller
that needs the `option`/`menuitem` role or a leading node uses the intrinsic directly until the
engine gaps close.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | An Item MUST report exactly one activation per pointer click, Enter or Space. | `ClickSynthesizer::keyboard_activatable` excludes `menuitem` and `option`, so no click is synthesized for a key; the Item's own key handler is the one path (section 9). |
| FR2 | A pointer press MUST activate only when press and release share the Item; leaving before release MUST cancel. | The runtime synthesizes a click on the press/release common ancestor, so leaving fires on an ancestor, not the Item. |
| FR3 | While `disabled`, `onSelect` MUST never be called and the Item MUST NOT report pressed. | A disabled row gives no false feedback. |
| FR4 | `selected` MUST be the caller's value; selecting an already-selected Item MUST still report, so the caller owns idempotence. | Matches `Radio`, which reports a repeated selection. |
| FR5 | The Item MUST lay out as one flex row: the `leading` slot, then the label content; the text MUST NOT wrap and MUST truncate with an ellipsis. | A row height that does not change with text stays scannable; `text-overflow: ellipsis` is implemented. The leading slot is absent until a second Slot exists (section 9). |
| FR6 | `as` MUST decide the role and the selection attribute: `row` is `listitem` with no ARIA selection state, `option` is `option` with `aria-selected`, `menuitem` is `menuitem` with no selection attribute. | `aria-selected` is invalid on a `listitem`; plain `menuitem` has no selection state. `as` is not expressible today, so only `row` is built (section 9). |
| FR7 | Inside a focus group the Item MUST be focusable and MUST NOT add a second Tab stop; the group exposes exactly one. | The library invariant "a composite control has one tab stop" (ADR-064 item 9). |
| FR8 | The Item MUST expose pressed, hovered and focused through `usePressFeedback` classes and MUST NOT hold press state itself. | The same contract as Button after #1189. |
| AV1 | A theme may change the row height within the element-size scale, the colours, the radius and the selected marker. It may not change which states exist or the 24 px minimum target. | Keeps behavior portable across themes. |
| PR1 | Activation MUST NOT allocate and MUST NOT rebuild the row; the Item holds no state of its own. | A list row is on the input hot path. |
| PR2 | A state change MUST mark style/paint only, never layout. | A hover must not relayout the list. |

| State | Carried by | Painted by |
|---|---|---|
| rest | none | `base` |
| hover | `:hover` (pointer devices only) | `base` |
| pressed | `:active` (pointer), the `ti-pressed` class (key, from `usePressFeedback`) | `base` |
| focus-visible | `:focus-visible` | the shared focus ring tokens |
| selected | `aria-selected="true"` (`option`), the `ti-selected` class (`row`, `menuitem`; no ARIA state, see section 9) | `state:selected` |
| disabled | `aria-disabled="true"`, the `ti-disabled` class | `base` |

| Id | Rule |
|---|---|
| ORD1 | `disabled` beats hover and pressed: a disabled Item paints neither, but a selected disabled Item keeps its selected marker so the choice stays visible. |
| ORD2 | `selected` beats hover when both apply. |
| ORD3 | In the `menuitem` form the selected marker is a check glyph in the `leading` slot, not a row tint, as on the web; a theme MUST NOT paint both the glyph and the tint. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The role is the one `as` selects (today always `listitem`), and the accessible name is `label`. | 4.1.2 |
| AR2 | A disabled Item reports `aria-disabled` and stays in the accessibility tree and the name computation; it is never removed. | 2.1.1 |
| AR3 | The focus ring is at least 2 px, offset from the edge, 3:1 against both the row and the surface, and visible in every theme. | 1.4.11, 2.4.7 |
| AR4 | The target is at least 24 by 24 px; the default row is 32 px high. | 2.5.8 |
| AR5 | The selected state MUST NOT be colour alone: a 3 px leading edge or a marker in the `leading` slot carries it too, and it survives forced colors and high contrast. | 1.4.1, 1.4.11 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `item` | target | The row box; carries `role` and the state attributes. |
| `leading` | target | The box of the optional leading slot; absent when there is no leading content (and absent today, section 9). |
| `label` | inherits | Takes the body font and text colour from the host; drawn as the `titem-label` class, not a part. |

- **Attributes:** `role="listitem"`, `aria-label`, `aria-disabled`; the state classes
  `ti-selected`, `ti-disabled`. `aria-selected` is not carried (a `listitem` may not have it), and
  `data-selected`/`data-disabled` are the ADR-064 item 5 target (section 9).
- **Variables:** none in this slice. `--item-marker-width` (specified default `3px`) and
  `--item-focus-offset` (specified default `var(--focus-ring-offset)`) are not read yet, because a
  stylesheet custom property must be defined on a theme scope to resolve and the built row uses
  the token directly; `--_item-leading-gap` is unused until `leading` exists.
- **Theme keys:** `base`, `state:hover`, `state:pressed`, `state:focus-visible`, `state:selected`,
  `state:disabled`.
- **Tokens read:** `--surface`, `--surface-hover`, `--surface-pressed`, `--surface-raised`,
  `--accent`, `--on-surface`, `--control-height`, `--control-padding-x`, `--font-sans`,
  `--font-size-body`, `--line-height-body`, `--space-2`, `--focus-ring`, `--focus-ring-width`,
  `--focus-ring-offset`.

## 7. Relationships

- **Composes:** Text (the usual label content) and Icon (a leading node). It delegates no part.
- **Hooks:** `usePressFeedback` for pressed, hovered and focused. Roving focus and typeahead belong to
  the parent's `useListFocus`; the Item declares neither.
- **Families:** Table and List. Parents: `List` (a row), [Selector](Selector.md) (`option`),
  [DropdownMenu](DropdownMenu.md) (`menuitem`). A Table row is not an Item; Table rows have their own
  spec.
- **Overlay:** none. An Item never opens an overlay; a parent that does owns the layer.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_item` (the sheet's `onClick` and `onKeyDown` are present; the row's role is `listitem`, so the runtime synthesizes no keyboard click) | rest, pressed | Activation count wrong |
| FR2 | Evidence gap: the press/release common-ancestor rule is the runtime's (`ClickSynthesizer`); no pointer test for the component | rest, pressed | Leaving does not cancel |
| FR3 | `library_item` (the `onClick` and `onKeyDown` arrows are guarded by `disabled`); evidence gap: no runtime activation count | disabled | `onSelect` fires while disabled |
| FR4, FR6 | `library_item` (no state; `aria-selected` absent on the `listitem`; the `ti-selected` class is the visual state) | selected | Wrong role or missing state |
| FR5 | `library_item` (one content column, `text-overflow: ellipsis` in the sheet); evidence gap: no golden | rest | Wrapped or clipped row |
| FR7 | `library_item` (the row is focusable); the group behavior is covered by `roving_focus` | focus | Two Tab stops |
| FR8 | Evidence gap: no `usePressFeedback` and no press class; `:active` is the pointer style; the hook is covered by `press_feedback` | hover, pressed | No pressed class |
| ORD1 to ORD3 | Evidence gap: no precedence golden; the sheet orders the selected rules after disabled | hover+disabled, hover+selected | Two states painted at once |
| PR1, PR2 | Evidence gap: no allocation or dirty-domain test for the component | hover, selected | Allocation per event, layout on hover |
| AR1 to AR5 | `library_item` (role `listitem`, named by `label`, `aria-disabled`, focusable, a 3 px leading-edge marker besides colour); evidence gap: no accessibility snapshot | all | Unnamed row, invisible ring |

## 9. Current state

`packages/tessera-ui/Item.tsx` and `item.css` implement the default `row` form: a focusable
`listitem` named by `label` that reports `aria-disabled`, activates on a click, Enter or Space
through one guarded handler, and paints its selected state with a raised surface and a 3 px
accent leading edge (the non-colour marker of AR5). `library_item` re-lowers the TSX, assigns
identity, validates, generates C++ and checks the role, the state attributes, the two handlers,
the guard and every class the sheet must draw. The component is presentational (no state), but its
required `onSelect` is one handler, so it lowers through the ordinary codegen path like `Tab` and
`Radio`, not the hook-free `--emit-library-cpp` registry (which carries only `Field` and `Form`).

Gaps against sections 3 to 6:

- **`as` is not a prop.** `role` is a literal-only attribute ([common-and-events](../../specs/jsx-intrinsics-v1/common-and-events.md)
  section 1), and a component cannot forward a prop into a literal attribute (the same rule
  ScrollableArea records for `axis`). A single-return component cannot select one of three literal
  roles without branching the whole tree. The `option` and `menuitem` forms wait for a role
  expression or named slots; this file is `row` (`listitem`) only.
- **`leading` is not a prop.** A component has at most one Slot and a second slot prop is
  `TESSERA_IR_SLOT` ([ir-v1](../../specs/ir-v1.md) section 3.4), so `children` and `leading`
  cannot both exist. The `leading` part and its gap are absent; the label column takes the whole
  row.
- **`selected` is visual only here.** `aria-selected` is forbidden on a `listitem` (ARIA), so the
  `row` form carries the `ti-selected` class and no ARIA state. `ListItem.tsx` records the same.
- **No `usePressFeedback`.** The component declares no hook, so pressed is `:active` only; the
  `ti-pressed` keyboard class of FR8 needs a behaviour the owner attaches (Button forwarded its
  `usePressFeedback` output, the pattern to follow).
- **A held key repeat is not filtered.** The `onKeyDown` arrow reads only `e.key`; `e.repeat` in
  the guard is rejected by the subset's handler expression lowering, so autorepeat re-reports
  `onSelect` while Enter/Space is held. Filtering it needs a scene-level activation or a
  `repeat`-aware guard and is a follow-up; the runtime's own keyboard click (for `button`-like
  roles) already suppresses a repeat.
- **The synthetic text run does not inherit `text-overflow`.** The row's content column sets
  `white-space: nowrap`, `overflow: hidden` and `text-overflow: ellipsis`, but a bare `{children}`
  text run in a plain component is a synthetic `Text` whose own computed style does not inherit
  `text-overflow` (it is not an inherited property), so a caller that needs paint-time truncation
  wraps its label in a `<Text>` that carries the class. FR5's layout (one non-wrapping row) is
  unaffected.
- **No `data-*` path.** The state classes of section 6 are the working form; `data-selected` /
  `data-disabled` are the ADR-064 item 5 target (the engine has no data-attribute setter).
- **Disabled items are skipped by roving.** `FocusManager::collect_items` excludes
  `aria-disabled="true"`, so a disabled Item is unreachable by the arrow keys even though AR2 makes
  it focusable. The engine and the rule disagree (open question).
- **No gallery page or golden.** The test proves lowering, identity, validation, the role/state
  attributes, the handlers and the sheet; there is no rendered page, theme golden or accessibility
  snapshot yet.

## 10. Decisions and open questions

- **DEC1:** the role is chosen by an `as` prop (`row`, `option`, `menuitem`), because `role` is a
  reserved prop name and a component has no context to read its parent.
- **DEC2:** `label` is a required prop rather than derived from `children`, because typeahead matches
  `aria-label` and a component cannot read its children's text at runtime.
- **DEC3:** the Item stores no state; `selected` and `disabled` are props and activation is reported,
  so a list with a caller-owned value needs no second copy of it.
- **DEC4:** a disabled Item stays in the tree and focusable, so a tooltip or an announcement can
  explain it (ADR-064 item 9), even though the roving group skips it today.
- **DEC5 (implementation):** the built form is `row` with one `item` part. `as` and `leading` are
  deferred, not stubbed: a prop routed into the literal-only `role` is rejected by the subset, and
  a second slot cannot coexist with `children`. The row activates through its own `onKeyDown`
  because a `listitem` is not in `ClickSynthesizer::keyboard_activatable`, so no keyboard click is
  synthesized (FR1). Selection is the `ti-selected` class plus the accent leading edge (AR5), and
  no `aria-selected` is set on a `listitem`.
- **Open:** how a disabled Item is reached by the keyboard, given that the roving group skips
  `aria-disabled`; whether `leading` ships after named slots or as an element-typed prop; whether a
  `row` with a caller-owned selection should instead use `aria-current`, since ARIA forbids
  `aria-selected` on a `listitem`.
