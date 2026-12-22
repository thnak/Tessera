# Code

The tier-1 inline-code primitive of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It draws a short span of code inside prose:
"call **build()** first".

```text
component: Code
family: Content
tier: 1
status: draft
implementation: complete (packages/tessera-ui/Code.tsx, code.css)
verified_by: [library_kbd_code]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label` | section 3 |
| Behavior | Draws one inline code span in the mono face on the sunken surface | FR1 to FR3 |
| Accessibility | Inline text, no role, not focusable; the characters are read in order | AR1, AR2 |
| Theming | One target (`span`); colours are theme tokens | section 6 |
| Compatibility | The mono face is contract; a block variant is out of v1 | AV1 |

## 2. Intent and ownership

A Code span marks an identifier or a short expression in a sentence. It is not a code block (v1 has
none: no syntax highlighter), not a Kbd (a key cap) and not a monospace font family a caller sets
directly. It owns the inline look only.

- **Owns:** the inline box (padding, radius, surface) and the mono face.
- **Does not own:** syntax highlighting, line wrapping inside a block, or copy behavior — the
  caller's surrounding text and any `useClipboard` on its own element.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The code text | Compile error when missing |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The span MUST draw its `label` in the mono face on the sunken surface with the inner radius. | The mono face and the tint are the "this is code" signal. |
| FR2 | The span MUST NOT wrap its own text; a long identifier is one run. | A broken identifier misreads as two. |
| FR3 | The span MUST be an inline-level box with a small horizontal padding, so it sits inside a sentence without forcing a line break. | Code inside prose must not take a line. |
| AV1 | A theme may change the surface, the radius and the padding; it may not drop the mono face or add a border that breaks the line. | The signal is the face; the chrome is themeable. |
| PR1 | A Code span MUST allocate one box and one text run, nothing per frame. | Prose may carry many spans. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tcode` | `span` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A Code span is inline text with no role and no tab stop; a screen reader reads its characters in document order. | 1.3.1 |
| AR2 | The mono face is a visual signal only; the meaning MUST be carried by the text, not the styling. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `span` | target | The inline box (`tcode`). |
| `text` | target | The mono text run (`tcode-text`). |

- **Attributes:** none; the span is text.
- **Variables:** none yet.
- **Theme keys:** `base` only.
- **Tokens read:** `--font-mono`, `--surface-sunken`, `--on-surface`, `--radius-sm`, `--space-1`.

## 7. Relationships

- **Composes:** nothing; a two-element leaf.
- **Hooks:** none.
- **Families:** Content. Sits beside Kbd and the text primitives; a code block is out of v1.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_kbd_code` (the span rule and the mono face) | rest | Sans-serif span |
| FR2, FR3 | Evidence gap: no layout test | long identifier | Wraps or breaks the line |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: no allocation probe | rest | Per-frame allocation |
| AR1, AR2 | Evidence gap: no accessibility snapshot test | all | Wrong role, focusable span |

## 9. Current state

`packages/tessera-ui/Code.tsx` and `code.css` implement the inline span. `library_kbd_code` lowers
both this and `Kbd`, assigns identity, validates, generates, and checks the span rule and the mono
face.

Shown on the gallery Content page (goldens `content_light` and `content_dark`). Gaps: no layout test for a long identifier, or accessibility snapshot.
A code block (multi-line, highlighted) is out of v1 and not part of this component.

## 10. Decisions and open questions

- **DEC1:** A `label` prop, not children: `<Text>` takes one run in the JSX subset, and a Code span is
  one run, so a `label` is the honest shape.
- **DEC2:** No border, so the span does not break the line box of the prose it sits in.
- **Open:** whether a block form (`<Code block>`) belongs in the catalogue or is a separate
  highlighter component; it is out of v1 either way.

The block variant is now [CodeBlock](CodeBlock.md) (a separate component; Code stays inline).
