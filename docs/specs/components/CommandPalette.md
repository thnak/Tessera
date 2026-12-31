# CommandPalette

A component spec in the [template](_template.md) format (ADR-064 item 4). A CommandPalette is a modal search box over a filtered list of commands, driven from the keyboard. It builds on the modal contract of [Dialog](Dialog.md) and the filtering of [ComboBox](ComboBox.md).

```text
component: CommandPalette
family: Overlay
tier: 6
status: current
implementation: packages/tessera-ui/CommandPalette.tsx, CommandItem.tsx, commandpalette.css
verified_by: [library_overlay_family (lowering); gallery_wavec_runtime (headless runtime)]
```

## 1. Contract at a glance

| Aspect | Contract | Rules |
|---|---|---|
| Props | `open`, `label`, `items`, `shortcuts`, `groups`, `disabledItems`, `placeholder`, `emptyLabel`, `footer`, `loading`, dismissal flags, `onClose`, `onSelect(index)` | section 3 |
| Behavior | Controlled open in the modal layer; typing filters rows case-insensitively; choosing reports a 1-based index | FR1 to FR5 |
| Dismissal | Escape, Back, scrim press (default on) | FR3 |
| Accessibility | Region, textbox, `listbox` of `option`s, polite empty status | AR1 to AR4 |
| Theming | `commandpalette.css`, tokens only | section 6 |
| Compatibility | Part names and prop names are API | AV1 |

## 2. Intent and ownership

Power users reach any action by name. It is not a Select (a value picker anchored to a field) or a Menu (a fixed list at a trigger).

- **Owns:** the query text, the filter, the empty message and the row layout.
- **Does not own:** the open state and what a command does (the caller), the layer and focus (the host), global hotkeys that open it (`useHotkeys`, caller side), fuzzy ranking (the caller may order `items`).

## 3. Public concepts

| Concept | Closed values or type | Default | Meaning | Invalid value |
|---|---|---|---|---|
| `open` | bool | required | The only input that opens or closes | n/a |
| `label` | string | required | Name of the region, input and list | n/a |
| `items` | string[] | `[]` | Command labels | n/a |
| `shortcuts` | string[] | `[]` | Key hint of row i (`shortcuts[i]`), parallel to `items` | A missing entry reads `""` and draws no hint (ADR-134) |
| `groups` | string[] | `[]` | Group name of row i, parallel to `items`; rows of one group are adjacent | A missing or empty entry is ungrouped; a name reused for a second run draws a second heading, and each heading's FR8 visibility counts the rows of both runs |
| `disabledItems` | int[] | `[]` | 1-based positions that cannot be chosen | n/a |
| `placeholder` | string | `"Type a command"` | Input placeholder | n/a |
| `emptyLabel` | string | `"No results"` | Shown when no row matches | n/a |
| `footer` | string | empty | Hint line; empty draws none | n/a |
| `loading` | bool | false | Shows the loading marker | n/a |
| `dismissOnEscape`, `dismissOnOutside` | bool | true, true | Dismissal flags (ADR-100) | n/a |
| `onClose` | `() => void` | none | Dismissal; the caller sets `open` false | n/a |
| `onSelect` | `(index: int) => void` | none | 1-based index of the chosen command | n/a |

## 4. Behavior rules

| Id | Rule | Reason |
|---|---|---|
| FR1 | A CommandPalette MUST be one `<Overlay layer="modal" side="center">`. | ADR-081 |
| FR2 | `open` MUST be the only input that opens or closes; a host dismissal MUST only clear the query and call `onClose`. | Controlled |
| FR3 | Escape, Back and a scrim press (unless disabled) MUST call `onClose`. | Dismissal |
| FR4 | A row whose label does not contain the query (case-insensitive `includes`) MUST be hidden, not removed, so `onSelect` positions stay those of `items`. | Stable indexes, as ComboBox |
| FR5 | Choosing a row MUST call `onSelect(i)` once and clear the query; a disabled row MUST NOT. | Caller owns the meaning |
| FR6 | When every row is hidden the `emptyLabel` MUST be shown. | Feedback for an empty result |
| FR7 | A row with a non-empty `shortcuts[i]` MUST draw it as `tcmd-item-shortcut`; it is text, never a registered hotkey. | Discoverable shortcuts |
| FR8 | A heading with `groups[i]` MUST be drawn above the first row of each run of equal non-empty names, and MUST be hidden while no row of the run matches the query. | cmdk's groups in source order |

