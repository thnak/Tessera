# LinkProvider

**Built**, in `packages/tessera-ui/Link.tsx` beside [Link](../../design/component-catalogue/utility.md). A provider that lets an app route every Link through its own navigation (a router call, a deep link, an external-browser policy) without passing a handler to each link. It uses a static context that carries a declared handler (issue #1612); the href reaches the caller as a string callback payload (#1091).

```text
---
component: LinkProvider
family: Utility
tier: 0
status: partial (a Link made by a list template does not get the handler; no `external` policy; BreadcrumbItem does not read it)
implementation: partial (packages/tessera-ui/Link.tsx)
verified_by: [gallery_choices_runtime]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `onNavigate`, `children` (and `href` on Link) | section 3 |
| Behavior | Descendant Links resolve their action through the provider | FR1 to FR4 |
| Accessibility | None added; Link keeps its role | AR1 |
| Theming | No parts | section 6 |
| Compatibility | A Link with its own `onFollow` keeps precedence | ORD1 |

## 2. Intent and ownership

Apps with a router want one place to decide how a link navigates. React does this with a context holding a component or function.

- **Owns:** the app-wide navigation policy value.
- **Lives in:** `Link.tsx`: a static context reaches only the module that declares it, so `import { Link, LinkProvider } from "tessera-ui/Link"`.
- **Does not own:** the Link look, or the router (`router-shim`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `onNavigate` | `(href: string) => void` | none | Handler for a followed link | n/a |
| `href` (on `Link`) | string | `""` | The target a Link without `onFollow` hands to the provider | `""` calls nothing |
| `children` | nodes | empty | The scoped subtree | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A Link under the provider with no `onFollow` of its own MUST call `onNavigate` with its target. | One policy for many links. |
| FR2 | Outside any provider a Link without `onFollow` MUST do nothing; with one it behaves as before. | Adding the provider is non-breaking. |
| FR3 | The provider value MUST be a pure expression of its props. | ADR-066 item 5: static contexts only. |
| FR4 | A disabled Link MUST call neither. | Disabled contract. |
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
| FR1, FR2, ORD1 | `gallery_choices_runtime` (`test_link_provider`: pointer and Enter, a Link inside another component, own `onFollow`, outside a provider) | the wrong target, or a call that should not happen |
| FR1 for a list-made Link | Evidence gap: fails today (section 9) | a silent no-op |
| FR3, FR4, AR1 | Evidence gap: no probe beyond lowering | n/a |

## 9. Current state

Built. `Link` takes `href` and an optional `onFollow`; `LinkProvider` provides `onNavigate` to every Link
under it, also through other components. Three gaps:

- **A `Link` made by a `.map` under the provider does nothing.** The generated code hands the handler to
  the component instances written in the markup only, never to the instances of a list template (an
  engine bug, not a library choice). Until it is fixed, give such a Link its own `onFollow`.

- **`external` (`system` or `inapp`) is not a prop.** TSX has no action that opens a URL in the
  system browser, so the component cannot act on the choice; `onNavigate` receives every href and
  the app decides.
- **`BreadcrumbItem` does not read the provider.** A component reads a context only when its own
  module declares it (a `useContext` of an imported context is `TESSERA_REACT_CONTEXT_FORM`), and
  `BreadcrumbItem` has its own module. Pass `onFollow` to it.

## 10. Decisions and open questions

- **DEC1:** keep Link's own `onFollow` authoritative.
- **DEC2:** the provider lives in `Link.tsx` until a context can be imported.
- **Open:** whether the engine adds a `navigate` service instead of a context handler.
