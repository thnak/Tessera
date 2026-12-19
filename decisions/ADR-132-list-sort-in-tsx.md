# ADR-132: List sort in TSX expressions

- Status: Implemented
- Date: 2026-12-11
- Area: compiler
- Issues: #1625
- Evidence: [method_lowering.cpp](../src/compiler/lowering/src/method_lowering.cpp), [emit_list_sort.cpp](../src/compiler/codegen/src/expr/emit_list_sort.cpp), [list_ops.hpp](../include/tessera/ui/scene/list_ops.hpp) and [lowering_list_ops_tests.cpp](../tests/unit/lowering_list_ops_tests.cpp) implement `listSort` and its three forms.
- Related: [ADR-066](ADR-066-react-core-additions-for-v1.md) (filter/slice and the pure methods),
  [ADR-111](ADR-111-handler-language-gaps.md) (list concat, membership, unique),
  [ADR-024](ADR-024-native-first-boundaries.md) (no JS runtime, no function values),
  [ADR-036](ADR-036-own-jsx-frontend-and-react-like-model.md) (own front end, one IR),
  [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) section 8,
  [`jsx-subset-v1-jsx.md`](../docs/specs/jsx-subset-v1-jsx.md) section 10.5,
  [`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md) sections 2, 4 and 5,
  [`react-core-coverage.md`](../docs/reference/react-core-coverage.md)
- History: **Proposed**. The three forms and their semantics are the proposal to review; the project owner asked for sort support (issue [#1625](https://github.com/thnak/Tessera/issues/1625)).

## Context

Sorting a list in a TSX expression is rejected with `TESSERA_JSX_SUBSET_ARRAY_METHOD`. `filter`
and `slice` already lower to `listFilter`/`listSlice` (ADR-066 item 3), but `sort` has no IR form.
Tessera has no JS runtime, so it cannot run an arbitrary JS comparator: sorting must be a closed IR
operator that the Wasm designer evaluator and the generated C++ implement identically. The element
type of a list is known where its declaration is (`list<T>`), but a comparator's parameters are
new names the IR must bind explicitly.

## Decision

### 1. Three forms, all pure

| Source | Meaning |
|---|---|
| `list.sort()` | The element type's default order: `int`, `float`, `string` (byte-wise), `bool`. |
| `list.sortBy(item => <key>)` | Stable sort by a key expression of `int`/`float`/`string`/`bool`; `list.sort(item => <key>)` is the same form. |
| `list.sort((a, b) => <bool>)` | Stable sort by a strict-less predicate, the C++ convention. |

`rows.sortBy(primary).thenBy(secondary)` refines a key sort with a secondary key: a stable sort
applied after another is the *more* significant key, so `thenBy` inserts the new key as the inner
sort and keeps the receiver's key as the outer one, giving the order (primary, secondary) that
LINQ's `ThenBy` has. It is lowering sugar over two nested `listSort` nodes, not a new IR kind.
`compare(a, b)` is the pure function behind the order (`-1`/`0`/`1`), so a comparator can be
`rows.sort((a, b) => compare(a.name, b.name) < 0)` even though binary `<` rejects strings.

Every form returns a **new list** and never mutates the receiver, unlike JS
`Array.prototype.sort`. String order is byte-wise and locale-independent, matching
`startsWith`/`endsWith`/`includes`; `localeCompare` stays unavailable because it is
locale-dependent. A comparator is a `bool` predicate rather than JS's number-returning
comparator because the IR has no string ordering in binary `<` and no `localeCompare`, so a
number form would have nothing to compute with.

### 2. IR: one additive kind

```json
{ "kind": "listSort", "mode": "less", "item": "a", "other": "b", "list": Expr, "value": Expr }
```

`mode` is `default` (no `value`, no bindings), `key` (one binding) or `less` (two bindings).
The bindings are expression scopes like a `listFilter` predicate's item: the value sees them as
locals, and they shadow outer names. `listSort` is a list source for a `loop` (the element type
comes from the innermost ref), so a derived source keeps the existing cache and key-diff path.
The format is additive and optional; `irVersion` stays `1`.

### 3. Semantics

- Stable: equal keys keep their input order.
- `sortBy` evaluates its key once per element (decorate-sort-undecorate), not once per comparison.
- Default order and key order compare numbers by value (NaN last), strings byte-wise and bools
  `false < true`. A list of mixed kinds, or a key that is a record/list, is a type error.
- The comparator's result must be a `bool`; the source list is evaluated once.
- The evaluator sorts explicitly (a merge sort that propagates a comparator error) rather than
  calling `std::stable_sort` with a fallible comparator, so a malformed program cannot reach
  undefined behavior. Generated C++ uses `std::stable_sort` because its comparator is total.

### 4. Codegen

`tessera/ui/scene/list_ops.hpp` gains `sorted_list`, `sort_by` and `sort_list`; generated code
calls them, so the evaluator and the C++ share one definition of each rule. A `sort` is a
derived loop source and is cached under the loop's own dirty mask like a `filter`.

## Consequences

- `filter(...).sort(...).map(...)` compiles, and the React coverage row for `.sort()` moves to
  accepted.
- Default `sort()` on a list of records does not compile in C++ (no `operator<`); the docs say so,
  and `sortBy` is the form for records.
- The comparator form cannot order strings with `<`, because binary `<` is numeric; `sortBy`
  covers string keys.

## Alternatives

- A number-returning comparator (JS-compatible): rejected for the reason in section 1.
- Exposing `compare(a, b)` as a pure function first: a useful follow-up, not needed for the
  three forms.
- A general lambda/list library (the LINQ model): rejected; the IR has no function values, so
  each list operator is a compiler feature with its own kind.

## Follow-up

- `sortDescending` only if the coverage data asks for it; `thenBy` is part of this decision.
