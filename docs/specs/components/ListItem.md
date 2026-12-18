# ListItem

One row of a [List](List.md) (ADR-064 tier 5, collections), written against the
[template](_template.md). It renders the caller's content as a full-width row with a hairline below
and an optional selected highlight.

```text
component: ListItem
family: Table and List
tier: 5
status: current
implementation: complete, packages/tessera-ui/ListItem.tsx, list.css
verified_by: [gallery_inputs_runtime, library_controls_style, tests/golden/gallery/inputs_*.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `selected`, `children` | section 3 |
| Behavior | A `listitem` row whose content is the Children slot | FR1, FR2 |
| Accessibility | `role="listitem"`, no focus, no callback; `selected` is visual only | AR1, AR2 |
| Theming | Classes `tli`, `tli-on`, `tli-off`; tokens only | section 6, FR3 |
| Compatibility | `selected` stays a boolean highlight; a control row is a `listbox` option | AV1 |

## 2. Intent and ownership

A ListItem is the row shape of a List: content on the inline start, a bottom divider, and an
accent edge with a raised surface when selected. It is not a control and keeps no state.

- **Owns:** the row's box, its divider, and the visual selected highlight.
- **Does not own:** the `list` role and name (the parent `List`), selection state (the caller), and
  activation (a row that acts is a Button or a listbox option).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `selected` | `boolean` | `false` | Visual highlight: raised surface and accent inline-start edge | n/a |
| `children` | `Children` | required | The row content | Compile error when missing |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST render one `View` with `role="listitem"`, class `tli` and either `tli-on` or `tli-off`. | One stable row part for a theme. |
| FR2 | The row MUST fill its list's inline size (`width: 100%`, `box-sizing: border-box`) and carry a bottom hairline. | Rows tile edge to edge without bleeding past the border. |
| FR3 | The look MUST use theme tokens only. | Every theme and density restyles the row. |
| AV1 | `selected` MUST remain a visual state: the component MUST NOT take focus, expose `aria-selected` or call a callback. | A `listitem` is not a selectable control; that is a listbox. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tli-off` | `base` |
| selected | `tli-on` | `variant:selected` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The row MUST be `role="listitem"` inside a `list`; its accessible name is its content. | 1.3.1, 4.1.2 |
| AR2 | The row MUST NOT be focusable and MUST NOT expose `aria-selected`; a list whose selection assistive technology must announce is a `listbox` (#305). | 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tli` | target | The row box shared by both states. |
| `tli-on`, `tli-off` | target | Selected/unselected states. |

- **Attributes:** `role="listitem"`.
- **Variables:** none.
- **Theme keys:** `base`, `variant:selected`.
- **Tokens read:** `--border-width`, `--border`, `--control-height`, `--control-padding-x`,
  `--surface`, `--surface-raised`, `--accent`.

## 7. Relationships

- **Composes:** `View` around the Children slot.
- **Hooks:** none.
- **Families:** Table and List; the row of a [List](List.md).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, AV1 | `gallery_inputs_runtime` (three rows, one `tli-on`, none focusable) | rest, selected | Wrong class or focusable row |
| FR2, FR3 | `library_controls_style` (`list.css` compiles, row classes and tokens) | rest, selected | Missing rule or token |
| AV1 | `tests/golden/gallery/inputs_{light,dark,high_contrast,rtl}.png` | themes, RTL | Accent edge or surface drift |

## 9. Current state

Complete in `packages/tessera-ui/ListItem.tsx` and `list.css`, exercised by the inputs gallery
page's three-row list. Not built: a `description` part, a reorder handle and a trailing content
slot; the Children slot holds the whole row.

## 10. Decisions and open questions

- **DEC1:** `selected` is a visual boolean, not a controlled selection: `aria-selected` is not
  valid on a `listitem`, so announcing selection waits for the listbox model.
- **DEC2:** No built-in trailing indicator or action; the caller composes those in the Children
  slot.
