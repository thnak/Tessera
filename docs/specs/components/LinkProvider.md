# LinkProvider

**Blocked: callback-valued context.** A provider that lets an app route every [Link](../../design/component-catalogue/utility.md) through its own navigation (a router call, a deep link, an external-browser policy) without passing a handler to each link.

```text
---
component: LinkProvider
family: Utility
tier: 0
status: draft
implementation: none (blocked: a static context cannot carry a handler, and `Link` does not read a context)
verified_by: [none]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `onNavigate`, `external`, `children` | section 3 |
| Behavior | Descendant Links resolve their action through the provider | FR1 to FR3 |
| Accessibility | None added; Link keeps its role | AR1 |
| Theming | No parts | section 6 |
| Compatibility | A Link with its own `onFollow` keeps precedence | ORD1 |

## 2. Intent and ownership

Apps with a router want one place to decide how a link navigates. React does this with a context holding a component or function.

- **Owns:** the app-wide navigation policy value.
- **Does not own:** the Link look, or the router (`router-shim`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `onNavigate` | `(href: string) => void` | none | Handler for a followed link | n/a |
| `external` | `system`, `inapp` | `system` | Where external hrefs open | Unknown acts as `system` |
| `children` | nodes | empty | The scoped subtree | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Link under the provider with no `onFollow` of its own MUST call `onNavigate` with its target. | One policy for many links. |
| FR2 | Outside any provider a Link MUST behave as today. | Adding the provider is non-breaking. |
| FR3 | The provider value MUST be a pure expression of its props. | ADR-066 item 5: static contexts only. |
| ORD1 | A Link's own `onFollow` wins over the provider. | The nearest, most specific handler decides. |

| State | Carried by | Painted by |
|---|---|---|
| none | no visual state | none |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | No role or name is added; a followed link announces as before. | 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Provider boundary | none (intentional) | no box is painted |

- **Attributes:** none.
- **Variables:** none.
- **Theme keys:** none.
- **Tokens read:** none.

## 7. Relationships

- **Hooks:** `useContext` (static, ADR-066 item 5). **Families:** Utility; consumed by Link and Breadcrumb.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, ORD1, AR1 | Evidence gap: not implemented (blocked) | n/a | n/a |

## 9. Current state

Not built. **Missing capability:** a `createContext` whose value is a handler (static contexts carry data records, ADR-066 item 5, `TESSERA_REACT_CONTEXT_DYNAMIC` for anything not resolvable at compile time), plus `Link` reading it. Interim: pass `onFollow` per Link, or route through the `router-shim`.

## 10. Decisions and open questions

- **DEC1:** keep Link's own `onFollow` authoritative.
- **Open:** whether the engine adds a `navigate` service instead of a context handler.
