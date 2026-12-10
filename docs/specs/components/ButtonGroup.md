# ButtonGroup

The Action-family joined row of related controls, written against the [template](_template.md) and [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) items 3 and 4. Catalogue row: [action.md](../../design/component-catalogue/action.md) (Button; Divider).

```text
---
component: ButtonGroup
family: Action
tier: 2
status: draft
implementation: complete, packages/tessera-ui/ButtonGroup.tsx, button-group.css
verified_by: [library_action_container]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `children` (the controls) | section 3 |
| Behavior | Presentational: one gap-free row; each control keeps its own behavior | FR1, FR2 |
| Accessibility | `group` named by `label`; no roving, each control its own Tab stop | AR1, AR2 |
| Theming | One target (`tbg`) | section 6 |
| Compatibility | The part name and `label` are API | AV1 |

## 2. Intent and ownership

A ButtonGroup says that several actions belong together (Bold, Italic, Underline; Cut, Copy, Paste) and draws them as one row. It is not a Toolbar (a roving composite with one Tab stop, see [Toolbar](Toolbar.md)) and not a SegmentedControl (a value).

- **Owns:** the row layout and the group name.
- **Does not own:** what a control does, its variant or size (Button), and one-of-many state (SegmentedControl).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Accessible name of the group | Compile error when missing |
| `children` | `Children` | required | The controls | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The group MUST lay its children in one row with no gap between them. | Adjacent controls read as one unit. |
| FR2 | The group MUST NOT change the Tab order: every child control stays a tab stop. | A button group is a visual join, not a composite widget. |
| AV1 | A theme may round only the outer corners and draw shared dividers; it may not change the order or the roles. | Look is the theme's, structure is not. |
| PR1 | The group MUST add one node and no per-frame work. | Pure layout. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tbg` | `base` |
| disabled | each child control's own `aria-disabled` | the child |

No precedence rules: the group has no state of its own.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The group is a `group` named by `label`. | 1.3.1, 4.1.2 |
| AR2 | Each child control keeps its own role, name, focus ring and 24 px target. | 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tbg` | target | The row. |
| control | delegatesTo Button | Each child owns its own parts. |
| divider | delegatesTo Divider | Optional separator between controls; not drawn by the group. |

- **Attributes:** `role="group"`, `aria-label`.
- **Variables:** none (the look reads role tokens only).
- **Theme keys:** `base`, `variant:joined`.
- **Tokens read:** `--font-sans`, `--on-surface`, typography tokens.

## 7. Relationships

Composes `Button`, `IconButton`, `ToggleButton` (any control in the Children slot). Family: Action. No hooks, no overlay.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 | `library_action_container` | static | wrong role or a gap |
| AV1, PR1 | Evidence gap: no golden per theme | all | n/a |

## 9. Current state

Implemented as a presentational group. Gap: joined outer-corner rounding needs a child-position selector (`:first-child`/`:last-child` is not in the style subset used by the library sheets); until then the children keep their own radius.

## 10. Decisions and open questions

- **DEC1:** no roving focus, so it does not duplicate Toolbar.
- **Open:** whether a `divider` part is added once `Divider` takes a vertical orientation.
