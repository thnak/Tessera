# YearPicker

A component spec in the [template](_template.md) format (ADR-064 item 4). A decade grid of years for
picking one year, stepping by decade; the top level of the month and day pickers.

```text
component: YearPicker (YearPickerRow, YearPickerCell)
family: Input
tier: 4
status: implemented-pending-verification
implementation: complete, packages/tessera-ui/{YearPicker,YearPickerRow,YearPickerCell}.tsx, yearpicker.css
verified_by: [date_views_math, library_date_views, date_views_headless (pending registration)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `label`, `value`, `defaultValue`, `controlled`, `today`, `viewYear`, `min`, `max`, `prevLabel`, `nextLabel`, `disabled`, `onChange`, `onPick` | section 3 |
| Year type | An `int` year `yyyy`, 0 for none | FR1 |
| Behavior | Decade stepping, pick a year, min/max | FR2 to FR6 |
| Accessibility | `group` > `grid` > `row` > `gridcell` with a button per year | AR1 to AR5 |
| Keyboard | Tab enters the grid once, arrows rove, PageUp/PageDown change decade | AR3 |

## 2. Intent and ownership

- **Owns:** the shown decade, the uncontrolled selection, the year cell states.
- **Does not own:** the clock (`today` is a prop), era or non-Gregorian years, the popup.

## 3. Public concepts

| Prop | Type | Default | Meaning |
|---|---|---|---|
| `label` | string | required | Group and grid name |
| `value`, `defaultValue`, `controlled` | int, int, bool | 0, 0, false | Selection: uncontrolled from `defaultValue`, or caller-owned |
| `today` | int `yyyy` | 0 | Marks that year (`aria-current="date"`); 0 marks none |
| `viewYear` | int | 0 | A year whose decade is shown at mount; else the value, `defaultValue`, `today`, else 1970 |
| `min`, `max` | int `yyyy` | 0 | Inclusive bounds; 0 is unbounded |
| `prevLabel`, `nextLabel` | string | English | Header button names |
| `disabled` | bool | false | No picking; decade buttons still work |
| `onChange` | `(value: int) => void` | none | The pick, only when it changes |
| `onPick` | `(value: int) => void` | none | Every pick, even of the current year |

The year is the plain `yyyy` (`DateOnly::make(year, 1, 1)` for C++). The grid shows twelve years: the decade
`dec` (2020) from `dec - 1` to `dec + 10`, so the boundary years are reachable without a step.

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A year MUST be the `yyyy` int; 0 MUST mean none. | One orderable value |
| FR2 | The grid MUST list `dec - 1` to `dec + 10` once each, four rows of three; years outside the decade are dimmed and still pickable. | No dead boundary |
| FR3 | A year outside `min`/`max` MUST be `aria-disabled` and MUST NOT call `onChange`/`onPick`. | Range contract |
| FR4 | The header buttons MUST step ten years and MUST be disabled when the previous decade ends before `min` (`dec <= min`) or the next starts after `max` (`dec + 10 > max`). | No dead decade |
| FR5 | A pick MUST set the selection (uncontrolled), call `onChange` only when it changed, and call `onPick` always. `controlled` shows `value` and only reports. | Same as Calendar |
| FR6 | The shown decade does not follow a later change of `value`/`viewYear`. | No jumps while browsing |

| State | Carried by | Painted by |
|---|---|---|
| selected | `aria-selected`, `typ-year-selected` | accent fill |
| current year | `aria-current="date"`, `typ-year-today` | accent ring |
| outside the decade | `typ-year-out` | muted text |
| disabled | `aria-disabled`, `typ-year-disabled` | dimmed |

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The widget MUST be a `group` named `label` holding a `grid` of `row`s of `gridcell`s. | 1.3.1 |
| AR2 | Each year MUST be a `button` named by the year. | 4.1.2 |
| AR3 | The grid is a `focusGroup="both"`: one Tab stop, arrows rove; PageUp/PageDown change decade. Enter and Space pick. | 2.1.1 |
| AR4 | The decade title (`2020 – 2029`) is a polite `status`. | 4.1.3 |
| AR5 | Selection and the current year MUST NOT rely on color alone. | 1.4.1 |

## 6. Anatomy, parts and theming

`typ`, `typ-head`, `typ-nav` (`-enabled`/`-disabled`), `typ-title`, `typ-grid`, `typ-row`, `typ-cell`, `typ-year`
(`-selected`/`-plain`, `-today`/`-other`, `-in`/`-out`, `-enabled`/`-disabled`). Tokens as [MonthPicker](MonthPicker.md) plus
on-surface-muted. Logical properties only; no motion.

## 7. Relationships

Composes `View`/`Text`; `YearPickerRow` and `YearPickerCell` for the one-list-level rule. Hooks: `useState`.

## 8. Verification map

| Rule | Test |
|---|---|
| FR2, FR4 (decade and bounds math) | `date_views_math` |
| Lowering, validation, codegen | `library_date_views` |
| FR1, FR3, FR5, FR6, AR1 to AR5 | Evidence gap: gallery headless test pending registration (_registration/DateViews.txt) |

## 9. Current state

Implemented, pending verification. Limits:

- **No `%` and no `formatNumber` in generated code yet**: remainders are `x - n * floor(x / n)` and ISO names are built from ints with a zero-pad ternary.
- **Props are scalars or same-type arrays only** (no record props), so dates travel as `int` keys and names as `string[]`; the subset has no date type.
- **One list level per template**: grids are an outer list of row or column components, each holding the inner list.
- The decade is a multiple of ten (2020 to 2029), not a window centred on the value.
- Years only above 0 (`0` is "none"); no BCE years, no era.
- Arrow roving is the engine's `both` ordering and has not been run.

## 10. Decisions and open questions

- **DEC1:** Twelve cells (a 4 by 3 grid) with one neighbour on each side, over ten cells that cannot fill a grid.
- **Open:** a step of 12 or a configurable span if a design asks for it.
