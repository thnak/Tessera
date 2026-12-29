# IconButton

The square icon-only action: the `Button` contract around an `Icon`.

```text
---
component: IconButton
family: Action
tier: 1
status: current
implementation: complete, packages/tessera-ui/IconButton.tsx, iconbutton.css
verified_by: [library_behaviour_navigation, library_behaviour_overlay_nav, gallery_widgets_runtime]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `icon`, `onPress`, `variant`, `size`, `disabled` | section 3 |
| Behavior | Click, Enter and Space call `onPress` | FR1, FR2 |
| Accessibility | `button` named by `label` | AR1, AR2 |
| Themeability | Theme tokens only, `iconbutton.css` | section 6 |
| Compatibility | Part names and prop names are API | AV1 |

## 2. Intent and ownership

- **Owns:** the square box, the variants and the press guard.
- **Does not own:** the glyph (`Icon`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name | none |
| `icon` | `<set>:<name>` | required | The glyph | unknown name draws nothing |
| `onPress` | `() => void` | required | Activation | none |
| `variant` | `ghost`, `secondary`, `primary`, `danger` | `ghost` | Look | unknown: no variant rule |
| `size` | `md`, `sm` | `md` | Box and glyph size | unknown: no size rule |
| `disabled` | bool | false | Blocks `onPress` | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click, Enter or Space MUST call `onPress` once. | Activation |
| FR2 | A disabled IconButton MUST NOT call `onPress`, and its click MUST NOT reach an ancestor. | Disabled contract |

| State | Carried by | Painted by |
|---|---|---|
| disabled | `aria-disabled`, `tibtn-disabled` | `--opacity-disabled` |
| pressed | `:active` | variant pressed fill |
| focus-visible | `:focus-visible` | focus ring |

AV1: a theme may change colour, spacing and size; it may not remove the non-colour signal of a state.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A focusable `button` named by `label` with `aria-disabled`. | 4.1.2 |
| AR2 | The glyph MUST be decorative. | 1.1.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tibtn`, `tibtn-<variant>`, `tibtn-<size>`, `tibtn-disabled` | target | The button |
| Icon | delegatesTo | `Icon` |

- **Attributes:** `role="button"`, `aria-label`, `aria-disabled`.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** accent, danger, surface, on-surface, on-accent, on-danger, opacity-disabled, radius, control height, focus-ring.

## 7. Relationships

Uses [Icon](Icon.md). Sits in `Toolbar`, `AppBar`.

## 8. Verification map

`library_behaviour_navigation` covers FR1, AR1 and the disabled state in `AppBar` and `Toolbar`; `library_behaviour_overlay_nav` covers FR2 inside a drawer.

## 9. Current state

Implemented.

## 10. Decisions and open questions

- DEC1: `label` is required, so an icon-only control is never nameless.
