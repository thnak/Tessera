# SplitButton

A primary action beside a menu of its alternatives. Written against the [template](_template.md).

```text
component: SplitButton
family: Action
tier: 2
status: current
implementation: complete (packages/tessera-ui/SplitButton.tsx, splitbutton.css)
verified_by: [gallery_shell_runtime, tests/golden/gallery/shell_light.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `onPress`, `menuLabel`, `variant`, `size`, `disabled`, Children | section 3 |
| Behavior | Button runs the action; the toggle opens a Menu | FR1 to FR3 |
| Accessibility | `group` of two buttons | AR1 to AR3 |
| Theming | `splitbutton.css` over Button and Menu parts | section 6 |

## 2. Intent and ownership

- **Owns:** joining the two controls and the toggle look.
- **Does not own:** press feedback and disabled behavior ([Button](Button.md)), popup, focus and dismissal ([Menu](Menu.md)), what the actions do.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Action text, its name and the group name | Compile error when missing |
| `onPress` | `() => void` | required | The primary action | Compile error when missing |
| `menuLabel` | string | `"More options"` | Name of the toggle and the menu | n/a |
| `variant` | `primary`, `secondary` | `primary` | Look of both halves | Button's base look |
| `size` | `sm`, `md`, `lg` | `md` | Height | Base height |
| `disabled` | boolean | `false` | Disables both halves | n/a |
| Children | MenuItem, MenuGroup, MenuSeparator | required | The alternatives | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The action MUST call `onPress` once and MUST NOT open the menu. | Two controls |
| FR2 | The toggle MUST follow Menu's open, close and keyboard contract. | Reuse |
| FR3 | `disabled` MUST block both halves. | One state |

| State | Carried by | Painted by |
|---|---|---|
| open | toggle `aria-expanded`, `tmenu-open` | Menu |
| disabled | `aria-disabled` on both | dimmed |
| hover, pressed, focus-visible | engine | Button and `splitbutton.css` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A `group` named by `label` holding two Tab stops. | 4.1.2 |
| AR2 | The toggle is a `button` named by `menuLabel` with `aria-haspopup="menu"` and `aria-expanded`. | 4.1.2 |
| AR3 | Focus returns to the toggle when the menu closes. | 2.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tsplit`, `tsplit-primary`, `tsplit-secondary`, `tsplit-sm`, `tsplit-md`, `tsplit-lg` | target | the group |
| `tbtn*` | delegatesTo | Button |
| `tmenu*` | delegatesTo | Menu |

- **Tokens read:** accent, accent-hover, accent-pressed, on-accent, space-1/10, control-height(-compact), control-padding-x-compact.

## 7. Relationships

Composes `Button` and `Menu`; it hides the Menu trigger text with CSS, so the chevron is the visible part and the text stays the accessible name.

## 8. Verification map

`gallery_shell_runtime` (`samples/gallery/shell_runtime_tests.cpp`) drives the shipped TSX through the real input router over the generated `ShellPage`: role, name, state, pointer, keyboard, focus and disabled state. The `shell_*` lavapipe goldens pin the look (light, dark, high contrast, RTL, one open menu).

## 9. Current state

Implemented. No `loading` state. The two halves keep their own rounded corners with a small gap (there is no logical corner-radius property to square the joined side in both directions).

## 10. Decisions and open questions

1. DEC1: reuse Menu and Button unchanged rather than a second popup.
