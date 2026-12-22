# Item

One of the tier-5 collection specs written in the [template](_template.md) format against the target
contract of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) items 3 and 4.
Section 9 records the engine gaps that remain.

```text
component: Item
family: Table and List
tier: 5
status: draft
implementation: partial (packages/tessera-ui/Item.tsx, item.css; all three `as` forms)
verified_by: [library_item, scene_component, lowering_nodes]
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
| `as` | `row`, `option`, `menuitem` | `row` | The role and selection attribute the Item takes from its parent | Any other value falls back to `row` |
| `selected` | boolean | false | The caller's selection value for this row | n/a |
| `disabled` | boolean | false | Not activatable; stays in the tree and focusable | n/a |
| `onSelect` | `() => void` | required | Called once per activation | Compile error |
| `children` | `Children` | required | The visible content of the row | Compile error |
| `leading` | a slot (one node) | none | Optional leading content, for example an Icon | `TESSERA_IR_SLOT` today: a component has at most one Slot (section 9) |

Implemented today: `label`, `as`, `selected`, `disabled`, `onSelect`, `children`, in all three
`as` forms. `leading` is specified but not expressible (section 9): it would need a second Slot. A
caller that needs a leading node uses the intrinsic directly until the engine gap closes.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | An Item MUST report exactly one activation per pointer click, Enter or Space. | In the `option`/`menuitem` forms the runtime synthesizes the keyboard click (`ClickSynthesizer::keyboard_activatable`), so the Item's key handler must not also select: it claims nothing there. In the `row` (`listitem`) form no click is synthesized, so the key handler calls `preventDefault` (consuming the gesture) and reports the activation itself; a click always routes through `onClick` (section 9). |
| FR2 | A pointer press MUST activate only when press and release share the Item; leaving before release MUST cancel. | The runtime synthesizes a click on the press/release common ancestor, so leaving fires on an ancestor, not the Item. |
| FR3 | While `disabled`, `onSelect` MUST never be called and the Item MUST NOT report pressed. | A disabled row gives no false feedback. |
| FR4 | `selected` MUST be the caller's value; selecting an already-selected Item MUST still report, so the caller owns idempotence. | Matches `Radio`, which reports a repeated selection. |
| FR5 | The Item MUST lay out as one flex row: the `leading` slot, then the label content; the text MUST NOT wrap and MUST truncate with an ellipsis. | A row height that does not change with text stays scannable; `text-overflow: ellipsis` is implemented. The leading slot is absent until a second Slot exists (section 9). |
| FR6 | `as` MUST decide the role and the selection attribute: `row` is `listitem` with no ARIA selection state, `option` is `option` with `aria-selected`, `menuitem` is `menuitem` with no selection attribute. | `aria-selected` is invalid on a `listitem`; plain `menuitem` has no selection state. `role` is an expression attribute (common-and-events section 1), so one root forwards the mapped token and the empty dynamic `aria-selected` of the other forms is no attribute at all. |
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
| selected | `aria-selected` (`option` only; absent in `row`/`menuitem`), the `ti-selected` class (all forms) | `state:selected` |
| disabled | `aria-disabled="true"`, the `ti-disabled` class | `base` |

| Id | Rule |
|---|---|
| ORD1 | `disabled` beats hover and pressed: a disabled Item paints neither, but a selected disabled Item keeps its selected marker so the choice stays visible. |
| ORD2 | `selected` beats hover when both apply. |
| ORD3 | In the `menuitem` form the selected marker is a check glyph in the `leading` slot, not a row tint, as on the web; a theme MUST NOT paint both the glyph and the tint. |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The role is the one `as` selects (`row`/unknown is `listitem`, `option` is `option`, `menuitem` is `menuitem`), and the accessible name is `label`. | 4.1.2 |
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

- **Attributes:** `role` (the `as` token: `listitem`, `option` or `menuitem`), `aria-label`,
  `aria-disabled`, and `aria-selected` in the `option` form only; the state classes
  `ti-selected`, `ti-disabled`. `data-selected`/`data-disabled` are the ADR-064 item 5 target
  (section 9).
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
| FR1 | `library_item` (the sheet's `onClick` and `onKeyDown` are present; the generated row-form key handler reads back `prevent_default`) | rest, pressed | Activation count wrong |
| FR2 | Evidence gap: the press/release common-ancestor rule is the runtime's (`ClickSynthesizer`); no pointer test for the component | rest, pressed | Leaving does not cancel |
| FR3 | `library_item` (the `onClick` and `onKeyDown` arrows are guarded by `disabled`); evidence gap: no runtime activation count | disabled | `onSelect` fires while disabled |
| FR4, FR6 | `library_item` (no state; the `as` default is `row`; the role conditional is `option`/`menuitem`/`listitem`; `aria-selected` is `"true"`/`"false"` only in the option form and empty — no attribute — in the other two; the generated C++ applies the role at run time and removes the pair outside the option form); `scene_component` (an expression role on a mounted View follows state, with `aria-selected` absent before and present after); `lowering_nodes` (an expression role lowers as the conditional, literal spellings unchanged, an off-list token untouched) | selected | Wrong role or missing state |
| FR5 | `library_item` (one content column, `text-overflow: ellipsis` in the sheet); evidence gap: no golden | rest | Wrapped or clipped row |
| FR7 | `library_item` (the row is focusable); the group behavior is covered by `roving_focus` | focus | Two Tab stops |
| FR8 | Evidence gap: no `usePressFeedback` and no press class; `:active` is the pointer style; the hook is covered by `press_feedback` | hover, pressed | No pressed class |
| ORD1 to ORD3 | Evidence gap: no precedence golden; the sheet orders the selected rules after disabled | hover+disabled, hover+selected | Two states painted at once |
| PR1, PR2 | Evidence gap: no allocation or dirty-domain test for the component | hover, selected | Allocation per event, layout on hover |
| AR1 to AR5 | `library_item` (role by `as`, named by `label`, `aria-disabled`, focusable, a 3 px leading-edge marker besides colour); evidence gap: no accessibility snapshot of the Item itself | all | Unnamed row, invisible ring |

## 9. Current state

`packages/tessera-ui/Item.tsx` and `item.css` implement all three `as` forms. The role is the
expression the common `role` attribute now accepts: `row` (the default) and any unknown value are
a `listitem`, `option` is `option`, `menuitem` is `menuitem`. `aria-selected` is carried only in
the `option` form; in the other two the dynamic value is empty, which codegen applies as no
attribute (the pair is removed). A click activates through `onClick`; Enter and Space activate
through the runtime's synthesized keyboard click in the `option`/`menuitem` forms, and through the
Item's own key handler — which claims the gesture with `preventDefault` — in the `row` form, where
no click is synthesized. `library_item` re-lowers the TSX, assigns identity, validates, generates
C++ and checks the props (including the `as` default), the role and `aria-selected` conditionals,
the generated run-time role application and pair removal, and every class the sheet must draw. The
component is presentational (no state), but its required `onSelect` is one handler, so it lowers
through the ordinary codegen path like `Tab` and `Radio`, not the hook-free `--emit-library-cpp`
registry (which carries only `Field` and `Form`).

Gaps against sections 3 to 6:

- **`leading` is not a prop.** A component has at most one Slot and a second slot prop is
  `TESSERA_IR_SLOT` ([ir-v1](../../specs/ir-v1.md) section 3.4), so `children` and `leading`
  cannot both exist. The `leading` part and its gap are absent; the label column takes the whole
  row.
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
- **No accessibility snapshot.** Shown on the gallery Layout page (goldens `layout_light` and `layout_dark`), with a runtime check in `gallery_catalogue_runtime`
  (selection and the disabled option); the unit test proves the rest of the contract.

## 10. Decisions and open questions

- **DEC1:** the role is chosen by an `as` prop (`row`, `option`, `menuitem`), because `role` is a
  reserved prop name and a component has no context to read its parent.
- **DEC2:** `label` is a required prop rather than derived from `children`, because typeahead matches
  `aria-label` and a component cannot read its children's text at runtime.
- **DEC3:** the Item stores no state; `selected` and `disabled` are props and activation is reported,
  so a list with a caller-owned value needs no second copy of it.
- **DEC4:** a disabled Item stays in the tree and focusable, so a tooltip or an announcement can
  explain it (ADR-064 item 9), even though the roving group skips it today.
- **DEC5 (implementation):** all three `as` forms are built on the one `item` part; `leading` is
  deferred, not stubbed, because a second slot cannot coexist with `children`. The common `role`
  attribute is an expression (common-and-events section 1), so the form forwards its mapped token
  instead of branching the tree. Exactly one activation path reports per form (FR1): the runtime
  synthesizes the keyboard click for `option`/`menuitem`, and the `row` form's own `onKeyDown`
  reports it with `preventDefault`. Selection is the `ti-selected` class plus the accent leading
  edge (AR5) in every form, and `aria-selected` only in `option`.
- **Open:** how a disabled Item is reached by the keyboard, given that the roving group skips
  `aria-disabled`; whether `leading` ships after named slots or as an element-typed prop; whether a
  `row` with a caller-owned selection should instead use `aria-current`, since ARIA forbids
  `aria-selected` on a `listitem`.
