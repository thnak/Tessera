# Link

The inline text action. It looks like a hyperlink; the caller decides where it goes.

```text
---
component: Link
family: Action
tier: 1
status: current
implementation: complete, packages/tessera-ui/Link.tsx, link.css
verified_by: [library_behaviour_navigation, library_behaviour_overlay_nav, gallery_widgets_runtime]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `onFollow`, `disabled`, children | section 3 |
| Behavior | Click and Enter call `onFollow` | FR1 to FR3 |
| Accessibility | `link` named by `label`, `aria-disabled` | AR1, AR2 |
| Themeability | Theme tokens only, `link.css` | section 6 |
| Compatibility | Part names and prop names are API | AV1 |

## 2. Intent and ownership

- **Owns:** the underlined accent look and the activation guard.
- **Does not own:** navigation (the caller).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name | none |
| `onFollow` | `() => void` | required | The link was activated | none |
| `disabled` | bool | false | Blocks `onFollow` | none |
| children | Children slot | none | The visible content | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click or Enter MUST call `onFollow` once. | Link behaviour |
| FR2 | Space MUST NOT call it. | As in a browser |
| FR3 | A disabled Link MUST NOT call `onFollow`, and its click MUST NOT reach an ancestor. | Disabled contract; a drawer closes on a bubbled click |

| State | Carried by | Painted by |
|---|---|---|
| disabled | `aria-disabled`, `tlnk-disabled` | muted |
| focus-visible | `:focus-visible` | focus ring |

AV1: a theme may change colour, spacing and size; it may not remove the non-colour signal of a state.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A focusable `link` named by `label`. | 4.1.2 |
| AR2 | The underline MUST stay, so colour is not the only signal. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tlnk`, `tlnk-disabled` | target | The link |
| `tlnk-label` | target | Content box |

- **Attributes:** `role="link"`, `aria-label`, `aria-disabled`.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** accent, accent-hover, accent-pressed, on-surface-muted, focus-ring, font tokens.

## 7. Relationships

Composes `View` only.

## 8. Verification map

`library_behaviour_navigation` covers FR1, FR2 and the disabled state; `library_behaviour_overlay_nav` covers FR3 inside a drawer.

## 9. Current state

Implemented.

## 10. Decisions and open questions

- DEC1: no `href`; routing belongs to the app.
