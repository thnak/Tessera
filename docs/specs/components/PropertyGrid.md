# PropertyGrid

The name and editor inspector of the stage 4 catalogue
([component-library](../../design/component-library.md) section 3), written against the
[template](_template.md).

```text
component: PropertyGrid
family: Form Controls
tier: 4
status: current
implementation: complete (packages/tessera-ui/PropertyGrid.tsx, PropertyGroup.tsx, PropertyRow.tsx, property-grid.css)
verified_by: [gallery_data_views_runtime, gallery_golden_data_views_light]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `PropertyGrid`: `label`; `PropertyGroup`: `label`, `defaultExpanded`; `PropertyRow`: `name`, `description`, `modified`, `onReset` | section 3 |
| Behavior | The row's slot is the editor; a group collapses; reset appears on a modified row | FR1 to FR4 |
| Accessibility | `group`s named by label and property name; a `button` header with `aria-expanded` | AR1 to AR3 |

## 2. Intent and ownership

A PropertyGrid edits the settings of one selected object. Editors are the library's inputs, so there
is no type switch and no second editing model.

- **Owns:** the two-column layout, category collapse, the modified mark and the reset button.
- **Does not own:** values, validation, what "modified" means, or the editors' keys and names.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `PropertyGrid.label`, `PropertyGroup.label` | text | required | Accessible name; the group's header text | Compile error when missing |
| `defaultExpanded` | boolean | true | Initial state of a group | n/a |
| `PropertyRow.name` | text | required | Name column and row group name | Compile error when missing |
| `description` | text | "" | Muted line under the name | Empty draws nothing |
| `modified` | boolean | false | Accent edge and reset button | n/a |
| `onReset`, `resetLabel` | `() => void`, text | none, "Reset" | Reset asked; button text, followed by `name` in its accessible name | n/a |
| `children` | nodes | required | Rows and groups; a row's editor (any control, or `Text` when read-only) | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A closed group's rows MUST be `display: none` (no layout, focus or accessibility). | Same as `Tree`. |
| FR2 | The reset button MUST exist only while `modified`. | No dead control. |
| FR3 | The reset column MUST keep its width, so editors do not move when a row changes. | Stable layout. |
| FR4 | A row MUST NOT handle keys of its editor. | Editors own arrows, Space and Enter. |

PR1: one node set per row, nothing per frame. Rows are not virtualized.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The grid, each group body and each row are `group`s named by label or property name. | 1.3.1 |
| AR2 | The group header is a focusable `button` with `aria-expanded`; Enter, Space and click flip it. | 4.1.2 |
| AR3 | The caller MUST name each editor with the property name; the row group does not name it. | 4.1.2 |

It is deliberately not an ARIA `grid`: navigation is Tab order, so editors keep their arrow keys.

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tpgr`, `tpgr-head`, `tpgr-twisty`, `tpgr-title`, `tpgr-body` | target | Frame and category |
| `tpgr-row`, `tpgr-name`, `tpgr-label`, `tpgr-desc`, `tpgr-editor`, `tpgr-tail`, `tpgr-reset` | target | One row |
| `tpgr-input` | target | Class for a `TextInput` editor |

- **Tokens read:** surface, border, accent, focus ring, space, radius, control height and font tokens.

## 7. Relationships

Composes View and Text; hook `useState` in `PropertyGroup`. Editors in the gallery: `TextInput`,
`Switch`, `SegmentedControl`. A field component that draws its own label (`TextField`,
`NumberInput`) repeats the name; use a bare control.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 to AR3 | `gallery_data_views_runtime` | default, modified, reset, closed | Wrong state or control |
| FR3, look | `gallery_golden_data_views_{light,dark,high_contrast}` | per theme | Pixel difference |

## 9. Current state

Implemented. Gaps: the name column is a fixed share (35%), not resizable; no filter box; no
virtualization.

## 10. Decisions and open questions

- DEC1: editors are slots, not a `kind` prop, so any control works and values stay with the caller.
- DEC2: a group owns its expansion (as `TreeItem`); controlled expansion is not offered.
