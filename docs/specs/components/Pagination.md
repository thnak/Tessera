# Pagination

The tier-2 page-switcher component of [ADR-064](../../../decisions/ADR-064-astryx-style-component-system.md) item 3, written against the [template](_template.md).

```text
component: Pagination
family: Navigation
tier: 2
status: implemented-pending-verification
implementation: complete (packages/tessera-ui/Pagination.tsx, PaginationPage.tsx, pagination.css)
verified_by: []
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `page`, `pageCount`, `onChange(page)`, `disabled`, `prevLabel`, `nextLabel`, `pageLabel` | section 3 |
| Behavior | Previous, first page, a window of three, last page, Next; controlled by the caller | FR1 to FR6 |
| Accessibility | Named group of buttons, `aria-current="page"` on the open page, `aria-disabled` ends | AR1 to AR4 |
| Theming | Parts `tpg`, `tpg-btn`, `tpg-nav`, `tpg-on`, `tpg-off`, `tpg-gap`; theme tokens only | section 6 |
| Compatibility | 1-based `page`, the `onChange(int)` payload and the window shape are contract | AV1 |

## 2. Intent and ownership

Pagination moves between numbered pages of a result set. It is not Tabs and does not fetch data.

- **Owns:** which page buttons are drawn, the end-disabled rule, the ellipsis glyphs, focus visuals.
- **Does not own:** the current page (the caller stores it and writes it in `onChange`), the page size or the data.

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `label` | text | required | Accessible name ("Pagination") | Compile error when missing |
| `page` | int, 1-based | `1` | The open page | Above `pageCount`: Next is disabled and no page is current |
| `pageCount` | int | required | Number of pages | 0 or less draws only Previous and Next, both disabled |
| `onChange` | `(page: int) => void` | unset | New page requested | an unset callback is skipped |
| `disabled` | bool | `false` | Disables every control | none |
| `prevLabel` / `nextLabel` | text | "Previous page" / "Next page" | Names of the end buttons | none |
| `pageLabel` | text | "Page" | Name prefix of a page button ("Page 3") | none |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | Page 1 and the last page MUST always be drawn; between them a window of three pages starting at `clamp(page - 1, 2, pageCount - 3)` is drawn, each only if it lies strictly between the first and last page. | Closest loopless form of the usual 1 ... 4 5 6 ... 9 shape; up to seven page slots. |
| FR2 | A gap glyph MUST be drawn on a side when the window does not touch the first (left) or last (right) page neighbour. A gap hiding exactly one page is accepted. | Without a numeric loop the window cannot widen to cover it. |
| FR3 | Previous MUST call `onChange(page - 1)` and be disabled on page 1; Next MUST call `onChange(page + 1)` and be disabled on the last page. | End stops. |
| FR4 | A page button MUST call `onChange(n)` with its number; the open page MUST NOT call it. | No redundant change events. |
| FR5 | With `disabled`, no control MUST call `onChange`. | Disabled never calls callbacks. |
| FR6 | Up to `pageCount <= 5` every page is drawn and no gap appears. | The window plus the ends cover them. |
| AV1 | A theme may change colors, radius, sizes and the arrow glyphs; it may not change the window shape. | Layout is behavior. |

| State | Carried by | Painted by |
|---|---|---|
| open page | `tpg-on`, `aria-current="page"` | accent fill |
| other page | `tpg-off` | outlined |
| disabled | `tpg-disabled`, `aria-disabled` | `--opacity-disabled` |
| hover, pressed, focus-visible | pseudo-classes | `tpg-btn` |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The root MUST be a `group` named by `label` (no `navigation` role token yet). | 1.3.1, 2.4.1 |
| AR2 | Each control MUST be a focusable `button`; page buttons are named "<pageLabel> <n>", the ends by `prevLabel`/`nextLabel`; Enter and Space activate. | 2.1.1, 4.1.2 |
| AR3 | The open page MUST report `aria-current="page"`; the others report "false". Disabled controls report `aria-disabled`. Gap and arrow glyphs are `aria-hidden`. | 1.3.1, 4.1.2 |
| AR4 | Controls are at least `--control-height-compact` square with a `--focus-ring` focus ring. | 2.4.7, 2.5.8 |

## 6. Anatomy, parts and theming

| Part | Mapping | Notes |
|---|---|---|
| `tpg` | target | The row (wraps). |
| `tpg-btn` | target | Every button box. |
| `tpg-nav` | target | Previous and Next. |
| `tpg-on`, `tpg-off` | target | Open and other page buttons. |
| `tpg-gap` | target | The ellipsis glyph. |

- **Attributes:** `role`, `aria-label`, `aria-current`, `aria-disabled`, `aria-hidden`.
- **Variables:** none.
- **Theme keys:** `base`.
- **Tokens read:** `--font-sans`, `--font-size-body`, `--line-height-body`, `--space-1`, `--space-2`, `--control-height-compact`, `--border-width`, `--border`, `--radius-md`, `--surface-raised`, `--surface-hover`, `--surface-pressed`, `--accent`, `--accent-pressed`, `--on-accent`, `--on-surface`, `--on-surface-muted`, `--focus-ring`.

## 7. Relationships

- **Composes:** `View`, `Text`, `PaginationPage` (one numbered button).
- **Hooks:** none; state is the caller's.
- **Families:** Navigation.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1 to FR6, AR1 to AR3 | Evidence gap: headless gallery test to be registered by the integrator | first, middle, last, disabled | wrong buttons drawn, wrong payload |

## 9. Current state

Implemented and pending verification: not yet built or registered. The arrow glyphs do not mirror in RTL.

## 10. Decisions and open questions

- DEC1: no numeric loop exists (`.map` needs a list), so the window is conditional slots.
- DEC2: `pageCount` is the only size input; page size and totals are the caller's.
- Open: a `siblingCount` prop and a mirrored glyph need a loop form and an RTL-aware icon.
- Open: cursor paging (no `pageCount`) has no form here; [DataGrid](DataGrid.md) section 9.2 proposes a `CursorDataGrid` with its own two buttons.
