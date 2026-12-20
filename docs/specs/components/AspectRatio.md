# AspectRatio

The tier-1 layout primitive of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It is a box that keeps one width-to-height
ratio, so a media box or a card does not jump as its content settles.

```text
component: AspectRatio
family: Layout
tier: 1
status: draft
implementation: complete (packages/tessera-ui/AspectRatio.tsx, aspect-ratio.css)
verified_by: [library_label_aspect]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `ratio`, `children` | section 3 |
| Behavior | The box keeps `width / height == ratio`; content rides a `content` part | FR1 to FR3 |
| Accessibility | No role of its own; children keep theirs | AR1 |
| Theming | Two targets (`box`, `content`); one inline `aspect-ratio` style | section 6 |
| Compatibility | The ratio is unitless; a zero or negative ratio is invalid | AV1 |

## 2. Intent and ownership

An AspectRatio reserves space in a fixed proportion: a 16:9 video poster, a 1:1 avatar tile, a 4:3
photo. It uses the engine's `aspect-ratio` style (layout maps it, `docs/design/layout.md`) so the
proportion is a layout constraint, not a measured width.

- **Owns:** the ratio, the box, and the content column that holds the callers' children.
- **Does not own:** how the content fits (an Image or a Video sets its own `object-fit`), the
  width (the parent's layout decides it), or any role.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `ratio` | `float`, unitless | `1` | width / height (16:9 is `1.7778`) | Non-positive draws nothing and warns |
| `children` | nodes | empty | The content the box frames | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The box MUST set the engine `aspect-ratio` style from `ratio`, so height follows the layout width. | A measured height would not reflow on resize. |
| FR2 | The box MUST NOT grow on its own (`flexGrow: 0`): a sibling decides the width, the ratio decides the height. | A ratio box that also grows fights its row. |
| FR3 | The content MUST ride a `content` part that fills the box (`flex-grow: 1`) and clips (`overflow: hidden`), so an oversized child does not escape the ratio. | The box is a frame; content stays inside it. |
| AV1 | A theme may add a surface and a radius to the box; it may not change how the ratio is computed. | The proportion is the contract; the chrome is not. |
| PR1 | The component MUST allocate one box and one content column, nothing per frame. | A grid of tiles is a common case. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tar` | `box` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The box has no role and no tab stop; its children keep their own semantics. | 1.3.1 |
| AR2 | A decorative poster inside the box is the caller's `aria-hidden` image; the box never implies a meaning. | 1.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `box` | target | The ratio box (`tar`). |
| `content` | target | The inner column (`tar-content`) that clips and fills. |

- **Attributes:** none.
- **Variables:** none yet (the ratio is a prop, not a token).
- **Theme keys:** `base` only.
- **Tokens read:** none; the component reads the engine's layout, not a colour token.

## 7. Relationships

- **Composes:** nothing; a two-element layout wrapper.
- **Hooks:** none.
- **Families:** Layout. Used for media tiles (with Image), cards and posters.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_label_aspect` (the root carries `aspect-ratio`) | rest | No ratio style |
| FR2, FR3 | Evidence gap: no layout test | rest, oversized child | Grows, or child escapes |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: no allocation probe | rest | Per-frame allocation |
| AR1, AR2 | Evidence gap: no accessibility snapshot test | all | Added role |

## 9. Current state

`packages/tessera-ui/AspectRatio.tsx` and `aspect-ratio.css` implement the box. `library_label_aspect`
lowers both this and `Label`, assigns identity, validates, generates, and checks that the root
carries the `aspect-ratio` style and that the sheet styles the box.

Gaps: no layout test proving the height follows a resize and the content clips, no theme golden, no
accessibility snapshot. A ratio of 0 or less is not yet validated with a diagnostic.

## 10. Decisions and open questions

- **DEC1:** The ratio is the engine's `aspect-ratio` style, not a measured width, so a resize
  reflows without the component measuring anything.
- **DEC2:** The box does not grow on its own: a ratio box that also grows fights its row, so
  `flexGrow: 0` is pinned.
- **Open:** whether to add a `ratio="16/9"` string spelling beside the float, for parity with CSS.
