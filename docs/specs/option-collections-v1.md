# Searching, selecting and virtualizing option lists v1

Status: proposed with [ADR-160](../../decisions/ADR-160-option-collections.md); **nothing here is
implemented**. It covers `Select`, `Selector`, `ComplexSelector`, `ComboBox`, `Typeahead`, `MultiSelector`,
`Tokenizer`, `CommandPalette`, `TransferList` and `SearchInput`.

## 1. What exists (from reading the components)

- `Typeahead`, `ComboBox`, `Tokenizer` and `CommandPalette` do not report the typed text, and
  `SearchInput.onChange` carries nothing, so a caller cannot query a server.
- Options are strings and a selection is a 1-based position, which names another item when the list changes.
- The searching components always filter locally.
- No component virtualizes. Every option is built and filtering only hides it. Grouped lists scan the list
  once per row.

## 2. Search

| Prop | Type | Meaning |
|---|---|---|
| `onQueryChange` | `(e: TextChangeEvent) => void` | The input's own change event, forwarded ([`component-model-v1.md`](component-model-v1.md) section 3) |
| `filter` | `"local"` (default), `"none"` | `none`: show `options` as given; the server filtered them |
| `errorLabel`, `onRetry` | text, callback | A failed search is not an empty result |

| Id | Rule |
|---|---|
| SE1 | With `filter="none"` the component MUST NOT hide an option. |
| SE2 | While `loading`, the previous results stay and the empty text is not shown. |
| SE3 | The component does not debounce or fetch. It can only forward an event as it arrives, so the caller delays the query (for example `useTimeout` over a state), and stale answers are dropped by the resource epoch. |

## 3. Selection by id

```tsx
type Option = { id: int; label: string; group?: string; disabled?: bool };
```

| Id | Rule |
|---|---|
| SL1 | `options` is `Option[]`. `value` is an id (0 is none) or a list of ids, and `onChange` reports an id. |
| SL2 | A selection MUST survive any change of `options`, including ids that are not listed. |
| SL3 | The labels of selected items come from `selected: Option[]`, given by the caller, because a server result may not contain them. |
| SL4 | Ids are unique in a list; an id of 0 is invalid. |

Ids are `int` because a string is not a callback payload ([#1091](https://github.com/thnak/Tessera/issues/1091)).

## 4. One virtualized `OptionList`

The components share one listbox over [`virtualization-v1.md`](virtualization-v1.md), with rows of one
height and group headings as items of the flat list.

| Id | Rule |
|---|---|
| VL1 | Built rows MUST be bounded by the visible window plus overscan, for any number of options. |
| VL2 | Arrows, Home, End and typeahead MUST work over all options, including rows that are not built. |
| VL3 | Each option reports its set size and position. |
| VL4 | Selected state is looked up by id without scanning the selection per row. |
| VL5 | Reaching the end MAY ask for more (`onEndReached`) with a server list. |

Two things are missing and need engine or compiler work:

- A `VirtualList` source is a list in state or a ref, not a filtered expression. With local filtering the
  component has to hold the filtered list in state. Whether that lowers today needs a spike.
- A `VirtualList` takes no `focusGroup`. The runtime can already focus and step over items that are not
  built (virtualization-v1 section 7); it has to be reachable from a popup listbox.

## 5. Slices

1. `onQueryChange` and `filter` (expected to need no compiler work).
2. `Option[]` and selection by id.
3. Spike: filtered source and keyboard focus over a virtual list.
4. `OptionList`, then move the components onto it.

## 6. Open questions

1. Slice 2 changes what `value` and `onChange` mean. Change them now, while pre-alpha, or keep the position
   form beside the new one? Proposed: change now.
2. Do your data ids fit an `int`? String or GUID ids would need #1091 first.
3. Should `TransferList` be in the first round? Proposed: after the popup components.
