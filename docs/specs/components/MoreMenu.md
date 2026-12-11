# MoreMenu

The overflow ("...") action menu of the Action family, against the [template](_template.md). Catalogue row: [action.md](../../design/component-catalogue/action.md) (Trigger button; trigger icon; menu surface; action rows).

```text
---
component: MoreMenu
family: Action
tier: 5
status: draft
implementation: complete, packages/tessera-ui/MoreMenu.tsx (one Menu with its children forwarded into Menu's slot, ADR-131; menu.css)
verified_by: [library_action_container]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `disabled`, `align`, `children` (MenuItems) | section 3 |
| Behavior | Exactly [Menu](Menu.md) with an ellipsis trigger | FR1, FR2 |
| Accessibility | `button` named by `label`, `menu` popup | AR1 |
| Theming | Menu's parts | section 6 |
| Compatibility | Defaults `label` "More actions", `align` "end" | AV1 |

## 2. Intent and ownership

The secondary actions of a row or card behind one compact trigger. It exists so a caller does not rebuild the ellipsis trigger and its accessible name.

- **Owns:** the ellipsis trigger text and the default name and alignment.
- **Does not own:** everything else is [Menu](Menu.md): popup, roving focus, typeahead, dismissal, submenus.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | "More actions" | Accessible name of trigger and popup | n/a |
| `disabled` | boolean | false | The trigger does not open | n/a |
| `align` | `start`, `center`, `end` | `end` | Trigger edge the popup lines up with | Menu's rule |
| `children` | MenuItem, MenuGroup, MenuSeparator | required | The popup content | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | The trigger MUST show an ellipsis and MUST be named by `label`, never by the glyph. | A glyph names nothing to assistive technology. |
| FR2 | All open, close, focus and activation rules of [Menu](Menu.md) FR1 to FR11 MUST hold. | One implementation. |
| AV1 | A theme may replace the glyph with an icon through the trigger part. | Look only. |

| State | Carried by | Painted by |
|---|---|---|
| open / closed / disabled | Menu's | `menu.css` |

ORD1: as Menu, disabled wins over open.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | As [Menu](Menu.md) AR1 to AR5; the name is `label`, default "More actions". | 4.1.2, 2.4.3 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tmenu-trigger`, `tmenu-popup`, `tmenu-item` | delegatesTo Menu | All parts are Menu's. |

- **Attributes:** Menu's (`aria-expanded`, `aria-haspopup`, `aria-disabled`).
- **Variables:** none (the look reads role tokens only).
- **Theme keys:** `base`, Menu's.
- **Tokens read:** Menu's.

## 7. Relationships

Composes `Menu`. Needs the window's OverlayService like Menu. Family: Action.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2, AR1 | `library_action_container` (lowers with a MenuItem page; trigger text and label default) | static | wrong name |
| FR2 | `library_slots` (MoreMenu is one Menu instance with a forwarded Slot and no markup of its own) | static | duplicated markup |
| Runtime FR2 | Evidence gap: `menu_headless` pending registration (Menu.md) | open | n/a |

## 9. Current state

Implemented as a wrapper: `<Menu label triggerLabel="..." ...>{children}</Menu>`, the children forwarded into Menu's slot (ADR-131), so there is no copied markup. The catalogue's icon-resolved trigger icon and caller-rendered trigger content would be a `trigger?: ReactNode` named slot on Menu, which ADR-131 makes expressible; it is not offered yet.

## 10. Decisions and open questions

- **DEC1:** wrapper over Menu rather than a copy, so fixes land once.
- **Open:** a `trigger` named slot on Menu (ADR-131) for caller-rendered trigger content.
