# Heading

The tier-1 section title of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It carries the document outline as real
heading semantics; a plain text run stays the intrinsic `<Text>`
([v1-widget-set](../../design/v1-widget-set.md) section 2, #1063).

```text
component: Heading
family: Content
tier: 1
status: current
implementation: complete, packages/tessera-ui/Heading.tsx, layout.css
verified_by: [gallery_foundations_runtime, library_controls_style, library_stage1, tests/golden/gallery/foundations_*.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `level`, `children` | section 3 |
| Behavior | Draws its children as a heading at `level` (default 2) | FR1, FR2 |
| Accessibility | Role `heading`, `aria-level`, name from its children | AR1, AR2 |
| Theming | Classes `thd`, `thd-1` to `thd-3`; theme tokens only | section 6, FR3 |
| Compatibility | Levels 1 to 3 are styled; a new level needs a theme rule | AV1 |

## 2. Intent and ownership

A Heading gives the page an outline a screen reader and the visual hierarchy can share. It is
not a styled paragraph: body text is the intrinsic `<Text>`, and section grouping with a region is
`Section` or the caller's container.

- **Owns:** its heading role, `aria-level`, and the three heading type scales.
- **Does not own:** the document's outline order (the caller), body copy (intrinsic `Text`), or a
  section's region semantics (`Section`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `level` | `int` (`1` page title, `2` section, `3` sub-section styled) | `2` | Written to `aria-level` and the `thd-<level>` class | Emitted as-is; a level without a rule is unstyled, still a heading at that level |
| `children` | `Children` | required | The heading text | Compile error when missing |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST render one `heading` node whose `aria-level` is `level` and whose children are the caller's content. | The outline is the component's job. |
| FR2 | `level` MUST default to `2` and select the class `thd-<level>`; levels 1, 2 and 3 are styled as the title, body and muted label roles. | Three scales cover the Settings screen and typical pages. |
| FR3 | The look MUST use theme tokens only. | Every theme and text scale restyles it. |
| AV1 | A theme may change the sizes, weight and colours of the three levels; it may not change the role or drop `aria-level`. | Semantics stay portable. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `thd` and `thd-<level>` | `base` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The node MUST be a `heading` with `aria-level` equal to `level`. | 1.3.1, 4.1.2 |
| AR2 | The accessible name comes from its children; the node is not focusable. | 4.1.2, 2.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `thd` | target | The host class shared by every level. |
| `thd-1`, `thd-2`, `thd-3` | target | The level scale (title, body, muted label). |

- **Attributes:** `role="heading"`, `aria-level="<level>"`.
- **Variables:** none.
- **Theme keys:** `base`, `level:1`, `level:2`, `level:3`.
- **Tokens read:** `--font-sans`, `--on-surface`, `--on-surface-muted`, `--font-size-title`,
  `--line-height-title`, `--font-size-body`, `--line-height-body`, `--font-size-label`,
  `--line-height-label`.

## 7. Relationships

- **Composes:** nothing; one `View` around the children slot.
- **Hooks:** none.
- **Families:** Content. The heading half of the catalogue's `Text` row; the body run is the
  intrinsic `<Text>`.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, AR1, AR2 | `gallery_foundations_runtime` (three Headings, levels `123`, none focusable) | rest | Wrong role, missing level or focusable |
| FR2, FR3 | `library_controls_style` (`layout.css` compiles, classes, tokens) and `library_stage1` (default and class) | rest | Missing class or token |
| AV1 | `tests/golden/gallery/foundations_{light,dark,high_contrast,rtl}.png`; Chrome twin `tools/parity/foundations.html` | themes, RTL | Visual drift |

## 9. Current state

Complete in `packages/tessera-ui/Heading.tsx` and `layout.css`, consumed by the Settings starter.
Levels outside 1 to 3 are emitted as written and unstyled; no truncation or wrapping policy is
added here. `Text` stays the intrinsic element by the decision in
[v1-widget-set](../../design/v1-widget-set.md) section 5.

## 10. Decisions and open questions

- **DEC1:** A numeric `level` prop, not an element per level: the JSX subset has no dynamic tag and
  the IR carries `aria-level` as a prop.
- **DEC2:** No library `Text`: a `Text` component would shadow the intrinsic `<Text>` in every TSX
  file, so body typography is the intrinsic plus the theme tokens.
