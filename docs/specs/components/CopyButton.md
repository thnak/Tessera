# CopyButton

The copy-to-clipboard action, an [IconButton](../../../packages/tessera-ui/IconButton.tsx)-style button with a visible text and a feedback state, written against the [template](_template.md) and [use-clipboard-v1.md](../use-clipboard-v1.md).

```text
component: CopyButton
family: Action
tier: 2
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/CopyButton.tsx, copybutton.css)
verified_by: [pending: library_copybutton]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `onCopy`, `copied`, `failed`, `copiedLabel`, `failedLabel`, `variant`, `size`, `disabled` | section 3 |
| Behavior | Calls `onCopy` on press; shows copied/failed text from the caller's flags | FR1 to FR5 |
| Accessibility | `button` named by `label`; polite `status` for the feedback | AR1 to AR4 |
| Theming | Parts `tcb`, `tcb-label`, `tcb-status`; theme tokens only | section 6 |
| Compatibility | Part names and prop names are API | AV1 |

## 2. Intent and ownership

A CopyButton is the press target and the feedback look. The caller owns the copy (`useClipboard`) and when the flags clear.

- **Owns:** the button role, the press, the swap of the text and the live-region announcement.
- **Does not own:** the clipboard write and the 2 s expiry (the `useClipboard` hook) and the text to copy.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Idle text and accessible name | Compile error when missing |
| `onCopy` | `() => void` | required | The press (never when disabled) | Compile error when missing |
| `copied` | boolean | `false` | The last copy succeeded | n/a |
| `failed` | boolean | `false` | The last copy failed; wins over `copied` | n/a |
| `copiedLabel` | text | `"Copied"` | Text and announcement on success | n/a |
| `failedLabel` | text | `"Copy failed"` | Text and announcement on failure | n/a |
| `variant` | `ghost`, `secondary` | `ghost` | Look | Unknown class, no rule |
| `size` | `md`, `sm` | `md` | Height | Unknown class, no rule |
| `disabled` | boolean | `false` | No press, dimmed | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click, Space or Enter MUST call `onCopy` once when not disabled. | The press contract. |
| FR2 | A disabled button MUST NOT call `onCopy`. | Disabled never calls callbacks. |
| FR3 | With `copied` the text MUST be `copiedLabel` with a check glyph; with `failed` it MUST be `failedLabel`. | Visible feedback. |
| FR4 | The `status` region MUST exist only while `copied` or `failed`. | No empty announcements. |
| FR5 | The component MUST NOT write the clipboard. | `useClipboard` writes at attach; a hook here would overwrite the clipboard at mount. |

| State | Carried by | Painted by |
|---|---|---|
| idle | `tcb-idle`, `tcb-ok` | `tcb` |
| copied | `tcb-copied` | success text |
| failed | `tcb-failed` | danger text |
| disabled | `tcb-disabled`, `aria-disabled` | dimmed |
| focus-visible | `:focus-visible` | ring |

AV1: a theme may restyle every part; it may not remove the accessible name or the role.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The control MUST be a focusable `button` named by `label`, stable across states. | 4.1.2 |
| AR2 | The result MUST be announced by a polite `status` named by the state text. | 4.1.3 |
| AR3 | Space and Enter MUST press it. | 2.1.1 |
| AR4 | The focus ring MUST be visible. | 2.4.7 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tcb` | target | The button |
| `tcb-label` | target | The text |
| `tcb-status` | target | The live region |

- **Attributes:** `role="button"`, `aria-label`, `aria-disabled`, `role="status"`, `aria-live`.
- **Variables:** none.
- **Theme keys:** `base`, `variant:ghost`, `variant:secondary`, `size:sm`.
- **Tokens read:** `--surface*`, `--border-strong`, `--success`, `--danger`, `--focus-ring`, `--control-height*`, `--control-padding-x`, `--space-1`, `--font-*`.

## 7. Relationships

Composes `Icon` (`tabler:check`). The caller calls `useClipboard` (use-clipboard-v1.md) and passes its `copied` and `failed`. Family: Action, beside `IconButton`.

## 8. Verification map

Evidence gap: the integrator registers the headless test (see `packages/tessera-ui/_registration/CopyButton.txt`); every FR and AR id above is covered by that test's role, name and state expectations until a numbered test exists.

## 9. Current state

Implemented in the package, not yet built or registered. No imperative copy trigger exists in `useClipboard` (see decisions).

## 10. Decisions and open questions

1. DEC1: The component does not call `useClipboard`: the hook copies when it attaches (rule 1) and has no `copy()` trigger, so the caller wires it.
2. DEC2: Feedback flags are caller-controlled, as the owner asked.
