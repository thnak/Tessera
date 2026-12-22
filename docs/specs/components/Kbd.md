# Kbd

The tier-1 keyboard-key primitive of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md)
item 3, written against the [template](_template.md). It draws the small key cap that names a
shortcut in help text: "Press **Ctrl** then **S**".

```text
component: Kbd
family: Content
tier: 1
status: draft
implementation: complete (packages/tessera-ui/Kbd.tsx, kbd.css)
verified_by: [library_kbd_code]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label` | section 3 |
| Behavior | Draws one key cap with the label in the mono face on a sunken surface | FR1 to FR3 |
| Accessibility | Inline text, no role, not focusable; the sentence reads the key | AR1, AR2 |
| Theming | One target (`cap`); colours are theme tokens | section 6 |
| Compatibility | The mono face and the 20 px floor are contract | AV1 |

## 2. Intent and ownership

A Kbd names a physical key or chord in help text and empty states. It is not a Button (it does not
activate anything), not a Code span (the inline code primitive) and not the shortcut registry (the
`useHotkeys` hook owns behavior; Kbd is the label).

- **Owns:** the cap's box (at least 20 × 20 px), the mono face, the surface and the border.
- **Does not own:** the shortcut it names (the caller's handler and `useHotkeys`), the sentence
  around it, or the focus (a Kbd never takes it).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | The key or chord text ("Ctrl", "S", "⇧Tab") | Compile error when missing |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The cap MUST draw its `label` in the mono face on the sunken surface with a 1 px border. | The mono face and the border are what make it read as a key, not a word. |
| FR2 | The cap MUST NOT wrap: a chord is one line, and a narrow column scrolls rather than folding a key. | A folded "Ct\nrl" is unreadable. |
| FR3 | The cap MUST be at least 20 × 20 px and MUST grow to fit a longer chord. | A one-character key and "Cmd+Shift+P" are the same primitive. |
| AV1 | A theme may change the surface, the border and the radius; it may not drop the mono face or the 20 px floor. | The look is themeable; the "this is a key" signal is not. |
| PR1 | A Kbd MUST allocate one box and one text run, nothing per frame. | Help text may carry many caps. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tkbd` | `cap` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A Kbd is inline text with no role and no tab stop; a screen reader reads the label in document order. | 1.3.1 |
| AR2 | The label MUST be the key's spoken name ("Enter", "Escape", "Ctrl"); a symbol-only chord needs the caller's surrounding text to say what it does. | 1.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `cap` | target | The box (`tkbd`); carries the border and the surface. |
| `key` | target | The mono text run (`tkbd-key`). |

- **Attributes:** none; the cap is decorative text.
- **Variables:** `--kbd-min-size` (default `20px`).
- **Theme keys:** `base` only.
- **Tokens read:** `--font-mono`, `--surface-sunken`, `--border`, `--on-surface-muted`,
  `--radius-sm`, `--space-1`.

## 7. Relationships

- **Composes:** nothing; a two-element leaf.
- **Hooks:** none. A shortcut's behavior is `useHotkeys`; Kbd is only its label.
- **Families:** Content. Sits beside Code and the text primitives.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 | `library_kbd_code` (the cap rule and the mono face) | rest | Sans-serif cap, no border |
| FR2, FR3 | Evidence gap: no layout test | long chord | Wrapped or clipped key |
| AV1 | Evidence gap: no golden per theme | all | Unreadable in one theme |
| PR1 | Evidence gap: no allocation probe | rest | Per-frame allocation |
| AR1, AR2 | Evidence gap: no accessibility snapshot test | all | Wrong role, focusable cap |

## 9. Current state

`packages/tessera-ui/Kbd.tsx` and `kbd.css` implement the cap. `library_kbd_code` lowers both this
and `Code`, assigns identity, validates, generates, and checks the cap rule and the mono face.

Shown on the gallery Content page (goldens `content_light` and `content_dark`). Gaps: no layout test for a long chord, or accessibility snapshot. A
symbol-only key (⇧, ⌘) relies on the caller's text, which is AR2 by design.

## 10. Decisions and open questions

- **DEC1:** A `label` prop, not children: a Kbd is one text run, and the JSX subset gives `<Text>`
  one run, so a `label` is the honest shape.
- **DEC2:** The cap is a `View` wrapping a `Text`, so a theme can style the box and the text apart.
- **Open:** whether a `<Kbd>` chord should be one cap or the caller's several caps joined by a "+"
  text node; the component stays one cap today.
