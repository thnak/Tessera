# Tabs

A row or column of tabs that switches which panel the caller shows.

```text
---
component: Tabs (with Tab and TabPanel)
family: Navigation
tier: 1
status: current
implementation: complete, packages/tessera-ui/Tabs.tsx, Tab.tsx, TabPanel.tsx, tabs.css
verified_by: [library_behaviour_heavy, gallery_widgets_runtime]
---
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `Tabs{label, orientation}`, `Tab{label, selected, onSelect, disabled, children}`, `TabPanel{label, children}` | section 3 |
| Behavior | Controlled selection; one Tab stop; arrows rove and select | FR1 to FR5 |
| Accessibility | `tablist`, `tab` with `aria-selected`, `tabpanel` | AR1 to AR3 |
| Themeability | Theme tokens only, `tabs.css` | section 6 |
| Compatibility | Part names and prop names are API | AV1 |

## 2. Intent and ownership

- **Owns:** the tab row, the roving group, the tab and panel looks.
- **Does not own:** the selected index and which `TabPanel` is rendered (the caller).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` (Tabs, TabPanel) | string | required | Accessible name | none |
| `orientation` | `horizontal`, `vertical` | `horizontal` | Axis of the arrows and layout | anything else is horizontal |
| `label` (Tab) | string | required | Accessible name | none |
| `selected` | bool | false | The current tab | none |
| `onSelect` | `() => void` | required | The tab was activated | none |
| `disabled` | bool | false | Blocks `onSelect`, skipped by the arrows | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A click, Enter or Space on a Tab MUST call `onSelect` once. | Activation |
| FR2 | An arrow of the axis MUST move to the next enabled tab, wrap, and select it. | WAI-ARIA automatic activation |
| FR3 | Home and End MUST move without selecting. | Engine behavior |
| FR4 | The tablist MUST be one Tab stop. | Roving focus |
| FR5 | A disabled Tab MUST NOT call `onSelect`. | Disabled contract |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-selected`, `ttab-on` | indicator edge |
| disabled | `aria-disabled`, `ttab-disabled` | `--opacity-disabled` |
| focus-visible | `:focus-visible` | focus ring |

AV1: a theme may change colour, spacing and size; it may not remove the non-colour signal of a state.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | `Tabs` MUST be a `tablist` named by `label` with `aria-orientation`. | 1.3.1, 4.1.2 |
| AR2 | Each tab MUST be a focusable `tab` with `aria-selected` and `aria-disabled`. | 4.1.2 |
| AR3 | `TabPanel` MUST be a `tabpanel` named by `label`. | 1.3.1 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `ttabs`, `ttabs-horizontal`, `ttabs-vertical` | target | The list |
| `ttab`, `ttab-on`, `ttab-disabled`, `ttab-label` | target | A tab and its content |
| `ttabs-panel` | target | The panel |

- **Attributes:** `role`, `aria-label`, `aria-orientation`, `aria-selected`, `aria-disabled`, `focusGroup`.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** surface, border, accent, on-surface, on-surface-muted, focus-ring, spacing, font tokens.

## 7. Relationships

Composes `View` only. No hooks.

## 8. Verification map

`library_behaviour_heavy` covers FR1 to FR5 and AR1 to AR3 through the real input router; `gallery_widgets_runtime` covers both orientations on the gallery page.

## 9. Current state

- Tab enters the list at its first tab, or the tab focused last, not at the selected one: a focus group has no selected-item stop (engine gap).
- No `aria-controls` link from a tab to its panel.

## 10. Decisions and open questions

- DEC1: selection follows focus; a panel that is expensive to build needs a manual-activation option, which does not exist.
