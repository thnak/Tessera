# FloatingActionButton

The one primary action that floats over a screen. Written against the [template](_template.md).

```text
component: FloatingActionButton
family: Action
tier: 2
status: current
implementation: complete (packages/tessera-ui/FloatingActionButton.tsx, fab.css)
verified_by: [gallery_shell_runtime, tests/golden/gallery/shell_light.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `icon`, `onPress`, `extended`, `variant`, `size`, `placement`, `disabled` | section 3 |
| Behavior | A button pinned to a bottom corner of its positioned ancestor | FR1 to FR3 |
| Accessibility | `button` named by `label` | AR1 to AR3 |
| Theming | `fab.css`, theme tokens only | section 6 |

## 2. Intent and ownership

- **Owns:** the button, its shape and its corner.
- **Does not own:** the positioned container, safe-area insets (wrap in `SafeArea`), hiding on scroll.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Accessible name; visible when extended | Compile error when missing |
| `icon` | icon name | required | The glyph | Draws nothing |
| `onPress` | `() => void` | required | The action | Compile error when missing |
| `extended` | boolean | `false` | Pill with the label | n/a |
| `variant` | `primary`, `secondary` | `primary` | Look | No rule |
| `size` | `sm`, `md`, `lg` | `md` | Minimum size | Base size |
| `placement` | `bottom-end`, `bottom-start`, `bottom-center`, `inline` | `bottom-end` | Corner, or in flow | In flow |
| `disabled` | boolean | `false` | No press, dimmed | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click, Enter or Space MUST call `onPress` once when not disabled. | Press contract |
| FR2 | A disabled button MUST NOT call `onPress` and MUST stop its click. | Disabled contract |
| FR3 | The corner placements MUST be logical, mirroring in RTL. | Direction |

| State | Carried by | Painted by |
|---|---|---|
| hover, pressed, focus-visible | engine | surfaces, ring |
| disabled | `aria-disabled`, `tfab-disabled` | dimmed |
| extended | `tfab-extended` | pill |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | A focusable `button` named by `label`; the glyph is decorative. | 4.1.2 |
| AR2 | Target at least the control height in every size. | 2.5.8 |
| AR3 | A visible focus ring. | 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tfab`, `tfab-primary`, `tfab-secondary`, `tfab-sm`, `tfab-md`, `tfab-lg`, `tfab-round`, `tfab-extended`, `tfab-label`, `tfab-bottom-*`, `tfab-inline` | target | the button |

- **Tokens read:** accent, accent-hover, accent-pressed, on-accent, surface-raised, surface-hover, surface-pressed, border-strong, shadow-floating-*, space-2/4/10, control-height, focus-ring and font tokens.

## 7. Relationships

Composes `Icon`. Family: Action, beside [IconButton](IconButton.md).

## 8. Verification map

`gallery_shell_runtime` (`samples/gallery/shell_runtime_tests.cpp`) drives the shipped TSX through the real input router over the generated `ShellPage`: role, name, state, pointer, keyboard, focus and disabled state. The `shell_*` lavapipe goldens pin the look (light, dark, high contrast, RTL, one open menu).

## 9. Current state

Implemented. No speed-dial menu. It covers content beneath it; the caller leaves room.

## 10. Decisions and open questions

1. DEC1: `position: absolute` in the caller's container, not a window layer.
