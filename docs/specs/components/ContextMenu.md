# ContextMenu

The pointer/touch context menu of the Action family, against the [template](_template.md). **Blocked, not implemented.** Catalogue row: [action.md](../../design/component-catalogue/action.md) (Trigger area; menu surface; action rows; touch sheet).

```text
---
component: ContextMenu
family: Action
tier: 5
status: draft
implementation: none (blocked: no `onContextMenu` handler and no `anchorPoint` on `<Overlay>`)
verified_by: []
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `children` (MenuItems), `disabled`; the trigger area is the Children of a wrapper | section 3 |
| Behavior | Right-click, long-press or Shift+F10 opens a menu at the pointer | FR1 to FR4 |
| Accessibility | `menu`/`menuitem`; keyboard opens at the focused node | AR1 |
| Overlay | One overlay entry anchored to a point | section 7 |
| Compatibility | Reuses Menu parts | AV1 |

## 2. Intent and ownership

Secondary actions at the place of the click (a file row, a canvas). It reuses [Menu](Menu.md)'s popup and items.

- **Owns:** the open state and the point it opens at.
- **Does not own:** the popup content and roving (Menu), placement (the overlay host).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Name of the menu | Compile error when missing |
| `disabled` | boolean | false | Never opens | n/a |
| `children` | MenuItem, MenuGroup, MenuSeparator | required | The popup content | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A context-menu gesture on the trigger area MUST open the menu at the pointer position and call `preventDefault` on the native menu. | The app menu replaces the default one. |
| FR2 | Shift+F10 or the ContextMenu key MUST open it at the focused node (`keyboard: true`). | Keyboard parity (interaction-defaults-v1 section 6). |
| FR3 | Item activation, dismissal, focus return and roving MUST follow [Menu](Menu.md) FR3 to FR8. | One popup implementation. |
| FR4 | On touch the menu MAY be a sheet; the contract is the same. | Catalogue touch parts. |

| State | Carried by | Painted by |
|---|---|---|
| open / closed | Menu's | `menu.css` |

ORD1: disabled wins over open.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | As [Menu](Menu.md) AR2 to AR5; the trigger area is not focusable by itself, the keyboard gesture acts on the focused element. | 2.1.1, 4.1.2 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| Trigger area | inherits | The wrapped content. |
| Pointer menu surface, rows | delegatesTo Menu | `tmenu-popup`, `tmenu-item`. |
| Touch sheet frame, touch rows | none (reason: unsettled) | Needs the Sheet component. |

- **Attributes:** Menu's.
- **Variables:** none (the look reads role tokens only).
- **Theme keys:** `base`, Menu's.
- **Tokens read:** Menu's.

## 7. Relationships

Would compose `Menu` parts and one `<Overlay>`; hooks: none.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR4 | Evidence gap: blocked, no component | n/a | n/a |

## 9. Current state

**BLOCKED.** (1) `onContextMenu` is not a V1 handler: jsx-intrinsics-v1/common-and-events.md section 3 rejects it, tracked as #1327 (the ADR-064 library name is reserved in interaction-defaults-v1 section 6). (2) `<Overlay>` anchors only to a `ref`; the point anchor `anchorPoint` is a recorded later prop (ADR-081, overlay-lowering.md). Unblock both and the component is a ~40-line wrapper over Menu's popup.

## 10. Decisions and open questions

- **DEC1:** do not emulate with a mouse-down and a hidden anchor node; the pointer position cannot be read.
- **Open:** whether the touch form waits for a Sheet component.
