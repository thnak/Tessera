# InternationalizationProvider

**Partial: runtime scope landed.** The provider boundary that scopes a locale, text direction and message catalog to a subtree. The engine runtime ([i18n-v1.md](../i18n-v1.md) section 8.1, `LocaleScopeRuntime`) scopes one scene subtree and resolves it through the locale table; the TSX provider component that configures it from its props is not lowered yet.

```text
---
component: InternationalizationProvider
family: Utility
tier: 0
status: draft
implementation: partial (runtime scope: include/tessera/appfw/i18n_scope.hpp, src/appfw/i18n_scope*.cpp, i18n_format.cpp; provider TSX component not built)
verified_by: [appfw_i18n]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `locale`, `direction`, `children` | section 3 |
| Behavior | Descendants format and lay out for the locale | FR1 to FR3 |
| Accessibility | Sets the language and direction of the subtree | AR1 |
| Theming | No parts | section 6 |
| Compatibility | Absent provider means the app locale | FR3 |

## 2. Intent and ownership

Mixed-locale UI (a preview in another language, a per-window override) needs a scope below the app default. The provider is only the scope; negotiation and catalogs are the runtime.

- **Owns:** the subtree locale and direction value.
- **Does not own:** locale negotiation, catalogs, number/date formatting, bidi shaping ([i18n-v1.md](../i18n-v1.md), [text.md](../../design/text.md)).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `locale` | BCP-47 string | app locale | The subtree locale | Unsupported falls back with a diagnostic (i18n-v1.md section 1) |
| `direction` | `auto`, `ltr`, `rtl` | `auto` | Layout direction; `auto` follows the locale | Unknown acts as `auto` |
| `children` | nodes | empty | The scoped subtree | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A subtree under the provider MUST format and resolve messages with its locale. | The scope is the point. |
| FR2 | `direction` MUST flip the subtree's inline axis (`start`/`end` follow it). | RTL parity. |
| FR3 | Without a provider, the app locale MUST apply. | Non-breaking. |
| FR4 | The provider MUST NOT restart the app or the window. | i18n-v1.md section 1: a locale change reflows. |

| State | Carried by | Painted by |
|---|---|---|
| none | no visual state | none |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The subtree exposes its language and direction to assistive technology. | 3.1.1, 3.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Provider boundary | none (intentional) | no box is painted |

- **Attributes:** `lang` and `dir` on the subtree root once supported.
- **Variables:** none.
- **Theme keys:** none.
- **Tokens read:** none.

## 7. Relationships

- **Hooks:** `useContext` (static) over the i18n service. **Families:** Utility.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR3, FR4 | `appfw_i18n` (`appfw_i18n_scope_tests.cpp`, `appfw_i18n_scope_format_tests.cpp`) | de over en, nested ar, app locale switch | Wrong subtree locale, stale format or dirty set |
| FR2 | `appfw_i18n` (`appfw_i18n_scope_tests.cpp`: direction inline + computed style) | ltr, rtl, explicit override, clear | Subtree keeps the old direction |
| Provider TSX binding | Evidence gap: `InternationalizationProvider.tsx` not lowered (issue #1613) | n/a | n/a |
| AR1 | Evidence gap: a11y tree has no lang/dir fields yet | n/a | n/a |

## 9. Current state

Runtime scope implemented (`LocaleScopeRuntime`, issue #1613): a scope set on a scene node root shadows enclosing scopes for descendants, resolves through `LocaleTable` with bounded fallback diagnostics, applies the resolved `direction` inline on the scope root, and marks dependent nodes dirty with a classifier or the conservative mask. Formatting paths (`text`, `format`, `format_number`, `format_date_time`) read the resolved subtree locale. Missing: the TSX provider/lowering that sets the scope from `locale`/`direction` props, and the accessibility `lang`/`dir` exposure (AR1).

## 10. Decisions and open questions

- **DEC1:** specify the contract now; implement after the runtime so the provider is a thin scope.
- **DEC2:** the runtime scope is keyed by scene node (a subtree root), not a global window value; an empty `locale` inherits the enclosing scope and `auto` direction follows the resolved locale, including an inherited explicit direction. The provider TSX will map props onto this seam without changing the resolution rules.
