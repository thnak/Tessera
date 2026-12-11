# ContextMenu

The pointer/touch context menu of the Action family, against the [template](_template.md). Catalogue row: [action.md](../../design/component-catalogue/action.md) (Trigger area; menu surface; action rows; touch sheet).

```text
---
component: ContextMenu
family: Action
tier: 5
status: draft
implementation: complete (packages/tessera-ui/ContextMenu.tsx; `onContextMenu` dispatch + `anchorPoint` on `<Overlay>` landed with issue #1327)
verified_by: [context_menu_dispatch, library_menu_select]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `trigger` (the wrapped area, named slot), `children` (MenuItems), `disabled` | section 3 |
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
| `trigger` | ReactNode | required | The wrapped trigger area (named slot) | n/a |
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
| FR1 to FR4 | `context_menu_dispatch` (router synthesis, suppression, long-press), `library_menu_select` (popup) | open | gesture does not open / does not suppress |

## 9. Current state

**Implemented (#1327).** `onContextMenu` dispatch and the `anchorPoint` prop on `<Overlay>` landed
(spec section 3 of jsx-intrinsics-v1 common-and-events and elements-other); this component is a
wrapper over Menu's popup that tracks the gesture point in state and calls `preventDefault` so the
default text menu never shows. The trigger area is the `trigger` named slot (ADR-131); `children`
are the popup's MenuItems, exactly as in Menu. The tracked point is `e.sceneX`/`e.sceneY` (scene,
window logical px), not `e.x`/`e.y`: a generated handler receives `x`/`y` already mapped into the
wrapper's box space, and `anchorPoint` is placed in window coordinates, so the box-space point
would misplace the popup wherever the trigger area is not at the window origin.

## 10. Decisions and open questions

- **DEC1:** do not emulate with a mouse-down and a hidden anchor node; the pointer position cannot be read.
- **Open:** whether the touch form waits for a Sheet component.
