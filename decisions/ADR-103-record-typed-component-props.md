# ADR-103: Record-typed component props (object literals on a component reference)

- Status: Implemented
- Date: 2026-12-08
- Area: compiler
- Issues: none
- Evidence: [lowering_record_prop_tests.cpp](../tests/unit/lowering_record_prop_tests.cpp) and the record-prop codegen implement record-typed component props.
- Related: [ADR-051](ADR-051-ir-record-types-and-record-values.md) (IR record types and record values, which this
  builds on), [ADR-066](ADR-066-react-core-additions-for-v1.md) (dynamic record fields, record update),
  [ADR-056](ADR-056-update-dependency-masks-and-scheduled-children.md) (per-leaf dirty bits), [ADR-040](ADR-040-generated-base-and-developer-class.md)
  (generated base and developer class), [ir-v1-expr.md](../docs/specs/ir-v1-expr.md) section 4.3,
  [jsx-subset-v1.md](../docs/specs/jsx-subset-v1.md) section 8.3, [component-model-v1.md](../docs/specs/component-model-v1.md)
  section 3, [chart-options-api.md](../docs/design/chart-options-api.md), [chart-companion-types.md](../docs/design/chart-companion-types.md)
- History: **Accepted** (implemented 2026-12-08; the owner's ask was the typed `options` prop of `<Chart>` and the data-series props of the companion charts)

## Context

A component declares a prop of a record type (`options?: ChartOptions`, `series: Series[]`), and ADR-051 gave the IR a
`record` value, but the caller could not write one: `<Chart options={{ ... }} />` failed with `TESSERA_IR_UNSUPPORTED`
("an object literal is not an IR expression"). Everything below the attribute already existed: the type table, the
`record` and `array` expressions, dynamic field values (ADR-066 item 4), the generated aggregate with `operator==` and
`hash_value`, the per-leaf dirty bits of a record prop, and `prop_value_matches` for a record-typed prop. Only the
front end of the attribute was missing, and with it every TSX surface that takes structured data: the options object of
`Chart`, and the series, tasks, nodes and links of `StockChart`, `GanttChart`, `TreeChart` and `SankeyChart`. Those
stayed C++ `ChartSpec`-style structs in the developer class, which is the opposite of the ApexCharts-style
`<Chart type options series />` the owner asked for (chart-options-api.md section 1).

The lowering of a component reference did not know the callee's prop types ("the callee's prop types are not known
here", component_lowering.cpp), because a callee may be in another file. That, not the record machinery, was the blocker.

## Decision

All of it is additive; `irVersion` stays `1`.

### 1. What may be written

On a component reference, a prop whose declared type is a record, a `list<Record>` or an `optional<Record>` takes:

- an **object literal** (an inline record): `options={{ ticks: 5, axis: { title: "Q" } }}`;
- a **nested record** at any depth, written as a nested object literal;
- an **array of object literals** for a `Record[]` prop: `series={[{ name: "A", data: [1, 2] }]}`;
- a **list of literals** inside a field (`data: [10, -5, 20.5]`, `categories: ["Q1", "Q2"]`), and `-5` is one negative
  literal;
- a **dynamic field value**: any pure expression of the member type that reads the caller's props, state and loop names,
  `options={{ ticks: top, log: on }}` (the rule of ADR-066 item 4, now reachable from a prop);
- a **reference** to a record-typed state, prop or observable, and `{ ...state.opts, ticks: 3 }` (a record update).

The type is the TSX type alias the callee declares (`type Options = { ... }`, exported or not, in any project or
package file); it is never repeated at the call site. A flat expansion into scalar props stays available for a callee
that prefers it and is not a second way to write the same prop.

Out of scope in V1, each a lowering error that names the member: a nested array (`number[][]`), an array of dynamic
elements, a computed key, a spread of anything but a record-typed reference, a `Map`, a union of records.

### 2. Validation

- **Closed fields.** A key that is not a member of the record is `TESSERA_IR_RECORD_VALUE` naming record and key; a key
  written twice is the same code. Order in the source is free: lowering writes the fields in member order.
- **Required and optional.** A member declared without `?` must be written (`TESSERA_IR_RECORD_VALUE`, naming it);
  an optional member may be omitted and is empty in the aggregate (`std::optional`).
- **Defaults.** A record has no per-member default in V1: the declaration is the schema, and the convenience of "omit it
  and get the default" belongs to the consumer, which reads an empty optional as its own default (the chart converter
  keeps the C++ `ChartOptions` default). A destructuring default of the whole prop (`{ options = { ... } }`) already
  existed (ADR-051). Member defaults in a type alias (`{ ticks: int = 5 }`) are not TypeScript and are not proposed.
- **Types.** A literal is checked against the member type (an `int` literal widens to `float`, nothing narrows); a
  dynamic field value goes through the expression rules; a record of the wrong type for the prop is
  `TESSERA_IR_RECORD_VALUE` from the validator, so a hand-built or edited IR cannot bypass the lowering.
- **The prop.** `TESSERA_IR_UNKNOWN_PROP` for a name the callee does not declare; `TESSERA_IR_UNSUPPORTED` when the prop
  is not a record, or an array is given to a record (or an object to a list).

### 3. Lowering and IR

