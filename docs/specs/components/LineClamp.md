# LineClamp

A text block clamped to N lines with an ellipsis. It is a `lab` entry of the [Layout catalogue](../../design/component-catalogue/layout.md) with no named parts upstream, so this spec supplies them.

```text
---
component: LineClamp
family: Layout
tier: 1
status: draft
implementation: complete (packages/tessera-ui/LineClamp.tsx, line-clamp.css)
verified_by: [library_layout_utility]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `text`, `lines` | section 3 |
| Behavior | Layout keeps N lines; paint ends the last with an ellipsis | FR1, FR2 |
| Accessibility | The full text stays readable | AR1 |
| Theming | One target (`text`) | section 6 |
| Compatibility | `lines` 1 to 6 today; more is additive | AV1 |

## 2. Intent and ownership

Cards and lists need previews that cap their height. The engine already implements `line-clamp` (stylesheet-property-status-v1.md), so the component is a typed wrapper.

- **Owns:** the line cap and the text block.
- **Does not own:** the font (inherited tokens), or revealing the rest (a parent toggles `lines`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `text` | string | required | The text to clamp | n/a |
| `lines` | int, 1 to 6 | `3` | Maximum visible lines | Other values draw unclamped text |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The text MUST carry the `line-clamp` for `lines` through its class. | The engine applies it in layout and paint. |
| FR2 | The text MUST keep the whole string in the tree even when clipped. | Clamping is visual only. |
| AV1 | A theme may change font tokens; it may not change the clamp. | The cap is the contract. |
| PR1 | One Text node; no measurement in the component. | The engine measures. |

| State | Carried by | Painted by |
|---|---|---|
| rest | class `tlc-<lines>` | `text` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The text is not truncated in the accessibility tree. | 1.3.1 |
| AR2 | A caller that clamps important text SHOULD offer a way to read it all. | 1.4.4 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `text` | target | `tlc` Text, one class per line count |

- **Attributes:** none.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** `--font-sans`, `--font-size-body`, `--line-height-body`, `--on-surface`.

## 7. Relationships

- **Composes:** Text.
- **Hooks:** none.
- **Families:** Layout (lab).

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 | `library_layout_utility` (lowers; sheet has `tlc-1` to `tlc-6`) | rest | Missing class rule |
| AV1, PR1, AR2 | Evidence gap: no paint golden of the ellipsis | all | No ellipsis |

## 9. Current state

Implemented. Gap: no golden showing the ellipsis at each line count.

## 10. Decisions and open questions

- **DEC1:** a class per count, because `line-clamp` is a keyword-kind property and an inline numeric value is not guaranteed to lower.
- **Open:** a `Children` form (clamp rich content).
