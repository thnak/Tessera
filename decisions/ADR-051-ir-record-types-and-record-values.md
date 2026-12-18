# ADR-051: IR record types and record values (object-literal defaults)

- Status: Implemented
- Date: 2026-11-13
- Area: compiler
- Issues: #158
- Evidence: [expr.hpp](../src/compiler/ir/include/tessera/compiler/ir/expr.hpp) and [ir_record_value_tests.cpp](../tests/unit/ir_record_value_tests.cpp) implement IR record types and record values.
- Related: [`ir-v1.md`](../docs/specs/ir-v1.md) (sections 2, 4, 9, 11, 12),
  [`jsx-subset-v1.md`](../docs/specs/jsx-subset-v1.md) (sections 5, 8.5),
  [`jsx-ir-lowering.md`](../docs/design/jsx-ir-lowering.md) (decision 8),
  [`versioning-v1.md`](../docs/specs/versioning-v1.md), GitHub issue #158 (blocked on this ADR)
- History: Accepted (2026-11-13, owner)

## Context

A record is a TypeScript object type with named, typed members (`type Size = { w: int; h: int }`).
Today the IR has no record type:

- A record type appears only as a bare identifier in `type` (`"Size"`). The validator accepts any
  identifier "until a type table exists" (`ir-v1.md` section 11, `validate_expr.cpp`), so a typo in
  a record name is not an error and a field access `size.w` is not checked.
