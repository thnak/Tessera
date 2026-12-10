# InternationalizationProvider

**Blocked: i18n runtime.** The provider boundary that scopes a locale, text direction and message catalog to a subtree. The runtime it would configure is specified in [i18n-v1.md](../i18n-v1.md) (proposed, ADR-030, Big Step F) and is not implemented.

```text
---
component: InternationalizationProvider
family: Utility
tier: 0
status: draft
implementation: none (blocked on the i18n runtime of i18n-v1.md: locale negotiation, catalogs, formatting, bidi; no issue number found)
verified_by: [none]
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
| FR1 to FR4, AR1 | Evidence gap: not implemented (blocked) | n/a | n/a |

## 9. Current state

Not built. **Missing capability:** the i18n runtime (i18n-v1.md is "proposed"; `docs/specs/store-i18n-shims-v1.md` covers only shims) and a per-subtree locale scope in the engine.

## 10. Decisions and open questions

- **DEC1:** specify the contract now; implement after the runtime so the provider is a thin scope.
