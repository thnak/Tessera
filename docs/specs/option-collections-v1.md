# Searching, selecting and virtualizing option lists v1

Status: accepted with [ADR-160](../../decisions/ADR-160-option-collections.md) (owner, 2026-12-28); **nothing here
is implemented**. It covers `Select`, `Selector`, `ComplexSelector`, `ComboBox`, `Typeahead`, `MultiSelector`,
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

## 3. Selection by key

The developer passes their own records and says how to read the key and the label:

```tsx
type User = { code: string; name: string };

<MultiSelector items={users} getKey={(u) => u.code} getLabel={(u) => u.name}
  value={codes} selected={chosenUsers} onChange={(code: string) => toggle(code)} />
```

| Id | Rule |
|---|---|
| SL1 | `getKey` and `getLabel` are arrows with one parameter whose body reads a member of it (`u.code`, `u.id.code`). Anything else is a compile error. The compiler types the parameter from `items`; no annotation is needed. |
| SL2 | The key type is what `getKey` returns: an integer type or `string`. Any other type is a compile error. `getLabel` returns a `string`. |
| SL3 | `value`, `onChange` and the items of `selected` use the key type. A mismatch is a compile error. |
| SL4 | A selection MUST survive any change of `items`, including keys that are not listed. |
| SL5 | Labels of selected keys come from `selected`, a list of the caller's records, because a server result may not contain them. |
| SL6 | Keys are unique in a list. "Nothing selected" is an absent `value` or an empty list, not a reserved key. |

`float` and `bool` are left out: a float is unsafe to compare and a bool cannot tell three items apart.

### 3.1 Compiler design

No general generic components. At the call site the compiler turns the caller's list into
`{ key, label, disabled, group }` rows and picks the component variant for the key type, `int` or `string`.
The component never sees the caller's record.

| Stage | Change |
|---|---|
| Analyzer | Accept the two arrows, infer the parameter type from `items` as for `.map`, check SL1 to SL3 |
| `.d.ts` | Declare the components generic over the item and key types, so the editor types the parameter |
| Lowering | Copy the arrow bodies into the projection of `items` and `selected`, so no function exists at run time; choose the variant |
| Component model | `callback<string>`, the payload of [#1091](https://github.com/thnak/Tessera/issues/1091), as `std::function<void(std::string_view)>`, valid only during the call |
| Library | One source per component, built for both key types |

The projection copies keys and labels when the list changes, not per frame.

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
2. `callback<string>`, `getKey` and `getLabel`, and selection by key.
3. Spike: filtered source and keyboard focus over a virtual list.
4. `OptionList`, then move the components onto it: the popup components, then `TransferList` and
   `TransferListSelector`, all in the first round.

## 6. Decisions and open questions

Decided by the owner, 2026-12-28: selection by key replaces position now; the developer reads the key with `getKey` and the label with
`getLabel`, and the primitive key type is inferred; `TransferList` is in the first round.

`DataGrid` takes string row keys too (owner, 2026-12-28): see [DataGrid](components/DataGrid.md) section 9.4.
