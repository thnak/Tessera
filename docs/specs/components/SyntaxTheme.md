# SyntaxTheme

A nested theme scope for code colours; the catalogue lists it with no named parts. Mechanism: [theme-scoping.md](../../design/theme-scoping.md).

```text
---
component: SyntaxTheme
family: Utility
tier: 0
status: draft
implementation: partial (packages/tessera-ui/SyntaxTheme.tsx, syntax-theme.css); V1 ships no syntax highlighter, so nothing reads the variables yet
verified_by: [library_layout_utility]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `scheme`, `children` | section 3 |
| Behavior | Defines the `--syntax-*` variables for the subtree | FR1, FR2 |
| Accessibility | None; colours only | AR1 |
| Theming | One target and nine variables | section 6 |
| Compatibility | New token roles are additive | AV1 |

## 2. Intent and ownership

A highlighted code block can be dark inside a light page by wrapping it in a scope. The roles are the contract a future highlighter reads.

- **Owns:** the `--syntax-*` variables and the scope box.
- **Does not own:** tokenizing code or drawing a code block (not in V1, see [Code](Code.md)).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `scheme` | `auto`, `light`, `dark` | `auto` | Palette choice | Unknown defines nothing (inherits) |
| `children` | nodes | empty | The scoped subtree | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Every scheme MUST define all nine variables. | A highlighter must not need fallbacks. |
| FR2 | `light` and `dark` MUST include their own `--syntax-surface`. | Text colours are only valid against their surface. |
| AV1 | A theme may retune values; the role names are fixed. | Consumers rely on them. |

| State | Carried by | Painted by |
|---|---|---|
| scheme | class `tsyn-<scheme>` | `scope` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | Each text role keeps 4.5:1 on its surface; colour is never the only token signal. | 1.4.3, 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `scope` | target | `tsyn` box (`tsyn-<scheme>` sets the variables) |

- **Attributes:** none.
- **Variables:** `--syntax-surface`, `-text`, `-keyword`, `-string`, `-number`, `-comment`, `-function`, `-type`, `-punctuation`.
- **Theme keys:** `base`, `variant:light`, `variant:dark`.
- **Tokens read:** `auto`: accent, success, warning, surface and on-surface tokens.

## 7. Relationships

- **Composes:** nothing. **Families:** Utility. A future CodeBlock reads the variables.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 | `library_layout_utility` (lowers; sheet defines the schemes) | all schemes | Missing variable |
| AV1 | Evidence gap: no contrast check | dark, light | Low contrast |

## 9. Current state

The scope exists. Gap: no highlighter reads it; contrast is unchecked.

## 10. Decisions and open questions

- **DEC1:** palettes are literal in the scope because a code palette must not shift with the page accent.
