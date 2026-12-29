# StatusBar

The thin bar along the bottom of a window: a changing message at the start and indicators at the end. Written against the [template](_template.md).

```text
component: StatusBar
family: Feedback and Status
tier: 2
status: current
implementation: complete (packages/tessera-ui/StatusBar.tsx, StatusBarItem.tsx, statusbar.css)
verified_by: [gallery_shell_runtime, tests/golden/gallery/shell_light.png]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | StatusBar: `label`, `message`, Children; StatusBarItem: `text`, `label`, `icon`, `tone`, `pressable`, `disabled`, `onPress` | section 3 |
| Behavior | Message announced politely; items static or pressable | FR1 to FR4 |
| Accessibility | `group` with one `status` region; items `group` or `button` | AR1 to AR3 |
| Theming | `statusbar.css`, theme tokens only | section 6 |

## 2. Intent and ownership

- **Owns:** the row, the message live region, item press behavior.
- **Does not own:** what the message says or how long it stays (the caller), window placement and safe areas (wrap in `SafeArea`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | string | required | Name of the bar | Compile error when missing |
| `message` | string | `""` | Changing state text | n/a |
| Children | StatusBarItem or short controls | required | Trailing content | n/a |
| Item `text` | string | required | Visible text | Compile error when missing |
| Item `label` | string | `""` (uses `text`) | Accessible name | n/a |
| `icon` | icon name | `""` | Leading glyph | Draws nothing |
| `tone` | `""`, `info`, `success`, `warning`, `danger` | `""` | Color only; the text carries the meaning | No rule, base color |
| `pressable` | boolean | `false` | The item is a button calling `onPress` | n/a |
| `disabled` | boolean | `false` | No press, dimmed | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The message region MUST be a polite `status` that exists even when empty. | Updates are announced |
| FR2 | Items MUST NOT be announced on change. | No chatter from counters |
| FR3 | A pressable item MUST call `onPress` once on click, Enter or Space. | Press contract |
| FR4 | A disabled or static item MUST NOT call `onPress`. | Disabled contract |

| State | Carried by | Painted by |
|---|---|---|
| static | `tstatusbar-static` | base |
| pressable | `tstatusbar-pressable` | hover, pressed, ring |
| disabled | `aria-disabled`, `tstatusbar-disabled` | dimmed |
| tone | `tstatusbar-tone-*` | accent, success, warning, danger |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The bar is a `group` named by `label` (ARIA has no status bar role) with one `status` region named by the message. | 4.1.2, 4.1.3 |
| AR2 | A static item is a `group`, a pressable one a focusable `button`, named by `label` or `text`. | 4.1.2 |
| AR3 | Color is never the only carrier of a tone. | 1.4.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tstatusbar` | target | the row |
| `tstatusbar-message`, `tstatusbar-text`, `tstatusbar-end` | target | regions |
| `tstatusbar-item`, `tstatusbar-item-text`, `tstatusbar-slot` | target / none (intentional: `slot` is a `display: contents` wrapper) | an item |

- **Tokens read:** surface-raised, surface-hover, surface-pressed, border, on-surface, on-surface-muted, accent, success, warning, danger, space-1/2/3, control-height-compact, focus-ring and font tokens.

## 7. Relationships

Composes `Icon`. `samples/notes` has its own app-specific status bar. Not the operating system status bar ([window-chrome-v1.md](../window-chrome-v1.md)) and not [Toast](Toast.md).

## 8. Verification map

`gallery_shell_runtime` (`samples/gallery/shell_runtime_tests.cpp`) drives the shipped TSX through the real input router over the generated `ShellPage`: role, name, state, pointer, keyboard, focus and disabled state. The `shell_*` lavapipe goldens pin the look (light, dark, high contrast, RTL, one open menu).

## 9. Current state

Implemented. The bar does not apply safe areas itself. The message is one line and clipped.

## 10. Decisions and open questions

1. DEC1: `pressable` is explicit rather than inferred from `onPress`, as Chip does with `removable`.