`lower_project` builds a project-wide table of declared props (`CalleeProps`: component id to name and IR type) before
any component is lowered, the same way the record type table is built, and hands it to each component's context. The
attribute path of a component reference calls the record lowerer of ADR-051 with the caller's own name resolver, so
the field values resolve in the caller. The IR needs no new field or kind: `Node.props` already holds an expression, and
`record` and `array` are existing kinds. The validator gains one rule: a prop of a Component node whose callee type is a
record (or list or optional of one) is a record-value position, checked against the callee's declared type and with the
caller's loop names in scope. Two small widenings ship with it, both of ADR-051's first slice: an array field may hold
record values of its element record (the lowering already built them; the validator rejected them), and `-N` folds to a
literal.

### 4. Codegen

- The aggregate structs are emitted in **dependency order** (a record after every record it holds by value). They were
  emitted in name order, which compiled only while a holder happened to sort after what it held.
- A `list<Record>` member is `std::vector<R>`; an optional list member is initialized with its named vector (a braced list
  does not convert to `std::optional<std::vector<T>>`). The field-wise hash of an optional list and of a nested record
  compile (they did not).
- A record-valued instance prop is written by `apply_props()`: a **constant** value (no reference in it) once, behind a
  bound flag, so a static options object allocates nothing after the first write; a **dynamic** value only when a cell it
  reads is dirty (the existing gate), built into a local, compared with the generated defaulted `operator==`, and moved
  into the child only when different. Each leaf dirty bit of the child's prop is then marked and the child scheduled, so
  a child binding that reads one member re-runs and the others do not. An equal rebuild wakes nothing.
- No RTTI, no hidden allocation on the frame path beyond the vectors the record itself holds (and those only when a
  dynamic record is rebuilt after one of its inputs changed).

### 5. TSX typing

The record types are ordinary TSX type aliases with the IR primitives (`int`, `float`, `string`, `boolean`, `T[]`, `T?`),
so the editor checks a call site with no new declaration file: `ChartOptionsRec` is a type in `Chart.tsx` that a
language server resolves like any other. `tessera.d.ts` (the intrinsic element schema) is unchanged. A choice written as
a string (`stackType`, `curve`) is a `string` in the record and is checked by the consumer, which reports a bad name as a
diagnostic; a string-literal union would lower to `string` anyway.

### 6. First consumer: `Chart.tsx`

`Chart` gains optional `type`, `options` (`ChartOptionsRec`: `xaxis`, `yaxis`, `bar`, `legend`, `dataLabels`, `tooltip`,
`grid`, `stroke`, `markers`, `fill`, `theme`, `animations`, `title`, `subtitle`, `colors`) and `series`
(`ChartSeriesRec[]` with `data` or `points`). The generated base keeps them (`options()`, `series()`, `type()`);
`chart_spec_from_records` (`tessera/ui/chart/chart_record.hpp`) reads them by member name and returns a `ChartSpec`
plus `TESSERA_CHART_RECORD_VALUE` diagnostics for a name or colour that does not parse. The existing frame and surface
box are unchanged, so `<Chart label id />` keeps working. The companion charts follow the same shape: a props record per
data series (`Candle`, `Task`, `TreeNodeRec`, `Link`) beside the same `options` record. They land with their C++ surfaces; this
ADR removes the language blocker, not the surfaces.

### 7. Studio and preview

The IR evaluator already evaluates `record` and `array` values, so an options record reaches a preview as a value. A
chart surface is C++ drawn into a retained image, so the preview shows pixels only where the preview host builds a
`ChartSurface` from the same record; the record is the contract, and the converter is the one place that reads it.
Not verified in Studio in this change.

## Consequences

- `<Chart type options series />` is writable as TSX and typed, closing the chart-options-api.md section 5 "Why not"
  note. Every future component with structured data can take a record without a new language feature.
- The callee table makes lowering read every component's props once more (a second props lowering per component), a few
  microseconds per component; it removes no existing diagnostic.
- Two latent generator bugs are fixed because the feature exposed them (struct order, optional list hash). Output of a
  module that already compiled is unchanged except the `hash_value` of a nested record, which now casts to `int64_t`.
- A record prop that is wide (many members) carries one dirty bit per leaf; Chart's options record has about 40 leaves, so
  the child's mask is wider. A consumer that reads the whole record (the chart converter) reads all of it each update.

## Alternatives considered

- **Flatten the record into scalar props** (`ticks`, `axisTitle`, ...): no language change, but 40 props on `Chart`, no
  nesting, and every new option is a new prop. Rejected for the options object; still the right shape for 3 or 4 fields.
- **A JSON string prop** (`options='{"ticks":5}'`): parsed at run time, no type check, hidden allocation. Rejected.
- **A second callee-type pass after lowering** that fills the record type into an untyped record: the literals' int/float
  typing and the optional-member rule need the type while lowering, so an untyped first pass would lower twice.
- **Lower against the callee's AST** at the call site: needs the callee's file parsed and analysed in the caller's
  context; the prop table is the small, deterministic part of that.

## Follow-up

- Library-registry components (`Field`, `Form`) cannot yet declare record props: the generated registry carries
  components, not their record types. Package TSX (everything in `packages/tessera-ui` but those two) already can.
- Record member defaults, a nested array, a dynamic list element and a record union are open; each would be additive.
- `StockChart`, `GanttChart`, `TreeChart`, `SankeyChart` TSX frames with their data records, with their surfaces.
