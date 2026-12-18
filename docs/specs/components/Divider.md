# Divider

The tier-1 hairline rule of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is purely visual; the engine has no
`separator` role.

```text
component: Divider
family: Layout
tier: 1
status: current
implementation: complete, packages/tessera-ui/Divider.tsx, divider.css
verified_by: [gallery_display_runtime, gallery_foundations_runtime, library_controls_style, library_stage1, tests/golden/gallery/display_*.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `orientation` | section 3 |
| Behavior | Draws one border-width rule, horizontal by default | FR1, FR2 |
| Accessibility | Role `presentation`, `aria-hidden`; not focusable | AR1, AR2 |
| Theming | Classes `tdiv`, `tdiv-horizontal`, `tdiv-vertical`; tokens only | section 6, FR3 |

## 2. Intent and ownership

A Divider separates groups visually. It does not announce a group: meaningful grouping belongs in
a labelled container such as `Section`, not in the rule.

- **Owns:** its orientation class and the rule's look.
- **Does not own:** spacing around it (the parent Stack), grouping semantics (the caller or
  `Section`), or the border colour (the theme).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `orientation` | `string`: `horizontal` or `vertical` | `horizontal` | Rule direction and class suffix | Emits an unstyled `tdiv-<value>` |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A horizontal Divider MUST span its parent at one border width with the vertical spacing tokens above and below. | A rule reads as a section break. |
| FR2 | A vertical Divider MUST be one border width wide at the compact control height, with inline margins. | A rule between row items. |
| FR3 | The look MUST use theme tokens only. | Every theme restyles the rule. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tdiv` and `tdiv-horizontal` or `tdiv-vertical` | `base` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The node MUST be a `presentation` box with `aria-hidden="true"`, so it is absent from the accessibility tree. | 1.3.1, 4.1.2 |
| AR2 | The node is not focusable. | 2.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tdiv` | target | Shared rule box. |
| `tdiv-horizontal` | target | Full-width horizontal rule. |
| `tdiv-vertical` | target | Compact-height vertical rule. |

- **Attributes:** `role="presentation"`, `aria-hidden="true"`.
- **Variables:** none.
- **Theme keys:** `base`, `orientation:horizontal`, `orientation:vertical`.
- **Tokens read:** `--border`, `--border-width`, `--space-2`, `--control-height-compact`.

## 7. Relationships

- **Composes:** nothing; one `View` with no children.
- **Hooks:** none.
- **Families:** Layout. Used by the Settings starter and the foundations and display gallery pages.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `gallery_display_runtime` (one horizontal and one vertical Divider) | both orientations | Missing class or wrong count |
| AR1, AR2 | `gallery_display_runtime` and `gallery_foundations_runtime` (hidden presentation, not focusable) | rest | Present in the accessibility tree |
| FR3 | `library_controls_style` (`divider.css` compiles, tokens) and `library_stage1` (lowering) | rest | Missing rule or token |
| All | `tests/golden/gallery/display_{light,dark,high_contrast,rtl}.png` | themes, RTL | Visual drift |

## 9. Current state

Complete in `packages/tessera-ui/Divider.tsx` and `divider.css`. The engine has no `separator`
role, so the component is an aria-hidden presentation box; a future role would be a semantic
upgrade, not a visual change.

## 10. Decisions and open questions

- **DEC1:** An `orientation` string instead of a boolean, matching the catalogue name and the
  other library components' prop style.
- **DEC2:** Hidden from accessibility: an unlabelled rule adds nothing to a screen reader, and the
  engine has no `separator` role.
