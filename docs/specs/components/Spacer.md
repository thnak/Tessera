# Spacer

The tier-1 flexible space of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3 (beyond the Astryx catalogue), written against the [template](_template.md). It takes the
free space of its parent `Stack`, so the siblings after it sit at the far end.

```text
component: Spacer
family: Layout
tier: 1
status: current
implementation: complete, packages/tessera-ui/Spacer.tsx, layout.css
verified_by: [gallery_settings_runtime, library_controls_style, library_stage1, tests/golden/gallery/settings_*.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | none | section 3 |
| Behavior | Fills the free space on the main axis of its flex parent | FR1, FR2 |
| Accessibility | Role `presentation`; not focusable; no children | AR1, AR2 |
| Theming | Class `tspc`; the `Spacer` host selector keeps the host out of layout | section 6, FR2 |

## 2. Intent and ownership

A Spacer is the one-element answer to "push this sibling to the other end of the row". The
Settings footer uses it between the save note and the Save button. It is not a gap: use
`Stack`'s `gap` for spacing between siblings, and a sized `View` for a fixed blank area.

- **Owns:** growing along its flex parent's main axis.
- **Does not own:** the parent's direction or width (`Stack` or the caller), or any paint (it is
  invisible).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| (props) | none | n/a | The component takes no props and no children | Compile error |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The component MUST render an empty `presentation` box with class `tspc` and `flex-grow: 1`. | Absorbs the free space. |
| FR2 | The `Spacer` component host MUST be `display: contents` so the grow lands on the flex item (ADR-136); `layout.css` restates the type selector so the sheet reads standalone. | A boxed host sized to its content would swallow the grow (issue #1083). |
| FR3 | The look MUST use token-free layout only. | There is nothing to theme. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tspc` | nothing (no paint) |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The box carries role `presentation` and is skipped from the accessibility tree. | 1.3.1, 4.1.2 |
| AR2 | The component is not focusable and has no children. | 2.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tspc` | target | The grown flex item. |
| `Spacer` (type selector) | target | The component host rule (`display: contents`). |

- **Attributes:** `role="presentation"`.
- **Variables:** none.
- **Theme keys:** none.
- **Tokens read:** none.

## 7. Relationships

- **Composes:** nothing; one empty `View`.
- **Hooks:** none.
- **Families:** Layout. Sits in a `Stack` or a `Stack direction="row"`; the Settings footer row is
  the reference use (`samples/settings/SettingsPage.tsx`).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, AR1, AR2 | `gallery_settings_runtime` (one `tspc` box in the footer row, role presentation) | rest | Missing box or role |
| FR2 | `library_controls_style` (`layout.css` has the `Spacer,` host selector and `tspc`) and `library_stage1` | rest | Missing selector |
| FR3 | `tests/golden/gallery/settings_{light,dark,high_contrast,compact,scale_150,rtl}.png` | themes, densities, RTL | Save button not pushed to the end |

## 9. Current state

Complete in `packages/tessera-ui/Spacer.tsx` and `layout.css`. There is no standalone gallery
page because there are no variants; the Settings footer row and the foundations page's Spacer row
(#1083) are the gallery evidence (goldens), with the runtime check. The Chrome twin
`tools/parity/foundations.html` includes it since #1083.

## 10. Decisions and open questions

- **DEC1:** A component of its own rather than a `Stack` prop, so the gap between visible siblings
  stays token spacing and a filler can sit between them.
- **DEC2:** The library component keeps the intrinsic `<Spacer>` name; an importing TSX file gets
  the library component through the ordinary import resolution, while the intrinsic remains
  available to files that do not import it.