| State | Carried by | Painted by |
|---|---|---|
| closed | no host entry | nothing |
| open | modal entry | `tcmd` |
| loading | `loading` prop | `tcmd-loading` |
| row hidden / disabled | `tcmd-item-hidden`, `aria-disabled` | `tcmd-item-*` |

ORD1: a disabled row that matches is shown and skipped by activation. AV1: a theme may change colour, radius, widths and the glyph.

## 5. Accessibility rules

| Id | Rule | Criterion |
|---|---|---|
| AR1 | The content is a `region` named by `label`. | 4.1.2 |
| AR2 | The input is a named `textbox` and takes initial focus (first focusable). | 2.4.3, 4.1.2 |
| AR3 | Rows are `option`s in a vertical focus group (arrows rove, Home/End jump); a hidden row leaves the tree. | 2.1.1 |
| AR4 | The empty message is a polite `status`. | 4.1.3 |

## 6. Anatomy, parts and theming

The box is 55% of the window wide, at least 480px and at most 90% of the window.

| Part | Mapping | Notes |
|---|---|---|
| Dialog | target (`tcmd`) | The box |
| Input | target (`tcmd-input`) | TextInput |
| Search glyph | target (`tcmd-glyph`) | Decorative, `aria-hidden` |
| Query field | target (`tcmd-search`) | Row holding glyph, input and loading |
| Loading spinner | target (`tcmd-loading`) | A text marker; a `Spinner` is not used (it has no inline-in-overlay contract yet) |
| List, Item | target (`tcmd-list`, `tcmd-item`) | Rows come from CommandItem |
| Empty | target (`tcmd-empty`) |  |
| Footer | target (`tcmd-footer`) |  |
| Keyboard shortcut | target (`tcmd-item-shortcut`) | Text hint, not a registered hotkey |
| Group, Group heading | target (`tcmd-entry`, `tcmd-group`) | One entry per row holds the optional heading and the row; the heading is decorative text (`aria-hidden`), the rows keep their names |
| scrim | none (intentional) | Owned by the host |

- **Tokens read:** surface-raised, border, radius-xl/md, on-surface(-muted), surface-hover, focus-ring, space-1..3, shadow-floating-*, control-height, font tokens.

## 7. Relationships

Composes `View`, `Text`, `TextInput`, CommandItem. Hooks: `useState`, `useRef` (the listbox the input's ArrowDown handler focuses). Layer: the modal layer.

## 8. Verification map

| Rule | Test | States | Failure signal |
|---|---|---|---|
| FR1, FR2 | `library_overlay_family` | open | Overlay kind or `onDismiss` missing |
| FR4, FR6, FR7, FR8 | `library_overlay_family` (filter expression pinned in the IR); `gallery_wavec_runtime` (`test_commandpalette`: typed filtering, empty status, shortcut hints, group headings) | typed, empty | Wrong rows hidden |
| FR3, FR5, AR1 to AR4 | `gallery_wavec_runtime` (`test_commandpalette`: initial focus, ArrowDown descent, roving/wrap/Home/End, Enter reports once, Escape and scrim close) | open | Focus escapes, wrong index |

## 9. Current state

Implemented, and run headless (`gallery_wavec_runtime`, `test_commandpalette` in `samples/gallery/wavec_selector_tests.cpp`, over the WaveC gallery page): the input takes initial focus in the modal trap, typing filters rows case-insensitively (non-matches hidden with `tcmd-item-hidden`, positions stable), the empty status shows when nothing matches, shortcut hints and group headings draw and hide with their runs, ArrowDown in the input descends into the list (the handler focuses the `tabIndex={-1}` listbox and the group move lands on the first visible row), arrows rove wrapping past disabled rows with Home/End jumps, Enter reports the 1-based index once and the caller closes, and Escape/scrim close with the query cleared. Per-row key hints and group headings read `shortcuts[i]` and `groups[i]` (list indexing, ADR-134). Gaps: the query is local state, so a caller cannot prefill it; no async source beyond the `loading` marker; group headings are not announced as groups (a run is not one `group` node).

## 10. Decisions and open questions

- DEC1: data-driven (`items`) rather than a slot of rows, because filtering needs the labels, as in Select.
- DEC2: `onSelect` reports an index, a string payload is not a V1 callback payload (#1091).
- DEC3: groups are a parallel `groups` list over adjacent runs rather than nested data, so `onSelect` positions stay those of `items` and the heading rule is one index comparison (`groups[i] !== groups[i - 1]`; the read before row 0 is `""`).
