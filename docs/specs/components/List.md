# List

The vertical list container of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3 (tier 5, collections), written against the [template](_template.md) and the catalogue's
[Table & List](../../design/component-catalogue/table-and-list.md) row. It is a named `list` whose
rows are `ListItem`s in the Children slot.

```text
component: List
family: Table and List
tier: 5
status: current
implementation: complete, packages/tessera-ui/List.tsx, ListItem.tsx, list.css
verified_by: [gallery_inputs_runtime, library_controls_style, tests/golden/gallery/inputs_*.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `children` | section 3 |
| Behavior | A bordered column of rows with hairlines between them | FR1, FR2 |
| Accessibility | `role="list"` named by `label`; each `ListItem` is a `listitem`; not focusable | AR1, AR2 |
| Theming | Classes `tlst`, `tli`, `tli-on`, `tli-off`; theme tokens only | section 6, FR3 |
| Compatibility | `label` stays required; a new row state adds a part, not a rename | AV1 |

## 2. Intent and ownership

A List groups a small fixed set of rows with a stable look. Selection, roving focus and
virtualization are not in the component: the rows are presentational content, and a caller that
needs an interactive collection uses the Select listbox model or a virtualized list.

- **Owns:** the list's `list` role and accessible name, the bordered column look and the row
  dividers.
- **Does not own:** row content (the `children`/`ListItem` bodies), selection state (a
  `ListItem`'s `selected` is a caller-provided highlight), focus roving or virtualization.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | `string` | required | Accessible name of the list (`aria-label`) | Compile error when missing |
| `children` | `Children` | required | The rows, normally `ListItem`s | Compile error when missing |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST render one `View` with `role="list"`, `aria-label` equal to `label`, and class `tlst`, with the children spliced into it. | One list node with its rows direct children. |
| FR2 | A `ListItem` MUST be a `listitem`; the list lays rows out in a column, each row full width with a bottom hairline. | Screen readers announce position and count. |
| FR3 | The look MUST use theme tokens only. | Every theme and density restyles the list. |
| AV1 | A theme may change border, radius, fill, padding and divider colour; it may not remove the list or listitem roles. | Semantics stay portable. |
| PR1 | The component MUST allocate one box and nothing per frame. | A list is steady-state content. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tlst` | `base` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The list MUST be `role="list"` with an accessible name from `label`. | 1.3.1, 4.1.2 |
| AR2 | The list MUST NOT be focusable and MUST NOT take a tab stop; rows keep their own content semantics. | 2.1.1, 1.3.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tlst` | target | The bordered column (`width: 100%`, `box-sizing: border-box`). |
| `tli`, `tli-on`, `tli-off` | delegatesTo `ListItem` | Row parts owned by the item spec. |

- **Attributes:** `role="list"`, `aria-label="<label>"`.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** `--border-width`, `--border`, `--radius-md`, `--surface`, `--font-sans`,
  `--font-size-body`, `--line-height-body`, `--on-surface`, `--control-height`,
  `--control-padding-x`.

## 7. Relationships

- **Composes:** `View`; its rows are `ListItem`s and other content in the Children slot.
- **Hooks:** none.
- **Families:** Table and List, beside `ListItem` and `MetadataList`. Selection roving focus waits
  for the Select listbox model (#305); virtualization is the VirtualList engine's, not a List prop.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, AR1 | `gallery_inputs_runtime` (one named `list`, three `listitem`s) | rest | Missing role, name or rows |
| FR2, FR3 | `library_controls_style` (`list.css` compiles, classes and tokens) | rest | Missing class or token |
| AV1 | `tests/golden/gallery/inputs_{light,dark,high_contrast,rtl}.png` | themes, RTL | Row or border drift |
| AR2 | `gallery_inputs_runtime` (no list or item is focusable) | rest | Added tab stop |
| PR1 | Evidence gap: no allocation probe | rest | Per-frame allocation |

## 9. Current state

Complete in `packages/tessera-ui/List.tsx`, `ListItem.tsx` and `list.css`. The inputs gallery page
shows a named list of three rows with one selected, and the runtime test checks the roles, name,
count and selected class. Not built: header/reorder anatomy from the catalogue, roving focus and
virtualization (those are separate components and the Select listbox model).

## 10. Decisions and open questions

- **DEC1:** The list is presentational, with selection a visual `ListItem` prop instead of a
  controlled listbox: without the Select popup model there is no keyboard-select contract to own.
- **DEC2:** No header, description or reorder slot in V1: the single Children slot takes each row's
  content.