- There is no expression for a record value. The lowering rejects an object literal with
  `TESSERA_IR_UNSUPPORTED` ("an object literal is not an IR expression", `expression_lowering.cpp`).
  `jsx-subset-v1.md` section 8.3 already allows an object literal as a `useState` initial of a
  declared record type, but nothing can lower it. The same gap blocks `props = { size: { w: 1 } }`
  defaults (issue #158, the last open #70 leftover).
- Codegen cannot emit a record default: it does not know the members or their order.

## Decision

Owner decisions of 2026-11-13: `irVersion` stays `1` (additive); the first slice accepts literal
field values only; the first slice includes `useState` record initials as well as prop defaults.

Add a module-level type table and one new expression kind. Both are additive and optional, so
`irVersion` stays `1` (`ir-v1.md` section 12); a module without records is byte-identical to today.

### 1. Type table

`IrModule` gets an optional `types` array, sorted by `name` (determinism, section 11):

```json
"types": [
  { "id": "type::Size", "name": "Size",
    "members": [
      { "name": "w", "type": "int" },
      { "name": "h", "type": "int", "optional": false }
    ],
    "source": { "file": "ui/Card.tsx", "offset": 0, "length": 40, "line": 1, "column": 1,
                "endLine": 1, "endColumn": 41 } }
]
```

- Members keep declaration order (it is the aggregate-initialization order in generated C++).
- A member type is any IR type of section 2: primitives, `list<T>`, `optional<T>`, or another record
  by name. No `callback`, no `children`, no function members. A record may not contain itself,
  directly or through other records (`TESSERA_IR_TYPE_CYCLE`).
- Record names are unique in a module. The framework payload records (`TextChangeEvent`, the typed
  event objects of `jsx-subset-v1.md` section 16.2) are predeclared and not listed in `types`.
- The identity is the name, as for components: two files declaring the same name is
  `TESSERA_IR_DUPLICATE_ID`, not a merge.

### 2. Record expression

```json
{ "kind": "record", "type": "Size",
  "fields": [ { "name": "w", "value": 1 }, { "name": "h", "value": 2 } ] }
```

- `fields` lists every non-optional member exactly once, in member order; an optional member may be
  omitted (its value is empty). Each value is an Expression of the member type.
- First slice: a field value is a literal, a nested `record` of literals, or an `array` of literals
  of the member element type. A `ref` or any other dynamic Expression in a field is
  `TESSERA_IR_UNSUPPORTED` until a later slice (the field is still an Expression in the schema, so
  allowing dynamic values later is not a format change).
- No spread, no computed keys, no shorthand with a function value (the rule of
  `jsx-subset-v1.md` section 8.3 is unchanged).

### 3. Where a record value is allowed

Only where the subset already allows an object literal for a record: a `useState` initial, a prop
default (new), and a field of another record value. A record value in a binary expression, a
condition or a template is a hard error (`TESSERA_IR_RECORD_VALUE`); only its members take part.

### 4. Validation (section 9 additions)

Hard errors: an unknown record name (replaces the "any identifier" rule; `TESSERA_IR_UNKNOWN_TYPE`),
a `record` whose `type` is not in the table, a missing, duplicate or unknown field, a field value
whose type does not match the member, a dotted `ref` to a member the record does not have, and a
type cycle. Warning: a declared record no component uses.

### 5. Codegen

A record lowers to a C++ aggregate `struct` emitted once per module in declaration order of use
(dependencies first), in the generated header of the first component that uses it. A record
expression becomes designated aggregate initialization (`Size{.w = 1, .h = 2}`), so member order and
names are compiler-checked. Equality and hashing are not generated in this slice (a record is not a
state-dependency comparison key yet; changing a record state value always schedules an update, as
for a list). Records contain no heap allocation beyond their own `string`/`list` members.

**Implementation note (slice 4, 2026-11-15).** The placement sentence above ("the generated header of
the first component that uses it") is replaced by **one per-module `<module>_types.hpp`**, included by
each generated component header that names a record. ADR-040 base mode makes a generated header
`#include` the *developer* `.hpp` of a component it references, never another component's `.g.hpp`
(see `tests/golden/codegen/CardPage.g.hpp`), so a struct placed in one component's header would be
invisible to a second using component, or redefined by it. The per-module header is the established
idiom (`<module>_stylesheets.hpp`, `<module>_theme.hpp`), stays deterministic, and is emitted only
when `types` is non-empty — so a module without records generates byte-identical output to before
this slice and no existing codegen golden moves. Structs are emitted in `types` order (sorted by
name); a by-value member of another record needs a complete type only at the point of use, so the
order inside the header is not a dependency order.

## Alternatives considered

- **Flatten a record default into one prop per member.** No IR change, but it breaks the component
  signature the developer wrote and cannot express a record-typed state.
- **A generic `object` expression with untyped keys.** Smaller IR, but it gives up the compile-time
  checks the type table provides and cannot be emitted as an aggregate.
- **Wait for the full type table (slice 4) of `jsx-ir-lowering.md`.** This ADR is that table, scoped
  to the part issue #158 and `useState` records need.

## Consequences

- `ir-v1.md` gains section 2.2 (types), a `record` row in section 4, the new diagnostics in section
  9 and a note in section 12 that this is additive. `docs/specs/versioning-v1.md` records no version
  bump. The JSON schema and the writer/validator coverage table (section 9.1) are extended together.
- Lowering collects declared record types (alias table already resolves cross-file aliases) and
  lowers `ExprKind::Object` when the expected type is a declared record.
- Goldens: one new IR snapshot and one codegen golden for a record default; existing goldens do not
  change.
- Risk: an `irVersion` 1 consumer that does not know `types` or `record` would reject a module that
  uses them. In V1 the compiler and the evaluator ship together, so this is acceptable (owner
  decision: stay on version 1).

## Slices after acceptance (issue #158)

1. Spec: `ir-v1.md` sections above, schema, diagnostics table.
2. IR model, writer, reader, validator (type table, unknown names, cycles, field checks).
3. Lowering: collect record types, lower object literals for `useState` initials and prop defaults.
4. Codegen: struct emission and designated initialization, golden, `compiler-demo` unchanged.
5. Evaluator parity for the designer (Wasm) with a differential test.

## Owner answers (2026-11-13)

1. Additive route: `irVersion` stays `1`.
2. Literal field values only in the first slice; dynamic values follow later.
3. The first slice lowers both prop defaults and `useState` record initials.
