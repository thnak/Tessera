# ADR-134: List indexing and record lists as prop arguments

- Status: Implemented
- Date: 2026-12-11
- Area: compiler
- Issues: #1610
- Evidence: [index_lowering.cpp](../src/compiler/lowering/src/index_lowering.cpp), [codegen_list_index_tests.cpp](../tests/unit/codegen_list_index_tests.cpp) and [ir_eval_list_index_tests.cpp](../tests/unit/ir_eval_list_index_tests.cpp) implement list indexing.
- Related: [ADR-051](ADR-051-ir-record-types-and-record-values.md) (record values), [ADR-066](ADR-066-react-core-additions-for-v1.md) (optional chaining, list methods),
  [ADR-103](ADR-103-record-typed-component-props.md) (record-typed props), [ADR-111](ADR-111-handler-language-gaps.md) (map reads, keyed collections),
  [ADR-131](ADR-131-named-and-indexed-slots.md) (indexed slots, `panels.length`), [ADR-132](ADR-132-list-sort-in-tsx.md) (list sort, expression scopes),
  [ADR-133](ADR-133-multi-root-components.md) (multi-root components),
  [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) section 8.2, [`ir-v1-expr.md`](../docs/specs/ir-v1-expr.md) sections 4 and 4.3,
  issue [#1610](https://github.com/thnak/Tessera/issues/1610)
- Terms: **V1** as in the [glossary](../docs/reference/glossary.md); an **index read** is `list[i]` in a
  TSX expression; the **zero value** of a type is defined in decision 2.

## Context

`a[i]` was rejected in TSX expressions except as the loop form of section 10.5, `record[key]` over a
map (ADR-111 item 4) and `{panels[i]}` as an indexed slot (ADR-131). Several library components
stayed partial because of it: CommandPalette could not show a per-row key hint or group headings,
Typeahead could not head its result groups, and BottomSheetSwitcher could not read its panel count
(`panels.length`), so ORD1 had to change. A `list<record>` passed as a component prop argument was
also listed as a follow-up (ir-v1-expr.md section 4.3): the literal array of object literals lowered
(ADR-103), but a `useState<Row[]>` initial of object literals did not, and a filter over a record list
typed its item as a string.

JavaScript reads `undefined` outside an array, and TypeScript types `a[i]` as the element type (no
`noUncheckedIndexedAccess`). Tessera has no `undefined`; every IR expression is total.

## Decision

1. **One additive IR kind, `listIndex`.** `{ "kind": "listIndex", "list": Expr, "index": Expr,
   "field": "a.b", "fallback": Expr }`. `field` is an optional dotted member path read from the
   element, so `rows[i].label` is one node. `irVersion` stays `1`: a module that writes no
   `listIndex` is byte-identical to the IR before it.
2. **Out of range reads the fallback, never an error.** An index below 0 or at or past the length
   reads `fallback`, which the IR always carries. The lowering writes the **zero value** of the
   result type (`0`, `0.0`, `""`, `false`, an empty list, the record whose members are zero) unless
   the source wrote `list[i] ?? d`, which becomes the fallback `d`. We chose a default value over an
   `optional<T>` result because TypeScript types `a[i]` as `T`, so `{hints[i]}` and
   `rows[i].label !== ""` stay ordinary expressions, and the zero value is the rule `mapGet` already
   uses for an absent key (ir-v1-expr.md section 4.2). A port that needs to tell "absent" from
   "zero" tests `i < list.length` or writes `?? d`. The fallback runs only when the index is out of
   range, like a conditional's other branch.
3. **Source forms.** `list[i]`, `list[i].a.b`, `list[i]?.a` (the same read: the element is never
   absent) and `list[i] ?? d`. A number literal index must be a whole number
   (`TESSERA_JSX_SUBSET_MEMBER` otherwise). The receiver's declared type decides the meaning: a
   `list<T>` prop or state (or a filter, slice, sort or concat of one, a literal list, `mapKeys`) is a
   list read, a `map<string,V>` the map read of ADR-111 item 4, and an untyped receiver with a
   string key keeps the map form. When the element type is not known where the read is written (a
   loop local's list member), the lowering asks for `?? d`, since there is no zero value to write
   (`TESSERA_IR_UNSUPPORTED`). `panels[i]` over a `list<element>` stays the indexed slot of ADR-131
   and is `TESSERA_IR_SLOT` as a value.
4. **`.length` of an element list.** `panels.length` over a `list<element>` prop is the number of
   entries the caller passed. Generated code records it when `build()` takes the entries
   (`slot_<name>_entries_`), so it is a constant of the instance and marks nothing dirty; the preview
   binds the prop to a list of that many placeholders so `length` agrees.
5. **Validation.** Three operands, a literal index that is an `int`, a dotted member path, and, when
   the list is a declared prop or state, a value list (`list<element>` is `TESSERA_IR_SLOT`, a
   non-list `TESSERA_IR_UNSUPPORTED`) whose path names record members (`TESSERA_IR_UNRESOLVED`). The
   fallback is a record-value position, because a record element's zero value is a record.
6. **Generated C++ without hidden allocation.** `tessera::ui::list_at(list, i)` returns a reference
   to the element or to one static zero per element type, so a zero-fallback read copies nothing;
   `list_at_or` and `list_member_or` return the caller's fallback by value. The evaluator reads the
   same element or evaluates the fallback, so the design-time preview agrees.
7. **Record lists as prop arguments.** A `list<Record>` prop takes an array of object literals
   (ADR-103), a `useState<Row[]>` state initialised with object literals (now lowered and validated
   element by element), or any list expression of the element record (a filter, slice or sort of
   one: the item of a filter or sort is typed from the list, so `rows.filter((r) => r.label !== "")`
   reads a member). A prop bound to a list the caller holds is compared in place and copied only
   when it differs, so an unchanged list allocates nothing when the caller's gate opens.

## Consequences

- CommandPalette gains `shortcuts` and `groups` (read by position, with group headings over adjacent
  runs), Typeahead gains `groups`, BottomSheetSwitcher shows the first panel for an out-of-range
  `active` again, and ComplexSelector's record options are confirmed from a caller's state.
- Tour's "steps as data" blocker is gone (`steps[current].title`); its anchor blockers remain.
- `a[i] = x` and other writes by index stay rejected: a list is updated by copy
  (`[...a.slice(0, i), x, ...a.slice(i + 1)]`), which these reads make expressible.

## Alternatives rejected

- **An `optional<T>` result.** Every bare read would need `?? d` or `?.`, unlike TypeScript, and a
  text binding would print a zero value anyway (as `optionalField` does).
- **A runtime error or a clamp to the nearest element.** An error breaks totality (ir-v1-expr.md
  section 4.2); a clamp silently shows a different row.
- **Inferring the zero value in the evaluator from the other elements.** An empty list has none,
  and the evaluator has no type table; writing the fallback in the IR keeps both consumers trivial.
