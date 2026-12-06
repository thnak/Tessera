# Item

One of the tier-5 collection specs written in the [template](_template.md) format against the target
contract of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) items 3 and 4.
Section 9 records that the component does not exist and the engine gaps that block it.

```text
component: Item
family: Table and List
tier: 5
status: draft
implementation: none (no packages/tessera-ui/Item.tsx)
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `as`, `selected`, `disabled`, `onSelect`, `children`, one optional `leading` slot | section 3 |
| Behavior | One activation per click, Enter or Space; selected and disabled states; no state of its own | FR1 to FR8 |
| Accessibility | Role from `as` (`listitem`, `option`, `menuitem`), named by `label`, one tab stop in its parent group | AR1 to AR5 |
| Selection | `selected` is the caller's value; the Item reports it and never stores it | FR4, DEC1 |
| Theming | One target (`item`); variant and state through attributes and state classes | section 6 |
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

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | An Item MUST report exactly one activation per pointer click, Enter or Space. | `ClickSynthesizer::keyboard_activatable` excludes `menuitem` and `option`, so no click is synthesized for a key; the Item's own key handler is the one path (section 9). |
| FR2 | A pointer press MUST activate only when press and release share the Item; leaving before release MUST cancel. | The runtime synthesizes a click on the press/release common ancestor, so leaving fires on an ancestor, not the Item. |
| FR3 | While `disabled`, `onSelect` MUST never be called and the Item MUST NOT report pressed. | A disabled row gives no false feedback. |
| FR4 | `selected` MUST be the caller's value; selecting an already-selected Item MUST still report, so the caller owns idempotence. | Matches `Radio`, which reports a repeated selection. |
| FR5 | The Item MUST lay out as one flex row: the `leading` slot, then the label content; the text MUST NOT wrap and MUST truncate with an ellipsis. | A row height that does not change with text stays scannable; `text-overflow: ellipsis` is implemented. |
| FR6 | `as` MUST decide the role and the selection attribute: `row` is `listitem` with no ARIA selection state, `option` is `option` with `aria-selected`, `menuitem` is `menuitem` with no selection attribute. | `aria-selected` is invalid on a `listitem`; plain `menuitem` has no selection state, and the checked subforms are not role tokens (section 9). |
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
| AR1 | The role is the one `as` selects, and the accessible name is `label`. | 4.1.2 |
| AR2 | A disabled Item reports `aria-disabled` and stays in the accessibility tree and the name computation; it is never removed. | 2.1.1 |
| AR3 | The focus ring is at least 2 px, offset from the edge, 3:1 against both the row and the surface, and visible in every theme. | 1.4.11, 2.4.7 |
| AR4 | The target is at least 24 by 24 px; the default row is 32 px high. | 2.5.8 |
| AR5 | The selected or checked state MUST NOT be colour alone: a 3 px leading edge or a marker in the `leading` slot carries it too, and it survives forced colors and high contrast. | 1.4.1, 1.4.11 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `item` | target | The row box; carries `role` and the state attributes. |
| `leading` | target | The box of the optional leading slot; absent when there is no leading content. |
| `label` | inherits | Takes the body font and text colour from the host. |

- **Attributes:** `role`, `aria-selected`, `aria-checked`, `aria-disabled`; the state classes
  `ti-selected`, `ti-disabled`. `data-selected`/`data-disabled` are the ADR-064 item 5 target: the
  engine has no data-attribute setter yet (section 9).
- **Variables:** `--item-marker-width` (default `3px`), `--item-focus-offset` (default
  `var(--focus-outline-offset)`). Private: `--_item-leading-gap`.
- **Theme keys:** `base`, `state:hover`, `state:pressed`, `state:focus-visible`, `state:selected`,
  `state:disabled`.
- **Tokens read:** `--color-background-surface`, `--color-background-sunken`,
  `--color-accent-fill`, `--color-text-primary`, `--color-border`, `--size-element-*`,
  `--radius-element`, `--spacing-*`, focus tokens.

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
| FR1, FR2 | Evidence gap: no `Item.tsx`, no test; #618 tracks tier 5 | rest, pressed | Activation count wrong |
| FR3 | Evidence gap: component unimplemented | disabled | `onSelect` fires while disabled |
| FR4, FR6 | Evidence gap: component unimplemented; `option` is not a role token (section 9) | selected | Wrong role or missing state |
| FR5 | Evidence gap: no golden | rest | Wrapped or clipped row |
| FR7 | Evidence gap: component unimplemented; the group behavior is covered by `roving_focus` | focus | Two Tab stops |
| FR8 | Evidence gap: component unimplemented; the hook is covered by `press_feedback` | hover, pressed | No pressed class |
| ORD1 to ORD3 | Evidence gap: no precedence golden | hover+disabled, hover+selected | Two states painted at once |
| PR1, PR2 | Evidence gap: no allocation or dirty-domain test for the component | hover, selected | Allocation per event, layout on hover |
| AR1 to AR5 | Evidence gap: no accessibility snapshot test for the component | all | Unnamed row, invisible ring |

## 9. Current state

`packages/tessera-ui/` has no `Item.tsx` (`ls` confirms). The nearest shipped component is
`ListItem.tsx`: a `listitem` with a visual `selected` highlight that, as its own header says, "takes
no focus and has no callback". It is `List`-only and is not this component.

Gaps against sections 3 to 6:

- **Role comes from `as`, not a `role` prop.** `className`, `style`, `id`, `role`, `aria-*` and event
  props are reserved component prop names ([component-model-v1](../../specs/component-model-v1.md)
  section 3), so a component cannot accept `role`; `as` is the closed substitute (DEC1).
- **`option` is not a role token.** The compile-time list has 29 tokens
  ([common-and-events](../../specs/jsx-intrinsics-v1/common-and-events.md) section 1.1) and includes
  `listitem` and `menuitem` but not `option`, `listbox`, `combobox`, `menubar`,
  `menuitemcheckbox`, `menuitemradio` or `separator`. The accessibility `Role` enum and its traits
  table have no `option`/`listbox` row either. The `option` form is specified here and cannot be
  expressed until those land.
- **One Slot per component.** `TESSERA_IR_SLOT` refuses a second Slot, and a prop of type element
  is reserved for named slots ([ir-v1](../../specs/ir-v1.md) section 3.4), so `children` and
  `leading` cannot both be slots today. FR5's layout is unaffected; the `leading` row is absent.
- **Key activation is the Item's.** `ClickSynthesizer::keyboard_activatable` accepts
  `button`, `switch`, `checkbox`, `radio`, `link` and `tab` only, and `enter_activates` drops
  `checkbox` and `radio`; `menuitem` and `option` are in neither list, so Enter/Space produce no
  click. FR1 needs a key handler in the component.
- **No `data-*` path.** `SceneStyleTree::fill_view` exposes only `role` and the `aria-*` pairs as
  selector attributes, and no scene-node setter stores a `data-*` pair. The state classes of section
  6 are the working form; `data-*` is the ADR-064 item 5 target.
- **Disabled items are skipped by roving.** `FocusManager::collect_items` excludes nodes with
  `aria-disabled="true"`, and `roving_stop` does the same, so a disabled Item is unreachable by the
  arrow keys. AR2 says it stays focusable; the engine and the rule disagree (open question).
- **Typeahead reads `aria-label` only.** `FocusManager::typeahead` matches the prefix against
  `label_of`, which returns the node's `aria-label`; visible text is not consulted. That is why
  `label` is a required prop (DEC2).
- **No evidence.** There is no gallery page, golden or test name for an Item; every section 8 row is
  an evidence gap, not a missing tweak.

## 10. Decisions and open questions

- **DEC1:** the role is chosen by an `as` prop (`row`, `option`, `menuitem`), because `role` is a
  reserved prop name and a component has no context to read its parent.
- **DEC2:** `label` is a required prop rather than derived from `children`, because typeahead matches
  `aria-label` and a component cannot read its children's text at runtime.
- **DEC3:** the Item stores no state; `selected` and `disabled` are props and activation is reported,
  so a list with a caller-owned value needs no second copy of it.
- **DEC4:** a disabled Item stays in the tree and focusable, so a tooltip or an announcement can
  explain it (ADR-064 item 9), even though the roving group skips it today.
- **Open:** how a disabled Item is reached by the keyboard, given that the roving group skips
  `aria-disabled`; whether `leading` ships after named slots or as an element-typed prop; whether a
  `row` with `aria-selected` should instead use `aria-current`, since ARIA forbids `aria-selected` on
  a `listitem`.
