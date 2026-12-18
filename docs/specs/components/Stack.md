# Stack

The tier-1 flex container of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It lays children out in a row or column
with token gap and cross-axis alignment.

```text
component: Stack
family: Layout
tier: 1
status: current
implementation: complete, packages/tessera-ui/Stack.tsx, layout.css
verified_by: [gallery_foundations_runtime, gallery_settings_runtime, library_controls_style, library_stage1, tests/golden/gallery/foundations_*.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `direction`, `gap`, `align`, `children` | section 3 |
| Behavior | A flex container with token gap and cross-axis alignment | FR1 to FR3 |
| Accessibility | No role; not focusable; adds layout only | AR1, AR2 |
| Theming | Classes `tstk`, `tstk-column|row`, `tstk-gap-*`, `tstk-align-*`; tokens only | section 6, FR4 |

## 2. Intent and ownership

A Stack is the layout container the library and starter pages use for vertical sections and
footer rows. It is not a semantic group: a labelled region is `Section`.

- **Owns:** flex direction, the main-axis gap and the cross-axis alignment of its children.
- **Does not own:** the children's own layout, the parent's size, or the semantic grouping of
  its content.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `direction` | `string`: `column`, `row` | `column` | Main axis | Emits an unstyled `tstk-<value>` |
| `gap` | `string`: `none`, `sm`, `md`, `lg` | `md` | Token spacing between children (0, space-1, space-2, space-4) | Emits an unstyled `tstk-gap-<value>` |
| `align` | `string`: `start`, `center`, `stretch` | `stretch` | Cross-axis alignment | Emits an unstyled `tstk-align-<value>` |
| `children` | `Children` | required | The stacked children | Compile error when missing |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The root MUST be a flex container in `direction` with `gap` and `align` from the props. | One layout primitive for both axes. |
| FR2 | The Stack MUST keep its natural height in a definite-height column (`flex-shrink: 0`); a parent's squeeze stops at the stack, not at a shrinkable child such as Heading (ADR-136). | A heading collapsed to zero in the Settings page before the host-box rule. |
| FR3 | The `Stack` component host MUST be `display: contents` so the stack root is the parent's flex item; `layout.css` restates the type selector so the sheet reads standalone. | A boxed host would size to content and hide the stack's stretch/grow. |
| FR4 | The look MUST use theme tokens only. | Every density and theme restyles the gaps. |
| AV1 | A theme may change the gap token values; it may not change the class names or defaults. | Layout contract stays stable. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tstk`, `tstk-column|row`, `tstk-gap-*`, `tstk-align-*` | `base` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A Stack has no role and is not focusable. | 1.3.1 |
| AR2 | It adds no accessibility nodes; children keep their own roles and order. | 1.3.1, 1.3.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tstk` | target | Shared flex root. |
| `tstk-column`, `tstk-row` | target | Main axis. |
| `tstk-gap-none`, `tstk-gap-sm`, `tstk-gap-md`, `tstk-gap-lg` | target | Token gap. |
| `tstk-align-start`, `tstk-align-center`, `tstk-align-stretch` | target | Cross-axis alignment. |
| `Stack` (type selector) | target | The component host rule (`display: contents`). |

- **Attributes:** none.
- **Variables:** none.
- **Theme keys:** `base`, `direction:column`, `direction:row`, `gap:none|sm|md|lg`,
  `align:start|center|stretch`.
- **Tokens read:** `--space-1`, `--space-2`, `--space-4`.

## 7. Relationships

- **Composes:** nothing; one `View` around the children slot.
- **Hooks:** none.
- **Families:** Layout. Used by the Settings starter, the foundations gallery page and the notes
  sample; `Spacer` fills its free space and `Divider` separates its sections.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR4 | `gallery_foundations_runtime` (row/column, gaps sm/md/lg, align center/start) and `library_controls_style` | variants | Missing or wrong class |
| FR1, FR2, FR3 | `gallery_settings_runtime` (seven Stacks on the page) and `tests/golden/gallery/settings_*.png` | column, row, footer | Collapsed heading or unpushed button |
| Props, defaults | `library_stage1` (lowering, validation, generation) | rest | Wrong default or prop type |
| AR1, AR2 | `gallery_foundations_runtime` (no Stack focusable) and Chrome twin `tools/parity/foundations.html` | rest | Added role or focus |

## 9. Current state

Complete in `packages/tessera-ui/Stack.tsx` and `layout.css`. The stack does not scroll and has no
`justify` prop; the scroll container is `ScrollableArea` (#1407). Chrome twins:
`tools/parity/foundations.html` includes a Stack row with `Spacer` (#1083); the Settings footer row
is covered by `gallery_settings_runtime` and the `settings_*` goldens.

## 10. Decisions and open questions

- **DEC1:** Closed string unions for `direction`, `gap` and `align` instead of CSS length values:
  token gaps keep density and text scale consistent and avoid inline style expressions.
- **DEC2:** No `justify` prop in V1: the main-axis distribution in the library pages is `Stack`
  default plus `Spacer` or `Stack direction="row"` with the button; a row with `Spacer` covers
  the Settings footer.
