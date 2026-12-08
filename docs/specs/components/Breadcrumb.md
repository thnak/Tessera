# Breadcrumb

The tier-2 location-trail component of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 3, written against the [template](_template.md).

```text
component: Breadcrumb
family: Navigation
tier: 2
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/Breadcrumb.tsx, BreadcrumbItem.tsx, breadcrumb.css)
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `Breadcrumb`: `label`, children (items). `BreadcrumbItem`: `label`, `current`, `onFollow`, `separator` | section 3 |
| Behavior | An ordered trail of links; the last step is plain text; a click on a link calls `onFollow` | FR1 to FR4 |
| Accessibility | Named group, `list`/`listitem`, `link`, `aria-current="page"`, hidden separators | AR1 to AR4 |
| Theming | Parts `tbc`, `tbc-list`, `tbc-item`, `tbc-link`, `tbc-current`, `tbc-sep`; theme tokens only | section 6 |
| Compatibility | The role structure and `aria-current` on the current step are contract | AV1 |

## 2. Intent and ownership

A Breadcrumb shows where the page sits in a hierarchy and lets the user climb it. It is not Tabs (it
switches nothing in place) and not the router (the caller owns navigation).

- **Owns:** the trail layout, the separators, the link and current looks, focus visuals.
- **Does not own:** the route or the trail data (the caller renders one `BreadcrumbItem` per ancestor), navigation (`onFollow`), truncation of long trails (see section 10).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `Breadcrumb.label` | text | required | Accessible name of the trail ("Breadcrumb") | Compile error when missing |
| `Breadcrumb` children | `BreadcrumbItem`s | none | The steps, root first | none |
| `BreadcrumbItem.label` | text | required | Visible text and accessible name | Compile error when missing |
| `BreadcrumbItem.current` | bool | `false` | The current page: plain text, no separator, not focusable | none |
| `BreadcrumbItem.onFollow` | `() => void` | unset | Called by a click, Enter | an unset callback is skipped |
| `BreadcrumbItem.separator` | text | `"/"` | Glyph after a link | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A non-current item MUST draw a link followed by its separator; the current item MUST draw plain text and no separator. | The last step is where the user is, not a target. |
| FR2 | A click or Enter on a link MUST call `onFollow` once. | The caller owns navigation. |
| FR3 | The current item MUST NOT take focus and MUST NOT call `onFollow`. | It has no action. |
| FR4 | A long trail MUST wrap onto further rows rather than clip. | No truncation primitive exists yet. |
| AV1 | A theme may change colors, radius and the default separator glyph; it may not drop the separator or the current marking. | The trail structure is not themeable. |

| State | Carried by | Painted by |
|---|---|---|
| rest | `tbc-item-link` | `tbc-link` |
| current | `tbc-item-current`, `aria-current="page"` | `tbc-current` |
| hover, pressed, focus-visible | pseudo-classes | `tbc-link` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | `Breadcrumb` MUST be a `group` named by `label` holding a `list` of `listitem`s (the schema has no `navigation` role token; see section 10). | 1.3.1, 2.4.1 |
| AR2 | A link MUST be a focusable `link` named by its `label`; Enter follows it (the runtime's keyboard click synthesis). | 2.1.1, 4.1.2 |
| AR3 | The current item MUST carry `aria-current="page"`; the separator MUST be `aria-hidden`. | 1.3.1 |
| AR4 | The focus ring MUST use the `--focus-ring` token; links are at least `--control-height-compact` tall. | 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tbc` | target | The landmark row. |
| `tbc-list` | target | The wrapping list row. |
| `tbc-item` | target | One step (`tbc-item-link` or `tbc-item-current`). |
| `tbc-link` | target | The link box. |
| `tbc-current` | target | The current text box. |
| `tbc-sep` | target | The separator glyph. |

- **Attributes:** `role`, `aria-label`, `aria-current`, `aria-hidden` (each is API).
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** `--font-sans`, `--font-size-body`, `--line-height-body`, `--on-surface`, `--on-surface-muted`, `--accent`, `--surface-hover`, `--surface-pressed`, `--radius-sm`, `--space-1`, `--control-height-compact`, `--focus-ring`, `--font-weight-semibold`.

## 7. Relationships

- **Composes:** `View`, `Text`; `BreadcrumbItem` is the step component.
- **Hooks:** none.
- **Families:** Navigation, beside Tabs and Pagination.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR3, AR1 to AR3 | Evidence gap: headless gallery test to be registered by the integrator | rest, current | wrong role, name or `aria-current` |

## 9. Current state

Implemented and pending verification: not yet built or registered.

## 10. Decisions and open questions

- DEC1: the item takes `label` text, not a Children slot, because a slot cannot be forwarded and `{children}` is allowed once.
- DEC2: no `navigation` role token exists in the schema role list; `group` is used until one lands (engine gap).
- Open: collapsing a long trail to an ellipsis needs a list-driven form or a numeric loop.
