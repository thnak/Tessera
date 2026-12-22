# Blockquote

A quoted passage with a rule and an attribution, against the [template](_template.md); anatomy from the [component catalogue](../../design/component-catalogue/content.md) (Rule; Quotation; Attribution).

```text
component: Blockquote
family: Content
tier: 2
status: draft
implementation: complete (packages/tessera-ui/Blockquote.tsx, blockquote.css)
verified_by: [library_content]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `attribution`, Children (the quotation) | section 3 |
| Behavior | Rule, quotation, then the attribution line when given | FR1, FR2 |
| Accessibility | `group` named `label`; the rule is hidden | AR1, AR2 |
| Theming | Targets `rule`, `quote`, `attribution` | section 6 |

## 2. Intent and ownership

Quoted text needs a visual set-apart and a named source. The quotation is a Children slot so it can hold several paragraphs or inline `Code`.

- **Owns:** the rule, the spacing and the attribution line (prefixed with an em dash).
- **Does not own:** the quoted words (Children), citing a source link (use `Citation` in the attribution's neighbourhood), and quote marks (the owner writes them).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | "Quotation" | Accessible name of the group | Empty falls back to the default |
| `attribution` | text | "" | Who or what is quoted; empty hides the line | none |
| children | nodes | none | The quotation | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The rule MUST sit on the inline-start side and span the full height of the body. | Reads as a quote at a glance; mirrors in RTL. |
| FR2 | The attribution MUST draw only when non-empty, prefixed with "— ". | No dangling dash. |
| AV1 | A theme may restyle the rule and the quote text (italic, size). | Look only. |
| PR1 | Static; no per-frame work. | Cheap in long documents. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tbq` | all parts |

No precedence rules.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a `group` named `label`; the quotation then the attribution read in order. | 1.3.1 |
| AR2 | The rule MUST be `aria-hidden`; the attribution MUST be text. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Rule | target | `tbq-rule`; `::part(rule)`. |
| Quotation | target | `tbq-quote` over the Children. |
| Attribution | target | `tbq-attribution`. |

- **Attributes:** none beyond ARIA.
- **Variables:** none yet (tokens only).
- **Theme keys:** `base`.
- **Tokens read:** `--space-1`, `--space-2`, `--space-3`, `--border`, `--radius-sm`, `--on-surface`, `--on-surface-muted`, font tokens.

## 7. Relationships

Composes `View` and `Text`; Children slot. No hooks. Family: Content; `Markdown` renders its blockquote part with the same look.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR2, AR1 | `library_content` | with and without attribution | Dangling dash, wrong role |
| FR1, AV1, PR1, AR2 | Evidence gap: no layout or golden test | all | Rule not full height |

## 9. Current state

Implemented. Shown on the gallery Content page (goldens `content_light` and `content_dark`). Gap: no headless test.

## 10. Decisions and open questions

- **DEC1:** The em dash is part of the component so every attribution looks the same.
- **Open:** a `role="blockquote"`-style role if the accessibility tree adds one; `group` is used until then.
