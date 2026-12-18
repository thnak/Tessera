# Card

The tier-1 bordered surface of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It groups related content on a raised
surface.

```text
component: Card
family: Container
tier: 1
status: current
implementation: complete, packages/tessera-ui/Card.tsx, card.css
verified_by: [gallery_display_runtime, library_controls_style, library_stage1, tests/golden/gallery/display_*.png, tests/golden/gallery/settings_*.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `title`, `variant`, `children` | section 3 |
| Behavior | Draws an optional title line above the children body | FR1 to FR3 |
| Accessibility | No role; not focusable; a clickable card is `ClickableCard` | AR1, AR2 |
| Theming | Classes `tcard` (raised base), `tcard-flat`, `tcard-title`, `tcard-body` | section 6, FR4 |

## 2. Intent and ownership

A Card is a layout surface: padding, border, radius and a raised (or flat) fill, with an optional
title text. It does not group semantics and it does not take clicks; the Settings starter's outer
`Card` is the whole screen.

- **Owns:** the surface look and the title/body arrangement.
- **Does not own:** interaction (wrap content in `Button`/`Link` or use `ClickableCard`), section
  semantics (`Section`), or the content layout (`Stack`).
- **Does not own:** children spacing; the caller places a `Stack` in the body.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `title` | `string` | `""` | Optional title line above the children; empty draws none | n/a |
| `variant` | `string`: `raised` or `flat` | `raised` | Raised fill and border, or border on the page surface | Emits an unstyled `tcard-<value>` |
| `children` | `Children` | required | The card body | Compile error when missing |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A non-empty `title` MUST draw one text line in the `tcard-title` part before the body; an empty title MUST draw no title node. | No empty heading space. |
| FR2 | The children MUST sit in one `tcard-body` column. | The caller's Stack owns the internal spacing. |
| FR3 | The card MUST keep its natural height (`flex-shrink: 0`) and not absorb a parent squeeze (ADR-136). | A page taller than its window crops or scrolls, not collapses. |
| FR4 | The look MUST use theme tokens only. | Every theme restyles the surface. |
| AV1 | A theme may change the radius, padding, border and fill; it may not remove the title/body order. | Structure stays portable. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tcard` (raised) or `tcard` + `tcard-flat` | `base`, `variant:flat` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A Card has no role and is not focusable. | 1.3.1 |
| AR2 | A Card that is itself actionable is `ClickableCard`, or a `Button`/`Link` wrapping its content. | 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tcard` | target | The surface host. |
| `tcard-flat` | target | The flat fill; `tcard-raised` is the base `tcard` look. |
| `tcard-title` | target | The optional title text. |
| `tcard-body` | target | The children column. |

- **Attributes:** none.
- **Variables:** none.
- **Theme keys:** `base`, `variant:flat`.
- **Tokens read:** `--space-4`, `--space-2`, `--border-width`, `--border`, `--radius-lg`,
  `--font-sans`, `--font-size-body`, `--line-height-body`, `--font-size-title`,
  `--line-height-title`, `--on-surface`, `--surface-raised`, `--surface`.

## 7. Relationships

- **Composes:** the intrinsic `Text` for an optional title, and a `View` body.
- **Hooks:** none.
- **Families:** Container. `ClickableCard` is the interactive sibling; `Section` is the semantic
  region.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, FR4 | `gallery_display_runtime` (raised and flat Cards, titled and untitled) and `library_controls_style` | rest | Wrong class or title count |
| FR1 | `library_stage1` (title conditional lowers, props and defaults) | titled, untitled | Title node always present or missing |
| AR1, AR2 | `gallery_display_runtime` (no Card is focusable) | rest | Focusable card |
| FR3, AV1 | `tests/golden/gallery/display_*.png` and `settings_*.png` | themes, RTL, compact, scale | Surface collapse or drift |

## 9. Current state

Complete in `packages/tessera-ui/Card.tsx` and `card.css`. The display gallery page shows raised,
flat and titled Cards; the Settings starter uses a single outer Card (no title). Not built:
interactive props on Card itself (compose `ClickableCard`), and a free slots API for header/footer
(one Children slot per component in V1).

## 10. Decisions and open questions

- **DEC1:** `title` as a string instead of a second slot, because a card has one Children slot in
  the JSX subset and the common title is one text run.
- **DEC2:** No role: layout surfaces stay out of the accessibility tree unless the caller gives
  them semantics (a labelled `Section`).
